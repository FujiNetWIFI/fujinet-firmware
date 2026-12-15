/* test_w5100.c -- the W5100 as the Z80 sees it, core1's zx_sn_reg_write() then core0's
 * zx_w5100.c, against a fake FujiNet: TCP client and server, UDP and DHCP as SpectraNet
 * sends them, the buffers' wrap, and the network calls each makes. */

#include <stdbool.h>
#include <string.h>

#include "check.h"
#include "zx_card.h"
#include "zx_w5100.h"

#define SOCK(sock, reg) (0x0400 + (sock) * 0x100 + (reg))
#define TX_BUF(sock)    (0x4000 + (sock) * 0x800)
#define RX_BUF(sock)    (0x6000 + (sock) * 0x800)

typedef struct {
    char url[64], dest[64];
    bool open, connected, open_fails, accepted;
    uint8_t incoming[2048], out[4096];
    unsigned incoming_len, out_len;
} fake_net_t;

static fake_net_t nets[4];

/* Run once, inside the next call of a command: the Z80 acting while a call is under way. */
static void (*during_call)(void);
static uint8_t during_cmd;
static uint8_t reply_data[1024];         /* FujiBus replies stop at 1K */
static uint32_t fake_ms = 1000;

static uint32_t fake_now(void)
{
    return fake_ms;
}

static void reply_with(fb_reply_t *reply, const void *data, unsigned length)
{
    CHECK(length <= sizeof(reply_data));
    if (length > sizeof(reply_data))
        length = sizeof(reply_data);
    memcpy(reply_data, data, length);
    reply->data = reply_data;
    reply->data_len = (uint16_t)length;
}

static void adapter_reply(fb_reply_t *reply)
{
    static const uint8_t addrs[16] = {192, 168, 1, 50, 192, 168, 1, 1, 255, 255, 255, 0,
                                      8, 8, 4, 4};
    uint8_t config[140];

    memset(config, 0, sizeof(config));
    memcpy(config + 97, addrs, sizeof(addrs));
    reply_with(reply, config, sizeof(config));
}

/* A server's port, as another open network device holds it. */
static bool port_held(const fake_net_t *net)
{
    for (unsigned idx = 0; idx < 4; idx++)
        if (&nets[idx] != net && nets[idx].open && strcmp(nets[idx].url, net->url) == 0
            && strncmp(net->url, "N:TCP://:", 9) == 0)
            return true;
    return false;
}

static void net_read(fake_net_t *net, const fb_param_t *params, fb_reply_t *reply)
{
    unsigned want = params[0].value < net->incoming_len ? params[0].value : net->incoming_len;

    reply_with(reply, net->incoming, want);
    memmove(net->incoming, net->incoming + want, net->incoming_len - want);
    net->incoming_len -= want;
}

static fb_status_t fake_transact(uint8_t device, uint8_t cmd, const fb_param_t *params,
                                 unsigned nparams, const uint8_t *payload, uint16_t length,
                                 uint32_t timeout_ms, fb_reply_t *reply)
{
    fake_net_t *net = &nets[(device - 0x71) & 3];
    unsigned request = 6u + length + (nparams ? nparams - 1u : 0u);
    uint8_t status[4];

    (void)timeout_ms;
    if (during_call && cmd == during_cmd) {
        void (*hook)(void) = during_call;

        during_call = NULL;
        hook();
    }
    for (unsigned idx = 0; idx < nparams; idx++)
        request += params[idx].size;
    if (request > FB_REQUEST_MAX)
        return FB_ETOOBIG;                            /* as fujibus_build_request() refuses */
    reply->device = device;
    reply->command = 0x06;
    reply->data = NULL;
    reply->data_len = 0;
    if (device == 0x70) {
        adapter_reply(reply);
        return FB_OK;
    }
    switch (cmd) {
    case 'O':
        memset(net->url, 0, sizeof(net->url));
        memcpy(net->url, payload, length);
        net->open = !net->open_fails && !port_held(net);
        reply->command = net->open ? 0x06 : 0x15;
        break;
    case 'C':
        net->open = false;
        break;
    case 'W':
        memcpy(net->out + net->out_len, payload, length);
        net->out_len += length;
        break;
    case 'S':
        status[0] = (uint8_t)net->incoming_len;
        status[1] = (uint8_t)(net->incoming_len >> 8);
        status[2] = net->connected;
        status[3] = 1;
        reply_with(reply, status, sizeof(status));
        break;
    case 'R':
        net_read(net, params, reply);
        break;
    case 'A':
        net->accepted = true;
        break;
    case 'D':
        memset(net->dest, 0, sizeof(net->dest));
        memcpy(net->dest, payload, length);
        break;
    case 'r':
        reply_with(reply, "10.0.0.5:53\x9b", 12);
        break;
    default:
        reply->command = 0x15;
        break;
    }
    return FB_OK;
}

