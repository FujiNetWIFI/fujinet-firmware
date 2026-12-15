// license:BSD-3-Clause
// copyright-holders:Thomas Cherryhomes, Nigel Barnes
/**********************************************************************

    FujiNet ZX Spectrum card emulation

**********************************************************************/

#include "emu.h"
#include "fujinet.h"

#include "cpu/z80/z80.h"
#include "video.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <chrono>

// The card firmware's own sources, compiled in as C++ (apply.sh copies them next to this
// file), so no extern "C".
#include "zx_service.h"
#include "fujimail.h"
#include "fujitcp.h"
#include "fujiconfigrom.h"
#include "fujizxrom.h"
#include "fujispectranet.h"
#include "zx_snflash.h"
#include "fuji_store_cfg.h"

DEFINE_DEVICE_TYPE(SPECTRUM_FUJINET, spectrum_fujinet_device, "spectrum_fujinet", "FujiNet ZX Spectrum Card")

// The C ports carry no context argument; one slot, one card, as on the hardware.
static spectrum_fujinet_device *s_card = nullptr;

static constexpr unsigned SERVICE_US = 100;   // the card service's period, unthrottled

/*-------------------------------------------------
    C callbacks
-------------------------------------------------*/

static void c_pull_reset(bool low) { s_card->pull_reset(low); }
static uint32_t c_now_ms() { return s_card->now_ms(); }
static void c_save_settings(uint8_t) { }        // $FUJINET_SETTINGS sets them per run
static bool c_link_up() { return fujitcp_active(); }
static uint8_t c_stream_open(int stream, uint32_t size) { return s_card->stream_open(stream, size); }
static void c_stream_write(int stream, const uint8_t *chunk, unsigned len) { s_card->stream_write(stream, chunk, len); }
static uint8_t c_stream_close(int stream, uint32_t got, bool aborted) { return s_card->stream_close(stream, got, aborted); }
static void c_arm_swap() { }

// $FUJINET_SNFLASH names a file that stands in for the card's saved SpectraNet flash.
static uint8_t s_sn_flash[ZX_SN_FLASH_SIZE];

static const uint8_t *c_saved_sn_flash()
{
	const char *name = getenv("FUJINET_SNFLASH");
	FILE *file = name ? fopen(name, "rb") : nullptr;
	size_t got = 0;

	if (file)
	{
		got = fread(s_sn_flash, 1, sizeof(s_sn_flash), file);
		fclose(file);
	}
	return got == sizeof(s_sn_flash) ? s_sn_flash : nullptr;
}

static void c_save_sn_flash(const uint8_t *image)
{
	const char *name = getenv("FUJINET_SNFLASH");
	FILE *file = name ? fopen(name, "wb") : nullptr;

	if (!file)
		return;
	fwrite(image, 1, ZX_SN_FLASH_SIZE, file);
	fclose(file);
	fprintf(stderr, "fujinet: SpectraNet flash saved to %s\n", name);
}

static void c_print(const uint8_t *bytes, unsigned length)
{
	fb_reply_t reply;

	fujitcp_transact(FUJI_DEVICEID_PRINTER, CMD_PRINTER_WRITE, nullptr, 0, bytes,
			uint16_t(length), 1000, &reply);
}

static void c_on_txn(const fujimail_txn_t *txn)
{
	fprintf(stderr, "fujinet: dev=%02X cmd=%02X nparam=%u txlen=%u seq=%u -> err=%d reply=%02X rxlen=%u\n",
			txn->device, txn->command, txn->nparam, txn->txlen, txn->seq,
			txn->status, txn->reply_cmd, txn->rxlen);
}

static void c_on_dbc(fujimail_dbc_ev_t event, int stream, uint32_t expect, unsigned got, bool aborted)
{
	if (event == FUJIMAIL_DBC_OPEN)
		fprintf(stderr, "fujinet: DBC open stream=%d size=%u\n", stream, expect);
	else
		fprintf(stderr, "fujinet: DBC close stream=%d got=%u%s\n", stream, got, aborted ? " ABORTED" : "");
}

