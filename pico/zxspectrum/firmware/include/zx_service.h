/* zx_service.h -- core0's half of the card: the memory the window shows, the ring from
 * core1, the staged cartridge and the card commands, the printers, SpectraNet mode, and the
 * Spectrum's resets and power. Plain C: the MAME device runs it as the firmware does,
 * through zx_platform_t.
 */
#ifndef ZX_SERVICE_H
#define ZX_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "zx_card.h"
#include "zx_snflash.h"
#include "zx_w5100.h"

/* One FujiBus transaction is a dozen register writes and a 320-byte stream, and the
 * Spectrum can't start another until it sees ACKSEQ. A power of two: it wraps by a mask. */
#define ZX_RING_LEN      1024u
#define ZX_RAM_SIZE      (ZX_RAM_PAGES * ZX_SLOT_SIZE)
#define ZX_STAGE_SIZE    (ZX_STAGE_PAGES * ZX_SLOT_SIZE)
#define ZX_STAGE_BUF     ZX_SN_FLASH_SIZE  /* the stage's buffer: SpectraNet's flash too */
#define ZX_SN_SAVE_MS    2000u     /* SpectraNet's flash is saved once its writes stop */
#define ZX_LONG_PRESS_MS 2000u     /* held this long, the button leaves SpectraNet */
#define ZX_PRINT_MAX     128u      /* per PRINTER_WRITE: the ESP takes an 8-bit length */
#define ZX_PRINT_IDLE_MS 50u
#define ZX_RESET_MS      5u

/* Settings kept in flash; a DIP switch can force one off. */
enum zx_setting {
    ZX_SET_RST8 = 0x01,            /* % statements                              */
    ZX_SET_ZXPRINTER = 0x02,       /* answer port 0xFB as a ZX Printer          */
    ZX_SET_KEMPSTON = 0x04,
    ZX_SET_SPECTRANET = 0x08,      /* boot the SpectraNet firmware, not ours    */
};

#define ZX_SET_DEFAULT   (ZX_SET_RST8 | ZX_SET_ZXPRINTER | ZX_SET_KEMPSTON)

typedef struct {
    uint16_t offset;
    uint8_t page, data, kind;
} zx_event_t;

typedef struct {
    volatile zx_event_t buf[ZX_RING_LEN];
    volatile uint16_t head;        /* written by core1 only                     */
    volatile uint16_t tail;        /* written by core0 only                     */
} zx_ring_t;

extern zx_bus_t zx_bus;
extern zx_ring_t zx_ring;
extern uint8_t zx_arena[FN_ARENA_SIZE];

/* core1: record one event; inlined into the bus loop. */
ZX_INLINE void zx_note(uint16_t offset, uint8_t page, uint8_t data, uint8_t kind)
{
    uint16_t head = zx_ring.head;
    uint16_t next = (uint16_t)((head + 1u) & (ZX_RING_LEN - 1u));

    if (next == zx_ring.tail)
        return;                        /* core0 fell behind; drop, don't wrap */
    zx_ring.buf[head].offset = offset;
    zx_ring.buf[head].page = page;
    zx_ring.buf[head].data = data;
    zx_ring.buf[head].kind = kind;
    zx_ring.head = next;
}

/* What differs between the card and the MAME device. */
typedef struct {
    void (*pull_reset)(bool low);
    uint32_t (*now_ms)(void);
    void (*print)(const uint8_t *bytes, unsigned len);
    void (*save_settings)(uint8_t settings);
    bool (*link_up)(void);
    zx_transact_fn transact;
    /* SpectraNet's flash as it was last saved, or NULL; and saving it */
    const uint8_t *(*saved_sn_flash)(void);
    void (*save_sn_flash)(const uint8_t *image);
} zx_platform_t;

/* saved are the settings kept in flash, forced those a DIP holds off; plus3 is the DIP that
 * permits driving /ROM2 OE on a machine whose ROM the card doesn't recognize. */
void zx_service_init(const zx_platform_t *platform, const uint8_t *rom, unsigned rom_len,
                     const uint8_t *config, unsigned config_len, const uint8_t *spectranet,
                     uint8_t saved, uint8_t forced, bool plus3);

/* fujimail's poke: one byte of the mailbox's painted pages. */
void zx_poke(unsigned offset, uint8_t value);

/* Paint the card's own status again, after fujimail_paint() has cleared it. */
void zx_repaint(void);

/* The image the ESP32 pushed, or NULL; it stays where the store keeps it. */
void zx_stage_image(const uint8_t *image, uint32_t length);

/* A write to one of the card's mailbox registers. */
void zx_own_register(uint8_t reg, uint8_t value);

/* The machine, when the platform knows it (MAME), skipping the fingerprint. */
void zx_set_model(uint8_t model);

/* The machine is known: the mode the settings ask for, for the reset that follows. */
void zx_start(void);

/* The NMI button, polled: true on the press, when the NMI line is pulled. Held, it takes
 * SpectraNet mode back to the FujiNet ROM until the next power-on. */
bool zx_button(bool pressed);

/* core1 saw /RESET end. */
void zx_reset_seen(void);

/* The Spectrum went away; its next reset starts in CONFIG. */
void zx_power_lost(void);

/* core0's loop body. */
void zx_service(void);

#endif /* ZX_SERVICE_H */
