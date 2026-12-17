/* test_fujinet.c -- when the mailbox loop erases flash ahead, against stand-ins
 * for the cart, the store and the USB link.
 */

#include <assert.h>
#include <stdio.h>

#include "fujinet.h"
#include "fujimail.h"
#include "fuji_port.h"
#include "fujibus_usb.h"
#include "fuji_cart.h"
#include "fuji_store.h"

/* ---- stand-ins ---- */

volatile bool fuji_boot_armed;

static bool link_open;
static unsigned reads_waiting, reads_served, idle_erases;

bool fujibus_link_up(void) { return link_open; }
void fuji_port_init(const fuji_port_ops_t *ops) { (void)ops; }
void fujimail_read_hotspot(uint16_t offset) { (void)offset; reads_served++; }
void fuji_cart_poke(unsigned offset, uint8_t value) { (void)offset; (void)value; }
void fuji_store_idle(void) { idle_erases++; }

bool fuji_cart_next_read(uint16_t *offset)
{
    if (reads_waiting == 0)
        return false;
    reads_waiting--;
    *offset = 0;
    return true;
}

void fuji_cart_stage(const uint8_t *image, const astromap_plan_t *plan)
{
    (void)image;
    (void)plan;
}

uint8_t fuji_store_open(uint32_t size) { (void)size; return 0; }
void fuji_store_write(const uint8_t *chunk, unsigned len) { (void)chunk; (void)len; }

const uint8_t *fuji_store_close(bool aborted, uint32_t *kept)
{
    (void)aborted;
    if (kept)
        *kept = 0;
    return NULL;
}

static void reset_counts(void)
{
    reads_waiting = reads_served = idle_erases = 0;
}

/* ---- tests ---- */

/* A 45 ms erase while the ESP32-S3 enumerates the cart makes it miss
 * SET_ADDRESS, and the cart never comes up. */
static void test_no_erase_before_the_link_opens(void)
{
    reset_counts();
    link_open = false;
    fuji_mailbox_service();
    fuji_mailbox_service();
    assert(idle_erases == 0);
}

static void test_quiet_open_link_erases(void)
{
    reset_counts();
    link_open = true;
    fuji_mailbox_service();
    assert(idle_erases == 1);
}

static void test_console_reads_come_first(void)
{
    reset_counts();
    link_open = true;
    reads_waiting = 2;
    fuji_mailbox_service();
    assert(reads_served == 2);
    assert(idle_erases == 0);
}

int main(void)
{
    test_no_erase_before_the_link_opens();
    test_quiet_open_link_erases();
    test_console_reads_come_first();
    printf("test_fujinet: all tests passed\n");
    return 0;
}