static const zx_platform_t mame_platform = {
	c_pull_reset, c_now_ms, c_print, c_save_settings, c_link_up, fujitcp_transact,
	c_saved_sn_flash, c_save_sn_flash,
};

static const fujimail_port_t mame_port = {
	zx_poke, c_link_up, fujitcp_transact, fujitcp_send_bare,
	c_stream_open, c_stream_write, c_stream_close, c_arm_swap,
	nullptr, nullptr, c_on_txn, c_on_dbc,
	zx_own_register,
};

static const fujimail_port_t mame_port_quiet = {
	zx_poke, c_link_up, fujitcp_transact, fujitcp_send_bare,
	c_stream_open, c_stream_write, c_stream_close, c_arm_swap,
	nullptr, nullptr, nullptr, nullptr,
	zx_own_register,
};

/*-------------------------------------------------
    INPUT_PORTS
-------------------------------------------------*/

static INPUT_PORTS_START( fujinet )
	PORT_START("JOY")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_8WAY
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT)  PORT_8WAY
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN)  PORT_8WAY
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP)    PORT_8WAY
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_BUTTON1)

	PORT_START("BUTTONS")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("FujiNet NMI")
INPUT_PORTS_END

ioport_constructor spectrum_fujinet_device::device_input_ports() const
{
	return INPUT_PORTS_NAME( fujinet );
}

/*-------------------------------------------------
    device
-------------------------------------------------*/

spectrum_fujinet_device::spectrum_fujinet_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock)
	: device_t(mconfig, SPECTRUM_FUJINET, tag, owner, clock)
	, device_spectrum_expansion_interface(mconfig, *this)
	, m_joy(*this, "JOY")
	, m_buttons(*this, "BUTTONS")
{
}

spectrum_fujinet_device::~spectrum_fujinet_device()
{
	if (m_worker.joinable())
	{
		m_quit = true;
		m_worker.join();
	}
	if (s_card == this)
	{
		fujitcp_close();
		s_card = nullptr;
	}
}

// The machine's family by its driver: what the card's fingerprint would find.
uint8_t spectrum_fujinet_device::model_from_driver() const
{
	static const char *const plus3[] = { "specpl2a", "specpls3", "specpl3e", "sp3e8bit", "sp3ezcf", "sp3eata" };
	static const char *const rom128[] = { "spec128", "specpls2" };
	const char *name = machine().system().name;
	const char *parent = machine().system().parent;

	for (const char *entry : plus3)
		if (!strcmp(name, entry) || !strcmp(parent, entry))
			return ZX_MODEL_PLUS3;
	for (const char *entry : rom128)
		if (!strcmp(name, entry) || !strcmp(parent, entry))
			return ZX_MODEL_128K;
	return ZX_MODEL_48K;
}

void spectrum_fujinet_device::device_start()
{
	s_card = this;
	m_debug = getenv("FUJINET_DEBUG") != nullptr;
	if (const char *list = getenv("FUJINET_TRACE"))
		for (const char *next = list; *next; )
		{
			char *end;
			unsigned long addr = strtoul(next, &end, 16);
			if (end == next)
				break;
			m_trace.push_back(offs_t(addr));
			m_trace_follow.push_back(*end == '+' ? unsigned(strtoul(end + 1, &end, 10)) : 0);
			next = *end ? end + 1 : end;
		}
	m_store.reserve(FUJI_STORE_IMAGE_MAX);
	m_tick = timer_alloc(FUNC(spectrum_fujinet_device::service_tick), this);
	// No save_item: the card's state lives in the shared C service's globals.
}

