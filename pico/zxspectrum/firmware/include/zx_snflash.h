/* zx_snflash.h -- SpectraNet's flash, an Am29F010, on core0: 128K in RAM that its command
 * sequences change. Every command takes at once, so a program or an erase is done by the
 * time the Z80 polls for it. The changed image is saved to the RP's flash when the writes
 * stop.
 */

#ifndef ZX_SNFLASH_H
#define ZX_SNFLASH_H

#include <stdbool.h>
#include <stdint.h>

#define ZX_SN_FLASH_SIZE   0x20000u
#define ZX_SN_SECTOR_SIZE  0x4000u     /* the Am29F010's 16K sectors */

/* image is the 128K the flash pages show; the commands change it. */
void zx_snflash_init(uint8_t *image);

/* The Z80 wrote data at flash address addr (page * 4K + offset). */
void zx_snflash_write(uint32_t addr, uint8_t data);

/* True once since the image changed; the caller saves it. */
bool zx_snflash_changed(void);

#endif /* ZX_SNFLASH_H */
