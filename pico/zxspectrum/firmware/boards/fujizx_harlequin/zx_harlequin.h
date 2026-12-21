/* zx_harlequin.h -- Harlequin-FN's core0 side (zx_harlequin.c): the ROM set loaded and the Z80
 * held until core1 serves it, the AY played. zx_board_rp.h calls these. */
#ifndef ZX_HARLEQUIN_H
#define ZX_HARLEQUIN_H

#include <stdbool.h>

#include "zx_service.h"

/* Before the service: load the ROM set (step: to the next one), start the AY, hold the Z80 in
 * reset. true: the card stays off (the card-off DIP with a flash in U2), the Z80 let go. */
bool zx_hq_start(bool flash_fitted, bool ay_fitted, bool card_off, bool step,
                 const zx_platform_t *platform);

/* core1 serves the bus: the Z80 may start. */
void zx_board_running(void);

/* Every pass of core0's loop: the AY's samples ahead of its DMA. */
void zx_board_service(void);

#endif /* ZX_HARLEQUIN_H */
