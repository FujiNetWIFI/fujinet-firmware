// license:BSD-3-Clause
// copyright-holders:Thomas Cherryhomes
#ifndef MAME_BUS_SPECTRUM_FUJINET_H
#define MAME_BUS_SPECTRUM_FUJINET_H

#pragma once

#include "exp.h"

#include <atomic>
#include <thread>
#include <vector>

// ======================> spectrum_fujinet_device
//
// Model of the FujiNet ZX Spectrum card. The window, traps and ports (zx_card.h), the
// card service (zx_service.c), the mailbox protocol (fujimail.c) and the wire codec
// (fujibus.c) are the card firmware's own sources, put here by pico/zxspectrum/emu/
// apply.sh; frames go over TCP to fujinet-pc at $FUJINET_TCP.
//
// Throttled, the card service runs on a worker thread, as on the card's core0, so the
// Z80 sees a transaction take real time; under -nothrottle it runs in the device's
// timer, where emulated time can't outrun a network wait. $FUJINET_ASYNC=0/1 overrides.

class spectrum_fujinet_device : public device_t, public device_spectrum_expansion_interface
{
public:
	spectrum_fujinet_device(const machine_config &mconfig, const char *tag, device_t *owner, uint32_t clock);
	virtual ~spectrum_fujinet_device();

	// called from the C platform and port callbacks
	void pull_reset(bool low);
	uint32_t now_ms();
	uint8_t stream_open(int stream, uint32_t size);
	void stream_write(int stream, const uint8_t *chunk, unsigned len);
	uint8_t stream_close(int stream, uint32_t got, bool aborted);

protected:
	virtual void device_start() override ATTR_COLD;
	virtual void device_reset() override;
	virtual ioport_constructor device_input_ports() const override;

	virtual void pre_opcode_fetch(offs_t offset) override;
	virtual void post_opcode_fetch(offs_t offset) override;
	virtual uint8_t mreq_r(offs_t offset) override;
	virtual void mreq_w(offs_t offset, uint8_t data) override;
	virtual uint8_t iorq_r(offs_t offset) override;
	virtual void iorq_w(offs_t offset, uint8_t data) override;
	virtual bool romcs() override;

private:
	TIMER_CALLBACK_MEMBER(service_tick);
	uint8_t model_from_driver() const;
	void outputs();
	void trace(offs_t offset);
	void worker_main();

	required_ioport m_joy;
	required_ioport m_buttons;
	emu_timer *m_tick = nullptr;
	std::vector<uint8_t> m_store;
	bool m_served = false;
	uint8_t m_served_byte = 0;
	bool m_nmi_out = false;
	std::atomic<bool> m_button{false};    // the NMI button, for the worker
	bool m_reset_held = false;
	bool m_started = false;
	bool m_debug = false;
	std::vector<offs_t> m_trace;
	bool m_async = false;
	std::thread m_worker;
	std::atomic<bool> m_quit{false};
	std::atomic<int> m_reset_req{-1};         // the worker's pull_reset, for the timer: 0/1
	std::atomic<bool> m_reset_seen{false};    // a /RESET ended, for the worker
	std::vector<unsigned> m_trace_follow;
	unsigned m_follow = 0;
};

DECLARE_DEVICE_TYPE(SPECTRUM_FUJINET, spectrum_fujinet_device)

#endif // MAME_BUS_SPECTRUM_FUJINET_H