static zx_bus_t bus;

/* The Z80's write: core1 takes it, then core0 hears of it if core1 says so. */
static void zx_write(uint16_t addr, uint8_t data)
{
    int event;

    if (addr >= 0x1000) {                             /* the buffers: plain RAM */
        zx_w5100[addr] = data;
        return;
    }
    event = zx_sn_reg_write(&bus, addr, data);
    if (event == ZX_EV_W5100)
        zx_w5100_write(addr, data);
    else if (event == ZX_EV_SN_SEND)
        zx_w5100_send(bus.note_offset);
}

/* The Z80 closes socket 0 and opens it again. core1 takes both writes at once; core0 hears
 * of them only once the call it is in returns, from late_events. */
static uint8_t late_events[4];
static unsigned late_count;

static void z80_reopen(void)
{
    static const uint8_t writes[] = {0x10, 0x01};

    for (unsigned idx = 0; idx < sizeof(writes); idx++)
        if (zx_sn_reg_write(&bus, SOCK(0, 0x01), writes[idx]) == ZX_EV_W5100)
            late_events[late_count++] = writes[idx];
}

static void hear_late_events(void)
{
    for (unsigned idx = 0; idx < late_count; idx++)
        zx_w5100_write(SOCK(0, 0x01), late_events[idx]);
    late_count = 0;
}

static void zx_write16(uint16_t addr, uint16_t value)
{
    zx_write(addr, (uint8_t)(value >> 8));
    zx_write((uint16_t)(addr + 1), (uint8_t)value);
}

static uint16_t reg16(uint16_t addr)
{
    return (uint16_t)((zx_w5100[addr] << 8) | zx_w5100[addr + 1]);
}

static void poll(void)
{
    fake_ms += 20;
    zx_w5100_service();
}

static void setup(void)
{
    memset(nets, 0, sizeof(nets));
    during_call = NULL;
    late_count = 0;
    bus.sn_regs = zx_w5100;
    zx_w5100_init(fake_transact, fake_now);
}

static void test_reset(void)
{
    setup();
    CHECK_EQ(zx_w5100[0x1A], 0x55);
    CHECK_EQ(zx_w5100[0x1B], 0x55);
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x00);
    CHECK_EQ(reg16(SOCK(3, 0x20)), 2048);
    zx_write(SOCK(0, 0x03), 0x17);                    /* the chip's own */
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x00);
    zx_write16(SOCK(0, 0x26), 0x1234);
    CHECK_EQ(reg16(SOCK(0, 0x26)), 0);
}

static void open_tcp_client(void)
{
    zx_write(SOCK(0, 0x00), 0x01);
    zx_write(SOCK(0, 0x01), 0x01);
    CHECK_EQ(zx_w5100[SOCK(0, 0x01)], 0);
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x13);
    zx_write(SOCK(0, 0x0C), 10);
    zx_write(SOCK(0, 0x0D), 0);
    zx_write(SOCK(0, 0x0E), 0);
    zx_write(SOCK(0, 0x0F), 2);
    zx_write16(SOCK(0, 0x10), 8080);
    zx_write(SOCK(0, 0x01), 0x04);
}