void spectrum_fujinet_device::device_reset()
{
	if (!m_started)
	{
		// Power-on: the card was already up on USB, and starts the Spectrum in CONFIG.
		m_started = true;
		// $FUJINET_SETTINGS (hex) stands in for the settings the card keeps in flash.
		const char *saved = getenv("FUJINET_SETTINGS");
		zx_service_init(&mame_platform, zx_fujinet_rom, ZX_FUJINET_ROM_SIZE, _configrom,
				FUJI_CONFIGROM_SIZE, zx_spectranet_rom,
				saved ? uint8_t(strtoul(saved, nullptr, 16)) : ZX_SET_DEFAULT, 0, false);
		zx_set_model(model_from_driver());
		zx_start();
		if (fujitcp_init(getenv("FUJINET_TCP")) != 0)
			fprintf(stderr, "fujinet: no fujinet-pc at %s\n", getenv("FUJINET_TCP") ? getenv("FUJINET_TCP") : "the default port");
		fujimail_init(m_debug ? &mame_port : &mame_port_quiet);
		fujimail_paint();
		zx_repaint();
		const char *async = getenv("FUJINET_ASYNC");
		m_async = async ? atoi(async) != 0 : machine().video().throttled();
		if (m_async)
		{
			fprintf(stderr, "fujinet: the card service runs on a worker thread\n");
			m_worker = std::thread(&spectrum_fujinet_device::worker_main, this);
		}
		m_tick->adjust(attotime::from_usec(SERVICE_US), 0, attotime::from_usec(SERVICE_US));
	}
	// Every reset is /RESET ending: the window starts as the mode says.
	m_reset_held = false;
	zx_bus_reset(&zx_bus);
	outputs();
	if (m_async)
		m_reset_seen = true;
	else
		zx_reset_seen();
}

void spectrum_fujinet_device::worker_main()
{
	while (!m_quit)
	{
		if (m_reset_seen.exchange(false))
			zx_reset_seen();
		zx_button(m_button);
		zx_service();
		std::this_thread::sleep_for(std::chrono::microseconds(SERVICE_US / 2));
	}
}

TIMER_CALLBACK_MEMBER(spectrum_fujinet_device::service_tick)
{
	bool nmi_button = (m_buttons->read() & 0x01) != 0;

	zx_bus.joystick = uint8_t(m_joy->read());
	if (m_async)                                // as the card's 165 poll does
		m_button = nmi_button;
	else
		zx_button(nmi_button);
	if (!m_async)
		zx_service();
	else if (int req = m_reset_req.exchange(-1); req >= 0)
		pull_reset(req != 0);
	outputs();
}

uint32_t spectrum_fujinet_device::now_ms()
{
	if (m_async)
		return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now().time_since_epoch()).count());
	return uint32_t(machine().time().as_double() * 1000.0);
}

// The card holds the Z80 in reset, then lets go; the Spectrum's own logic (the 128K's
// paging latch among it) resets with it, so the end is a soft reset of the machine.
void spectrum_fujinet_device::pull_reset(bool low)
{
	cpu_device *cpu = machine().root_device().subdevice<cpu_device>("maincpu");

	if (m_async && std::this_thread::get_id() == m_worker.get_id())
	{
		m_reset_req = low ? 1 : 0;              // the timer takes it to the CPU
		return;
	}
	if (low)
	{
		m_reset_held = true;
		if (cpu)
			cpu->set_input_line(INPUT_LINE_RESET, ASSERT_LINE);
		return;
	}
	if (cpu)
		cpu->set_input_line(INPUT_LINE_RESET, CLEAR_LINE);
	machine().schedule_soft_reset();
}

void spectrum_fujinet_device::outputs()
{
	if (zx_bus.nmi_pending != m_nmi_out)
	{
		m_nmi_out = zx_bus.nmi_pending;
		m_slot->nmi_w(m_nmi_out ? ASSERT_LINE : CLEAR_LINE);
	}
}

/*-------------------------------------------------
    the bus
-------------------------------------------------*/

bool spectrum_fujinet_device::romcs()
{
	return zx_bus.paged && !zx_bus.all_ram;
}

