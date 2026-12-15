/* fuji_store_cfg.h -- the card's push store, for pico/common's fuji_store.c: RAM for a 16K
 * cartridge, and one 64K flash block above the firmware for a bigger push, which the card
 * doesn't boot. The settings sit in the flash's last sector. */

#ifndef FUJI_STORE_CFG_H
#define FUJI_STORE_CFG_H

#define FUJI_STORE_RAM_SIZE   (16u * 1024)
#define FUJI_STORE_FLASH_OFF  0x00080000u   /* the firmware must stay below */
#define FUJI_STORE_FLASH_SIZE 0x00010000u
#define FUJI_STORE_IMAGE_MAX  FUJI_STORE_FLASH_SIZE

#endif /* FUJI_STORE_CFG_H */