static void test_tcp_client(void)
{
    setup();
    open_tcp_client();
    CHECK(strcmp(nets[0].url, "N:TCP://10.0.0.2:8080") == 0);
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x17);
    CHECK_EQ(zx_w5100[SOCK(0, 0x02)], 0x01);
    zx_write(SOCK(0, 0x02), 0x01);                    /* write 1 to clear */
    CHECK_EQ(zx_w5100[SOCK(0, 0x02)], 0x00);

    /* send: the bytes up to TX_WR */
    memcpy(&zx_w5100[TX_BUF(0)], "HELLO", 5);
    zx_write16(SOCK(0, 0x24), 5);
    CHECK_EQ(reg16(SOCK(0, 0x20)), 2043);
    zx_write(SOCK(0, 0x01), 0x20);
    CHECK_EQ(nets[0].out_len, 5);
    CHECK(memcmp(nets[0].out, "HELLO", 5) == 0);
    CHECK_EQ(reg16(SOCK(0, 0x22)), 5);
    CHECK_EQ(reg16(SOCK(0, 0x20)), 2048);
    CHECK(zx_w5100[SOCK(0, 0x02)] & 0x10);

    /* receive: RSR, the bytes, RECV moves RX_RD */
    memcpy(nets[0].incoming, "WORLD", 5);
    nets[0].incoming_len = 5;
    nets[0].connected = true;
    poll();
    CHECK_EQ(reg16(SOCK(0, 0x26)), 5);
    CHECK(memcmp(&zx_w5100[RX_BUF(0)], "WORLD", 5) == 0);
    CHECK(zx_w5100[SOCK(0, 0x02)] & 0x04);
    zx_write16(SOCK(0, 0x28), 5);
    zx_write(SOCK(0, 0x01), 0x40);
    CHECK_EQ(reg16(SOCK(0, 0x26)), 0);

    /* the peer goes: CLOSE_WAIT, then CLOSE closes the channel */
    nets[0].connected = false;
    poll();
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x1C);
    CHECK(zx_w5100[SOCK(0, 0x02)] & 0x02);
    zx_write(SOCK(0, 0x01), 0x10);
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x00);
    CHECK(!nets[0].open);
}

static void test_wrap(void)
{
    setup();
    open_tcp_client();
    nets[0].connected = true;

    /* the pointers run on past 2K; the buffer wraps under them */
    for (unsigned idx = 0; idx < 2045; idx++)
        zx_w5100[TX_BUF(0) + idx] = 'x';
    zx_write16(SOCK(0, 0x24), 2045);
    zx_write(SOCK(0, 0x01), 0x20);
    nets[0].out_len = 0;
    memcpy(&zx_w5100[TX_BUF(0) + 2045], "ABC", 3);
    memcpy(&zx_w5100[TX_BUF(0)], "DEF", 3);
    zx_write16(SOCK(0, 0x24), 2051);
    zx_write(SOCK(0, 0x01), 0x20);
    CHECK_EQ(nets[0].out_len, 6);
    CHECK(memcmp(nets[0].out, "ABCDEF", 6) == 0);

    memset(nets[0].incoming, 'y', 2046);
    nets[0].incoming_len = 2046;
    for (unsigned idx = 0; idx < 4; idx++)
        poll();
    CHECK_EQ(reg16(SOCK(0, 0x26)), 2046);
    zx_write16(SOCK(0, 0x28), 2046);
    zx_write(SOCK(0, 0x01), 0x40);
    memcpy(nets[0].incoming, "0123", 4);
    nets[0].incoming_len = 4;
    poll();
    CHECK_EQ(reg16(SOCK(0, 0x26)), 4);
    CHECK(memcmp(&zx_w5100[RX_BUF(0) + 2046], "01", 2) == 0);
    CHECK(memcmp(&zx_w5100[RX_BUF(0)], "23", 2) == 0);
}

/* A request holds 376 bytes of a WRITE: TCP goes in pieces, a longer datagram can't go. */
static void test_send_limits(void)
{
    setup();
    open_tcp_client();
    nets[0].connected = true;
    nets[0].out_len = 0;
    for (unsigned idx = 0; idx < 1000; idx++)
        zx_w5100[TX_BUF(0) + idx] = (uint8_t)idx;
    zx_write16(SOCK(0, 0x24), 1000);
    zx_write(SOCK(0, 0x01), 0x20);
    CHECK_EQ(nets[0].out_len, 1000);
    CHECK_EQ(nets[0].out[999], (uint8_t)999);
    CHECK(zx_w5100[SOCK(0, 0x02)] & 0x10);           /* SEND_OK */

    zx_write(SOCK(2, 0x00), 0x02);
    zx_write16(SOCK(2, 0x04), 1234);
    zx_write(SOCK(2, 0x01), 0x01);
    zx_write16(SOCK(2, 0x10), 53);
    zx_write16(SOCK(2, 0x24), 400);
    zx_write(SOCK(2, 0x01), 0x20);
    CHECK_EQ(nets[2].out_len, 0);
    CHECK(zx_w5100[SOCK(2, 0x02)] & 0x08);           /* TIMEOUT */
    CHECK(!(zx_w5100[SOCK(2, 0x02)] & 0x10));
}

