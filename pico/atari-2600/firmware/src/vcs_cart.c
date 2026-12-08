/* vcs_cart.c -- core1: serve the 6507 bus. SRAM-resident with interrupts off: about 500 ns
 * pass between the address settling and the data being needed, and one XIP cache miss is most
 * of that. With no clock, an access is the address changing; a driven page is held until the
 * address moves on, and a write-only page is never driven but sampled (vcs_recover()).
 */

#include "pico/stdlib.h"
#include "hardware/structs/systick.h"
#include "hardware/sync.h"

#include "fuji_cart.h"
#include "vcs_cart.h"
#include "vcs_pins.h"

/* 3F gives every 2K bank of the largest image a layout of its own. */
_Static_assert((VCS_IMAGE_MAX >> 11) <= VCSMAP_LAYOUTS, "too few layouts for a 3F image");

/* The byte a store left on the bus: sample while the address holds, keep the second-to-last. */
static __force_inline uint8_t vcs_sample_store(uint32_t addr)
{
    uint8_t data = 0, dprev = 0;

    while (ADDR_IN == addr) {
        dprev = data;
        data = (uint8_t)DATA_IN;
    }
    return dprev;
}

/* Has the DPC's oscillator come round? It is this core's SysTick, whose wrap flag holds until
 * read, so a tick waits for the next access rather than being lost. */
static inline bool vcs_dpc_ticked(void)
{
    return (systick_hw->csr & M33_SYST_CSR_COUNTFLAG_BITS) != 0u;
}

/* Pitfall II: F8 banking around the DPC chip. A DPC read is one load from out[], and what it
 * changes runs while its byte is held. A register store is parked, and it and the oscillator's
 * ticks run in vcsdpc_job(), one per access that is neither: the most any access carries
 * after its byte. Never returns. */
static __noinline void __not_in_flash_func(vcs_serve_dpc)(void)
{
    vcsmap_t *map = &fuji_mem.map;
    vcsdpc_t *dpc = &map->dpc;
    const uint8_t *bank = map->rom + ((uint32_t)map->bank << 12);
    uint32_t addr, prev = 0xFFFFFFFFu;

    systick_hw->csr = 0;
    systick_hw->rvr = FUJI_SYS_CLOCK_KHZ * 1000u / VCSDPC_OSC_HZ - 1u;
    systick_hw->cvr = 0;
    systick_hw->csr = M33_SYST_CSR_CLKSOURCE_BITS | M33_SYST_CSR_ENABLE_BITS;

    for (;;) {
        while ((addr = ADDR_IN) != prev)
            prev = addr;

        if (!(addr & 0x1000u)) {
            vcsdpc_job(dpc, vcs_dpc_ticked());
            while (ADDR_IN == addr)
                ;
            prev = 0xFFFFFFFFu;
            continue;
        }

        uint32_t off = addr & 0x0FFFu;

        if (off >= 0x40u && off < 0x80u) {
            /* A register store: applied at once it would come out of the next fetch. */
            dpc->pend_data = vcs_sample_store(addr);
            dpc->pend_off = (uint8_t)(off & 0x3Fu);
            dpc->pending = true;
            prev = 0xFFFFFFFFu;
            continue;
        }
        if (off < 0x40u) {
            DATA_OUT(dpc->out[off]);
            DATA_DRIVE;
            vcsdpc_read_done(dpc, off);
        } else {
            DATA_OUT(bank[off]);
            DATA_DRIVE;
            if (off >= 0xFF8u && off <= 0xFF9u)
                bank = map->rom + ((off - 0xFF8u) << 12);
            vcsdpc_job(dpc, vcs_dpc_ticked());
        }
        while (ADDR_IN == addr)
            ;
        DATA_RELEASE;
        prev = 0xFFFFFFFFu;
    }
}

/* The Supercharger. A store is written by the fifth distinct access after it, so every access
 * is counted, the console's own too, and an address must read the same three times running
 * before it counts: a passing one would throw the count off. The load request is a store,
 * sampled; the copy runs while arbios.asm waits in zero page. Never returns. */
static __noinline void __not_in_flash_func(vcs_serve_ar)(void)
{
    vcsar_t *board = &fuji_mem.map.supercharger;
    uint32_t addr, prev = 0xFFFFFFFFu, prev2 = 0xFFFFFFFFu;

    for (;;) {
        while ((addr = ADDR_IN) != prev || addr != prev2) {
            prev2 = prev;
            prev = addr;
        }
        uint16_t before = board->last;

        vcsar_bus(board, (uint16_t)addr);
        if (!(addr & 0x1000u)) {
            while (ADDR_IN == addr)
                ;
            continue;
        }
        if (vcsar_is_request(board, (uint16_t)addr, before)) {
            vcsar_load(board, vcs_sample_store(addr));
            continue;
        }
        DATA_OUT(vcsar_access(board, (uint16_t)addr));
        DATA_DRIVE;
        while (ADDR_IN == addr)
            ;
        DATA_RELEASE;
    }
}

/* A booted game, on the board it shipped on. Its own loop, so its decode costs a client's
 * nothing: a client's loop has no cycles to spare after a store. Never returns; a power
 * cycle resets core1. */
