/* fujinet.c -- the card's side of the mailbox: fuji_port binds fujimail to the USB link,
 * and this says where a published byte goes, where a pushed image is kept, and who
 * handles the card's own registers.
 */

#include "pico/stdlib.h"

#include "fujinet.h"
#include "fuji_port.h"
#include "fuji_store.h"
#include "fuji_mailbox.h"
#include "zx_service.h"

static uint8_t port_rom_open(uint32_t size)
{
    zx_stage_image(NULL, 0);
    return fuji_store_open(size);
}

static uint8_t port_rom_close(uint32_t got, bool aborted, const char *mapper)
{
    const uint8_t *base;
    uint32_t kept;

    (void)mapper;
    base = fuji_store_close(aborted, &kept);
    if (aborted || base == NULL)
        return 0;
    if (got > kept)
        return FN_BOOT_ERR_TOOBIG;     /* outgrew the tier a size-0 OPEN chose */
    zx_stage_image(base, got);
    return 0;
}

static void port_arm_swap(void)
{
}

static const fuji_port_ops_t card_port = {
    .poke      = zx_poke,
    .rom_open  = port_rom_open,
    .rom_write = fuji_store_write,
    .rom_close = port_rom_close,
    .arm_swap  = port_arm_swap,
    .own_reg   = zx_own_register,
};

void fuji_service_init(void)
{
    fuji_port_init(&card_port);
}