static void test_connect_fails(void)
{
    setup();
    nets[0].open_fails = true;
    open_tcp_client();
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x00);
    CHECK(zx_w5100[SOCK(0, 0x02)] & 0x08);
}

static void test_listen(void)
{
    setup();
    zx_write(SOCK(1, 0x00), 0x01);
    zx_write16(SOCK(1, 0x04), 23);
    zx_write(SOCK(1, 0x01), 0x01);
    zx_write(SOCK(1, 0x01), 0x02);
    CHECK(strcmp(nets[1].url, "N:TCP://:23") == 0);
    CHECK_EQ(zx_w5100[SOCK(1, 0x03)], 0x14);
    poll();
    CHECK_EQ(zx_w5100[SOCK(1, 0x03)], 0x14);
    nets[1].connected = true;
    poll();
    CHECK(nets[1].accepted);
    CHECK_EQ(zx_w5100[SOCK(1, 0x03)], 0x17);
    CHECK(zx_w5100[SOCK(1, 0x02)] & 0x01);
}

static void test_udp(void)
{
    static const uint8_t header[8] = {10, 0, 0, 5, 0, 53, 0, 3};

    setup();
    zx_write(SOCK(2, 0x00), 0x02);
    zx_write16(SOCK(2, 0x04), 1234);
    zx_write(SOCK(2, 0x01), 0x01);
    CHECK(!nets[2].open);                             /* bound at its first send */
    CHECK_EQ(zx_w5100[SOCK(2, 0x03)], 0x22);

    zx_write(SOCK(2, 0x0C), 10);
    zx_write(SOCK(2, 0x0D), 0);
    zx_write(SOCK(2, 0x0E), 0);
    zx_write(SOCK(2, 0x0F), 5);
    zx_write16(SOCK(2, 0x10), 53);
    memcpy(&zx_w5100[TX_BUF(2)], "ask", 3);
    zx_write16(SOCK(2, 0x24), 3);
    zx_write(SOCK(2, 0x01), 0x20);
    CHECK(strcmp(nets[2].url, "N:UDP://:1234") == 0);
    CHECK(strcmp(nets[2].dest, "N:10.0.0.5:53") == 0);
    CHECK(memcmp(nets[2].out, "ask", 3) == 0);

    memcpy(nets[2].incoming, "ans", 3);
    nets[2].incoming_len = 3;
    poll();
    CHECK_EQ(reg16(SOCK(2, 0x26)), 11);
    CHECK(memcmp(&zx_w5100[RX_BUF(2)], header, sizeof(header)) == 0);
    CHECK(memcmp(&zx_w5100[RX_BUF(2) + 8], "ans", 3) == 0);
}

static void dhcp_send(uint8_t type)
{
    uint8_t msg[248];

    memset(msg, 0, sizeof(msg));
    msg[0] = 1;
    msg[4] = 0xDE;
    msg[7] = 0xEF;
    msg[28] = 0x02;
    msg[236] = 99;
    msg[237] = 130;
    msg[238] = 83;
    msg[239] = 99;
    msg[240] = 53;
    msg[241] = 1;
    msg[242] = type;
    msg[243] = 0xFF;
    zx_write(SOCK(3, 0x0C), 255);
    memcpy(&zx_w5100[TX_BUF(3) + (reg16(SOCK(3, 0x22)) & 0x7FF)], msg, sizeof(msg));
    zx_write16(SOCK(3, 0x24), (uint16_t)(reg16(SOCK(3, 0x22)) + sizeof(msg)));
    zx_write(SOCK(3, 0x01), 0x20);
}

static void test_dhcp(void)
{
    const uint8_t *offer = &zx_w5100[RX_BUF(3)];
    const uint8_t *bootp = offer + 8;

    setup();
    zx_write(SOCK(3, 0x00), 0x02);
    zx_write16(SOCK(3, 0x04), 68);
    zx_write(SOCK(3, 0x01), 0x01);
    CHECK_EQ(zx_w5100[SOCK(3, 0x03)], 0x22);
    CHECK(!nets[3].open);

    dhcp_send(1);
    CHECK_EQ(reg16(SOCK(3, 0x26)), 308);
    CHECK_EQ(offer[0], 192);
    CHECK_EQ(offer[3], 1);
    CHECK_EQ((offer[4] << 8) | offer[5], 67);
    CHECK_EQ((offer[6] << 8) | offer[7], 300);
    CHECK_EQ(bootp[0], 2);
    CHECK_EQ(bootp[4], 0xDE);
    CHECK_EQ(bootp[7], 0xEF);
    CHECK_EQ(bootp[16], 192);
    CHECK_EQ(bootp[19], 50);
    CHECK_EQ(bootp[28], 0x02);
    CHECK_EQ(bootp[240], 53);
    CHECK_EQ(bootp[242], 2);

    zx_write16(SOCK(3, 0x28), 308);
    zx_write(SOCK(3, 0x01), 0x40);
    dhcp_send(3);
    CHECK_EQ(reg16(SOCK(3, 0x26)), 308);
    CHECK_EQ(zx_w5100[RX_BUF(3) + 308 + 8 + 242], 5);

    /* MR's reset closes everything */
    zx_write(0x0000, 0x80);
    CHECK_EQ(zx_w5100[SOCK(3, 0x03)], 0x00);
    CHECK_EQ(reg16(SOCK(3, 0x26)), 0);
}