// $FUJINET_TRACE: hex addresses whose M1 fetches are logged with the registers;
// ADDR+N also logs the N fetches after it.
void spectrum_fujinet_device::trace(offs_t offset)
{
	cpu_device *cpu = machine().root_device().subdevice<cpu_device>("maincpu");
	auto hit = std::find(m_trace.begin(), m_trace.end(), offset);

	if (!cpu || (hit == m_trace.end() && m_follow == 0))
		return;
	if (hit != m_trace.end())
		m_follow = std::max(m_follow, m_trace_follow[hit - m_trace.begin()]);
	else
		m_follow--;
	fprintf(stderr, "trace %04X: AF=%04X BC=%04X DE=%04X HL=%04X IX=%04X SP=%04X paged=%d\n",
			unsigned(offset), unsigned(cpu->state_int(Z80_AF)), unsigned(cpu->state_int(Z80_BC)),
			unsigned(cpu->state_int(Z80_DE)), unsigned(cpu->state_int(Z80_HL)),
			unsigned(cpu->state_int(Z80_IX)), unsigned(cpu->state_int(Z80_SP)), zx_bus.paged);
}

void spectrum_fujinet_device::pre_opcode_fetch(offs_t offset)
{
	m_served = false;
	if (!m_trace.empty())
		trace(offset);
	if (zx_m1(&zx_bus, uint16_t(offset)))
		outputs();
}

void spectrum_fujinet_device::post_opcode_fetch(offs_t offset)
{
	uint8_t opcode = m_served_byte;

	// The byte matters only for RETN ending our NMI; read it when the card didn't serve it.
	if (!m_served) {
		cpu_device *cpu = machine().root_device().subdevice<cpu_device>("maincpu");
		opcode = zx_bus.nmi_pending && cpu ? cpu->space(AS_PROGRAM).read_byte(offset) : 0;
	}
	if (zx_read_done(&zx_bus, uint16_t(offset), opcode, true))
		outputs();
	m_served = false;
}

uint8_t spectrum_fujinet_device::mreq_r(offs_t offset)
{
	const uint8_t *ptr = zx_serve_ptr(&zx_bus, uint16_t(offset));

	m_served = ptr != nullptr;
	m_served_byte = ptr ? *ptr : 0xff;
	return m_served_byte;
}

void spectrum_fujinet_device::mreq_w(offs_t offset, uint8_t data)
{
	int event = zx_mem_write(&zx_bus, uint16_t(offset), data);

	if (event != ZX_EV_NONE)
		zx_note(zx_bus.note_offset, zx_bus.slot_page[(offset >> ZX_SLOT_SHIFT) & 3],
				data, uint8_t(event));
}

uint8_t spectrum_fujinet_device::iorq_r(offs_t offset)
{
	uint8_t data;

	if (zx_io_read(&zx_bus, uint16_t(offset), &data))
		return data;
	return (offset & 1) ? m_slot->fb_r() : 0xff;
}

void spectrum_fujinet_device::iorq_w(offs_t offset, uint8_t data)
{
	int event = zx_io_write(&zx_bus, uint16_t(offset), data);

	if (event != ZX_EV_NONE)
		zx_note(uint16_t(offset), 0, data, uint8_t(event));
	outputs();
}

/*-------------------------------------------------
    the push store
-------------------------------------------------*/

uint8_t spectrum_fujinet_device::stream_open(int stream, uint32_t size)
{
	if (stream != 0)
		return 0;
	if (size > FUJI_STORE_IMAGE_MAX)
		return FN_BOOT_ERR_TOOBIG;
	zx_stage_image(nullptr, 0);
	m_store.clear();
	return 0;
}

void spectrum_fujinet_device::stream_write(int stream, const uint8_t *chunk, unsigned len)
{
	if (stream == 0 && m_store.size() + len <= FUJI_STORE_IMAGE_MAX)
		m_store.insert(m_store.end(), chunk, chunk + len);
}

uint8_t spectrum_fujinet_device::stream_close(int stream, uint32_t got, bool aborted)
{
	if (stream != 0 || aborted)
		return 0;
	if (got > m_store.size())
		return FN_BOOT_ERR_TOOBIG;
	zx_stage_image(m_store.data(), got);
	return 0;
}
