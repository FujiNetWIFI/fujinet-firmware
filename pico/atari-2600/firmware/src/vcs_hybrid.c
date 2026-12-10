/* vcs_hybrid.c -- core1 for a hybrid: an F6 or F4 game whose last bank keeps the mailbox
 * (fuji_mailbox.h, FN_R_BOARD). A file of its own, so each of the two loops inlines the
 * mailbox decode once: the client loop has no cycles to spare after a store.
 */

#include "pico/stdlib.h"

#include "fuji_cart.h"
#include "vcs_cart.h"
#include "vcs_bus.h"

/* vcs_serve_game()'s loop, with the FujiNet bank's write pages decoded as a client's are, after
 * the store. Bank selects and the swap are a FUJI client's alone. Never returns; a power cycle
 * resets core1. */
void __not_in_flash_func(vcs_serve_hybrid)(void)
{
    vcsmap_t *map = &fuji_mem.map;
    uint32_t addr, prev = 0xFFFFFFFFu;
    uint8_t ev_a, ev_b;

    for (;;) {
        while ((addr = ADDR_IN) != prev)
            prev = addr;

        if (!(addr & 0x1000u))
            continue;           /* F6 and F4 watch nothing below A12 */

        uint32_t store = vcsmap_wport(map, addr);
        if (store) {
            if (store <= VCSMAP_RAM_MAX) {
                map->ram[store - 1u] = vcs_sample_store(addr);
                prev = 0xFFFFFFFFu;
                continue;
            }
            switch (vcs_mailbox_write(&fuji_mem, (uint16_t)addr, vcs_sample_store(addr),
                                      &ev_a, &ev_b)) {
            case VCS_EV_REG:
                fuji_cart_note((uint16_t)(FN_H_REGSEL + ev_a));
                fuji_cart_note((uint16_t)(FN_H_REGDATA + ev_b));
                break;
            case VCS_EV_TX:
                fuji_cart_note((uint16_t)(FN_H_DATA + ev_b));
                break;
            case VCS_EV_PATHTX:
                fuji_cart_note(FN_H_PATHTX);
                break;
            case VCS_EV_PATHRAW:
                fuji_cart_note(FN_H_PATHRAW);
                break;
            case VCS_EV_TEND:
                fuji_render_req = true;
                break;
            case VCS_EV_BLIT:
                fuji_blit_xform = ev_b;
                fuji_blit_req = true;
                break;
            default:
                break;
            }
            prev = 0xFFFFFFFFu;
            continue;
        }

        uint8_t out = vcsmap_read(map, addr);

        DATA_OUT(out);
        DATA_DRIVE;
        vcsmap_touch(map, (uint16_t)addr, out, 0xFFu);
        while (ADDR_IN == addr) {
            if (fuji_mem.path_job != VCS_JOB_NONE)
                vcs_path_step(&fuji_mem);
        }
        DATA_RELEASE;
        prev = 0xFFFFFFFFu;
    }
}