/* A socket reopened keeps the last one's Sn_PORT until it is given its own: the TNFS
 * socket after DHCP's. */
static void test_reopen_rebinds(void)
{
    setup();
    zx_write(SOCK(0, 0x00), 0x02);
    zx_write(SOCK(0, 0x01), 0x01);
    zx_write16(SOCK(0, 0x04), 68);
    zx_write(SOCK(0, 0x01), 0x10);
    zx_write(SOCK(0, 0x01), 0x01);
    zx_write16(SOCK(0, 0x04), 0x7800);
    CHECK(strcmp(nets[0].url, "N:UDP://:30720") == 0);
    CHECK(nets[0].open);
}

/* SpectraNet's own order: SOCKET opens with no port, SENDTO sets it (MSB, LSB) and the
 * destination, RECVFROM takes the 8-byte header then the data, clearing RECV each time. */
static void test_spectranet_udp(void)
{
    uint8_t msg[248];
    uint8_t *sock = &zx_w5100[SOCK(3, 0)];

    setup();
    zx_write(SOCK(3, 0x02), 0x1F);
    zx_write(SOCK(3, 0x00), 0x02);
    zx_write(SOCK(3, 0x01), 0x01);
    CHECK_EQ(sock[0x03], 0x22);                       /* at once, as F_hwopensock reads it */
    CHECK(!nets[3].open);
    for (unsigned idx = 0; idx < 4; idx++)
        zx_write(SOCK(3, 0x0C + idx), 0xFF);
    zx_write(SOCK(3, 0x11), 67);
    zx_write(SOCK(3, 0x10), 0);
    zx_write(SOCK(3, 0x04), 0);
    zx_write(SOCK(3, 0x05), 68);

    memset(msg, 0, sizeof(msg));
    msg[1] = 1;
    msg[240] = 53;
    msg[241] = 1;
    msg[242] = 1;
    msg[243] = 0xFF;
    CHECK_EQ(reg16(SOCK(3, 0x20)), 2048);
    memcpy(&zx_w5100[TX_BUF(3)], msg, sizeof(msg));
    zx_write16(SOCK(3, 0x24), sizeof(msg));
    CHECK_EQ(reg16(SOCK(3, 0x20)), 2048 - sizeof(msg));
    zx_write(SOCK(3, 0x01), 0x20);
    CHECK(!nets[3].open);                             /* answered on the card */
    CHECK_EQ(reg16(SOCK(3, 0x20)), 2048);
    CHECK(sock[0x02] & 0x04);
    CHECK_EQ(reg16(SOCK(3, 0x26)), 308);

    zx_write(SOCK(3, 0x02), 0x04);
    CHECK(!(sock[0x02] & 0x04));
    zx_write16(SOCK(3, 0x28), 8);
    zx_write(SOCK(3, 0x01), 0x40);
    CHECK_EQ(reg16(SOCK(3, 0x26)), 300);
    CHECK(sock[0x02] & 0x04);                         /* RECV again: data is left */
    zx_write(SOCK(3, 0x02), 0x04);
    zx_write16(SOCK(3, 0x28), 308);
    zx_write(SOCK(3, 0x01), 0x40);
    CHECK_EQ(reg16(SOCK(3, 0x26)), 0);
    CHECK(!(sock[0x02] & 0x04));
}