static __noinline void __not_in_flash_func(vcs_serve_game)(void)
{
    vcsmap_t *map = &fuji_mem.map;
    uint32_t addr, prev = 0xFFFFFFFFu;

    for (;;) {
        while ((addr = ADDR_IN) != prev)
            prev = addr;

        if (!(addr & 0x1000u)) {
            /* UA and FE switch on addresses below A12. Most of those accesses need only the
             * address, so that work is done while the access runs, then the loop waits for
             * it to end: done after it, the work would come out of the next fetch. */
            if (map->watch_low) {
                if (vcsmap_low_needs_bus(map, addr)) {
                    vcsmap_touch(map, (uint16_t)addr, -1, vcs_sample_store(addr));
                } else {
                    vcsmap_touch(map, (uint16_t)addr, -1, 0xFFu);
                    while (ADDR_IN == addr)
                        ;
                }
                prev = 0xFFFFFFFFu;
            }
            continue;
        }

        uint32_t store = vcsmap_wport(map, addr);
        if (store) {
            /* A RAM write port: never driven, sampled. No board keeps a hotspot there, so the
             * byte is all there is to do before the next fetch. */
            map->ram[store - 1u] = vcs_sample_store(addr);
            prev = 0xFFFFFFFFu;
            continue;
        }

        /* The byte goes out first, through the read table; the bank switch it causes runs
         * while it is held. */
        uint8_t out = vcsmap_read(map, addr);

        DATA_OUT(out);
        DATA_DRIVE;
        vcsmap_touch(map, (uint16_t)addr, out, 0xFFu);
        while (ADDR_IN == addr)
            ;
        DATA_RELEASE;
        prev = 0xFFFFFFFFu;
    }
}

/* A booted game's loop. Its own function, so the DPC test costs vcs_serve_game() nothing. */
static __noinline void __not_in_flash_func(vcs_serve_booted)(void)
{
    if (fuji_mem.map.kind == VCSMAP_DPC)
        vcs_serve_dpc();
    if (fuji_mem.map.kind == VCSMAP_AR)
        vcs_serve_ar();
    vcs_serve_game();
}

void __not_in_flash_func(vcs_core1_main)(void)
{
    uint32_t addr, prev = 0xFFFFFFFFu;
    uint8_t data, dprev;
    uint8_t ev_a, ev_b;

    /* Interrupts off for the life of the loop. There is nothing else for this
     * core to do and nothing that may interrupt a bus cycle. */
    (void)save_and_disable_interrupts();

    /* Nothing between the RP and the edge: driving D0-D7 into a console that
     * is off would power it through its inputs. */
    while (!CONSOLE_ON)
        ;

    for (;;) {
        /* Wait for the address to settle: the thirteen lines do not change together, and a
         * mixed sample serves the wrong byte. */
        while ((addr = ADDR_IN) != prev)
            prev = addr;

        if (!(addr & 0x1000u)) {
            /* A12 low: something else answers, but UA switches on $0200-$027F and FE takes
             * its bank from the bus after $01FE, so sample the cycle when one of those is
             * mapped. */
            if (fuji_mem.map.watch_low) {
                data = 0;
                dprev = 0;
                while (ADDR_IN == addr) {
                    dprev = data;
                    data = (uint8_t)DATA_IN;
                }
                vcs_watch(&fuji_mem, (uint16_t)addr, dprev);
                prev = 0xFFFFFFFFu;
            }
            continue;
        }

        if (vcs_tristate((uint16_t)addr)) {
            /* A write-only page. Never drive it; sample it. */
            data = 0;
            dprev = 0;
            while (ADDR_IN == addr) {
                dprev = data;
                data = (uint8_t)DATA_IN;
            }

            switch (vcs_write(&fuji_mem, (uint16_t)addr, dprev, &ev_a, &ev_b)) {
            case VCS_EV_REG:
                /* A completed arm-and-commit, as the REGSEL/REGDATA pair fujimail.c
                 * decodes. */
                fuji_cart_note((uint16_t)(FN_H_REGSEL + ev_a));
                fuji_cart_note((uint16_t)(FN_H_REGDATA + ev_b));
                break;

            case VCS_EV_TX:
                fuji_cart_note((uint16_t)(FN_H_DATA + ev_b));
                break;

            case VCS_EV_PATHTX:
                /* One marker, expanded by core0 into 256 stream bytes. Doing
                 * it here would cost microseconds against an 838 ns budget. */
                fuji_cart_note(FN_H_PATHTX);
                break;

            case VCS_EV_PATHRAW:
                fuji_cart_note(FN_H_PATHRAW);
                break;


            case VCS_EV_BANK:
                /* Inline, never queued: the next fetch may already be from
                 * the new bank. */
                vcs_set_bank(&fuji_mem, ev_b);
                break;

            case VCS_EV_SWAP:
                fuji_cart_serve_staged();
                if (!fuji_mem.mailbox)
                    vcs_serve_booted();
                break;

            case VCS_EV_TEND:
                fuji_render_req = true; /* core0's: far too long for the loop */
                break;

            case VCS_EV_BLIT:
                fuji_blit_xform = ev_b;
                fuji_blit_req = true;
                break;

            default:
                break;                  /* arms, gate steps, blit latches */
            }
            prev = 0xFFFFFFFFu;         /* force a fresh settle */
            continue;
        }

        /* A page the cart drives. */
        DATA_OUT(vcs_read(&fuji_mem, (uint16_t)addr));
        DATA_DRIVE;
        /* The rest of a read is idle, so a pending path job runs here, a step at a time. */
        while (ADDR_IN == addr) {
            if (fuji_mem.path_job != VCS_JOB_NONE)
                vcs_path_step(&fuji_mem);
        }
        DATA_RELEASE;
        prev = 0xFFFFFFFFu;
    }
}