/* ACCEPT's new listener waits for the accepted connection to give the port back. */
static void test_listen_again(void)
{
    setup();
    zx_write(SOCK(1, 0x00), 0x01);
    zx_write16(SOCK(1, 0x04), 23);
    zx_write(SOCK(1, 0x01), 0x01);
    zx_write(SOCK(1, 0x01), 0x02);
    nets[1].connected = true;
    poll();
    CHECK_EQ(zx_w5100[SOCK(1, 0x03)], 0x17);

    zx_write(SOCK(2, 0x00), 0x01);
    zx_write(SOCK(2, 0x01), 0x01);
    zx_write16(SOCK(2, 0x04), 23);
    zx_write(SOCK(2, 0x01), 0x02);
    CHECK_EQ(zx_w5100[SOCK(2, 0x03)], 0x14);          /* still listening, not yet open */
    CHECK(!nets[2].open);
    fake_ms += 300;
    poll();
    CHECK(!nets[2].open);

    zx_write(SOCK(1, 0x01), 0x10);                    /* the connection closes */
    fake_ms += 300;
    poll();
    CHECK(nets[2].open);
    CHECK(strcmp(nets[2].url, "N:TCP://:23") == 0);
    CHECK_EQ(zx_w5100[SOCK(2, 0x03)], 0x14);
}

/* core0 only moves a socket on from the state it left, so a CLOSE the Z80 wrote first
 * stands. */
static void test_close_wins(void)
{
    setup();
    zx_write(SOCK(1, 0x00), 0x01);
    zx_write16(SOCK(1, 0x04), 23);
    zx_write(SOCK(1, 0x01), 0x01);
    zx_write(SOCK(1, 0x01), 0x02);
    nets[1].connected = true;
    zx_w5100[SOCK(1, 0x03)] = 0x00;                   /* core1's CLOSE, not yet core0's */
    poll();
    CHECK_EQ(zx_w5100[SOCK(1, 0x03)], 0x00);
    CHECK(!nets[1].accepted);
}

/* A read that ends after the Z80 reopened its socket brought the old connection's bytes:
 * none of them, nor their count or RECV, reaches the new socket. */
static void test_reopen_during_read(void)
{
    setup();
    open_tcp_client();
    zx_write(SOCK(0, 0x02), 0x01);
    memcpy(nets[0].incoming, "OLD", 3);
    nets[0].incoming_len = 3;
    nets[0].connected = true;
    during_cmd = 'R';
    during_call = z80_reopen;
    poll();
    CHECK(during_call == NULL);
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x13);
    CHECK_EQ(reg16(SOCK(0, 0x26)), 0);
    CHECK(!(zx_w5100[SOCK(0, 0x02)] & 0x04));
    hear_late_events();
    CHECK_EQ(reg16(SOCK(0, 0x26)), 0);
    CHECK_EQ(reg16(SOCK(0, 0x2A)), 0);

    /* UDP opens straight into its state, so only the count of OPENs tells */
    setup();
    zx_write(SOCK(0, 0x00), 0x02);
    zx_write16(SOCK(0, 0x04), 1234);
    zx_write(SOCK(0, 0x01), 0x01);
    zx_write16(SOCK(0, 0x24), 0);
    zx_write(SOCK(0, 0x01), 0x20);                    /* bound by a send */
    CHECK(nets[0].open);
    memcpy(nets[0].incoming, "old", 3);
    nets[0].incoming_len = 3;
    during_cmd = 'r';
    during_call = z80_reopen;
    poll();
    CHECK(during_call == NULL);
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x22);
    CHECK_EQ(reg16(SOCK(0, 0x26)), 0);
    CHECK(!(zx_w5100[SOCK(0, 0x02)] & 0x04));
    hear_late_events();
    CHECK_EQ(reg16(SOCK(0, 0x26)), 0);
}

/* A connect that ends after the Z80 reopened its socket leaves the new one alone. */
static void test_reopen_during_connect(void)
{
    setup();
    during_cmd = 'O';
    during_call = z80_reopen;
    open_tcp_client();
    CHECK(during_call == NULL);
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x13);
    CHECK(!(zx_w5100[SOCK(0, 0x02)] & 0x01));
    hear_late_events();
    CHECK(!nets[0].open);
    CHECK_EQ(zx_w5100[SOCK(0, 0x03)], 0x13);
}

int main(void)
{
    test_reset();
    test_tcp_client();
    test_wrap();
    test_send_limits();
    test_connect_fails();
    test_listen();
    test_udp();
    test_dhcp();
    test_spectranet_udp();
    test_reopen_rebinds();
    test_listen_again();
    test_close_wins();
    test_reopen_during_read();
    test_reopen_during_connect();
    return check_done("test_w5100");
}
