/* zx_w5100.c -- SpectraNet's W5100 played over FujiNet network devices, core0's half: TCP
 * as a client or a one-client server, UDP a datagram at a time under the 8-byte header the
 * chip adds. DHCP is answered here from the FujiNet's own settings. core1 moves registers
 * too, so the status only changes from the state this side expects, Sn_IR only gains bits,
 * and RX_RSR and TX_FSR are written until the Z80's pointer holds still across the write.
 */

#include "zx_w5100.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "zx_card.h"

uint8_t zx_w5100[ZX_W5100_SIZE];

#define MR_RESET      0x80u
#define RTR_DEFAULT   0x07D0u     /* the chip's reset values */
#define RCR_DEFAULT   8u
#define MSR_2K_EACH   0x55u

#define TX_BASE       0x4000u
#define RX_BASE       0x6000u
#define BUF_MASK      (ZX_W5100_BUF_SIZE - 1)
#define UDP_HEADER    8u          /* source address, port, then the length */

#define OPEN_RW       12u
#define CALL_MS       5000u
#define POLL_MS       10u
#define LISTEN_MS     250u        /* how often a listen waits on a port another socket holds */
#define WRITE_MAX     (FB_REQUEST_MAX - 8u)  /* past WRITE's header and 2-byte length */
#define READ_MAX      1024u       /* a read: FujiBus replies stop at 1K */

#define DHCP_CLIENT   68u
#define DHCP_SERVER   67u
#define DHCP_REPLY    300u        /* a BOOTP reply, padded as servers pad it */
#define DHCP_LEASE    86400u
#define ADAPTER_IP    97u         /* AdapterConfig: local IP, gateway, netmask, DNS */
#define BOOTP_OPTIONS 240u        /* the options start after the magic cookie */

enum dhcp_option {
    DHCP_OPT_NETMASK = 1,
    DHCP_OPT_ROUTER = 3,
    DHCP_OPT_DNS = 6,
    DHCP_OPT_LEASE = 51,
    DHCP_OPT_TYPE = 53,
    DHCP_OPT_SERVER = 54,
    DHCP_OPT_END = 0xFF,
};

enum dhcp_type {
    DHCP_DISCOVER = 1,
    DHCP_OFFER = 2,
    DHCP_REQUEST = 3,
    DHCP_ACK = 5,
};

typedef struct {
    bool opened;                  /* its network device is open */
    bool bound;                   /* UDP: opened on its port */
    bool dhcp;                    /* bound to 68: answered here */
    uint16_t tx_rd, rx_wr;
    uint32_t next_poll, next_listen;
} sock_t;

static sock_t socks[ZX_W5100_SOCKETS];
static zx_transact_fn transact;
static uint32_t (*clock_ms)(void);
static uint8_t chunk[UDP_HEADER + READ_MAX];   /* static: core0's stack is 2K */

/* ---------------- the registers, shared with core1 ---------------- */

static uint8_t *sock_reg(unsigned sock_idx, unsigned reg)
{
    return &zx_w5100[ZX_W5100_SOCK_BASE + sock_idx * 0x100u + reg];
}

static uint16_t get16(const volatile uint8_t *reg)
{
    return (uint16_t)((reg[0] << 8) | reg[1]);
}

static void put16(volatile uint8_t *reg, uint16_t value)
{
    reg[0] = (uint8_t)(value >> 8);
    reg[1] = (uint8_t)value;
}

static uint16_t least(unsigned first, unsigned second)
{
    return (uint16_t)(first < second ? first : second);
}

static uint8_t state(unsigned sock_idx)
{
    return *(volatile uint8_t *)sock_reg(sock_idx, ZX_SN_SR);
}

/* core1 counts a socket's OPENs: what a FujiBus call brings back for a socket the Z80 has
 * reopened meanwhile is the old one's, and is dropped. */
static uint8_t opens(unsigned sock_idx)
{
    return *(volatile uint8_t *)sock_reg(sock_idx, ZX_SN_OPENS);
}

/* expected -> next, unless a command the Z80 has written since moved it on */
static void move_state(unsigned sock_idx, uint8_t expected, uint8_t next)
{
    __atomic_compare_exchange_n(sock_reg(sock_idx, ZX_SN_SR), &expected, next, false,
                                __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

static void raise_irq(unsigned sock_idx, uint8_t bits)
{
    __atomic_fetch_or(sock_reg(sock_idx, ZX_SN_IR), bits, __ATOMIC_SEQ_CST);
}

static void put_rsr(unsigned sock_idx)
{
    volatile uint8_t *rx_rd_reg = sock_reg(sock_idx, ZX_SN_RX_RD);
    uint16_t rx_wr = socks[sock_idx].rx_wr, rx_rd;

    put16(sock_reg(sock_idx, ZX_SN_RX_WR), rx_wr);
    do {
        rx_rd = get16(rx_rd_reg);
        put16(sock_reg(sock_idx, ZX_SN_RX_RSR), (uint16_t)(rx_wr - rx_rd));
    } while (get16(rx_rd_reg) != rx_rd);
}

static void put_fsr(unsigned sock_idx)
{
    volatile uint8_t *tx_wr_reg = sock_reg(sock_idx, ZX_SN_TX_WR);
    uint16_t tx_rd = socks[sock_idx].tx_rd, tx_wr;

    put16(sock_reg(sock_idx, ZX_SN_TX_RD), tx_rd);
    do {
        tx_wr = get16(tx_wr_reg);
        put16(sock_reg(sock_idx, ZX_SN_TX_FSR),
              (uint16_t)(ZX_W5100_BUF_SIZE - (uint16_t)(tx_wr - tx_rd)));
    } while (get16(tx_wr_reg) != tx_wr);
}

/* ---------------- the network devices ---------------- */

static bool net_call(unsigned sock_idx, uint8_t command, const fb_param_t *params,
                     unsigned nparams, const uint8_t *payload, uint16_t length,
                     fb_reply_t *reply)
{
    fb_reply_t spare;

    if (!reply)
        reply = &spare;
    return transact((uint8_t)(FUJI_DEVICEID_NET_FIRST + sock_idx), command, params, nparams,
                    payload, length, CALL_MS, reply) == FB_OK
           && reply->command == CMD_FUJI_ACK;
}

static bool net_open(unsigned sock_idx, const char *url)
{
    static const fb_param_t params[] = {{OPEN_RW, 1}, {0, 1}};

    socks[sock_idx].opened = net_call(sock_idx, CMD_NET_OPEN, params, 2, (const uint8_t *)url,
                                      (uint16_t)strlen(url), NULL);
    return socks[sock_idx].opened;
}

static void net_close(unsigned sock_idx)
{
    if (socks[sock_idx].opened)
        net_call(sock_idx, CMD_NET_CLOSE, NULL, 0, NULL, 0, NULL);
    socks[sock_idx].opened = false;
}

/* Bytes waiting and whether the peer is still there, from STATUS. */
static bool net_status(unsigned sock_idx, uint16_t *waiting, bool *connected)
{
    fb_reply_t reply;

    if (!net_call(sock_idx, CMD_NET_STATUS, NULL, 0, NULL, 0, &reply) || reply.data_len < 4)
        return false;
    *waiting = (uint16_t)(reply.data[0] | (reply.data[1] << 8));
    *connected = reply.data[2] != 0;
    return true;
}

/* Into chunk, after room for a UDP header. */
static uint16_t net_read(unsigned sock_idx, uint16_t want)
{
    fb_param_t param = {want, 2};
    fb_reply_t reply;
    uint16_t got;

    if (!net_call(sock_idx, CMD_NET_READ, &param, 1, NULL, 0, &reply))
        return 0;
    got = least(reply.data_len, want);
    memcpy(chunk + UDP_HEADER, reply.data, got);
    return got;
}

/* TCP in pieces; a datagram is one WRITE, as the FujiNet sends one datagram a WRITE, so
 * one longer than a request holds can't go. False if any of it didn't. */
static bool net_write(unsigned sock_idx, const uint8_t *data, uint16_t length, bool datagram)
{
    if (datagram && length > WRITE_MAX)
        return false;
    for (uint16_t done = 0; done < length;) {
        uint16_t part = least((unsigned)(length - done), WRITE_MAX);
        fb_param_t param = {part, 2};

        if (!net_call(sock_idx, CMD_NET_WRITE, &param, 1, data + done, part, NULL))
            return false;
        done = (uint16_t)(done + part);
    }
    return true;
}

static void address_text(unsigned sock_idx, const char *prefix, char *out, size_t size)
{
    const uint8_t *addr = sock_reg(sock_idx, ZX_SN_DIPR);

    snprintf(out, size, "%s%u.%u.%u.%u:%u", prefix, addr[0], addr[1], addr[2], addr[3],
             get16(sock_reg(sock_idx, ZX_SN_DPORT)));
}

/* ---------------- the receive buffer ---------------- */

static uint16_t rx_room(unsigned sock_idx)
{
    uint16_t used = (uint16_t)(socks[sock_idx].rx_wr - get16(sock_reg(sock_idx, ZX_SN_RX_RD)));

    return used >= ZX_W5100_BUF_SIZE ? 0 : (uint16_t)(ZX_W5100_BUF_SIZE - used);
}

/* since is opens() when the data was asked for. */
static void rx_put(unsigned sock_idx, uint8_t since, const uint8_t *data, uint16_t length)
{
    sock_t *sock = &socks[sock_idx];
    uint8_t *base = &zx_w5100[RX_BASE + sock_idx * ZX_W5100_BUF_SIZE];
    uint8_t status = state(sock_idx);

    if (opens(sock_idx) != since
        || (status != ZX_SN_SR_ESTABLISHED && status != ZX_SN_SR_CLOSE_WAIT
            && status != ZX_SN_SR_UDP))
        return;
    for (uint16_t idx = 0; idx < length; idx++)
        base[(sock->rx_wr + idx) & BUF_MASK] = data[idx];
    sock->rx_wr = (uint16_t)(sock->rx_wr + length);
    put_rsr(sock_idx);
    raise_irq(sock_idx, ZX_SN_IR_RECV);
}

/* ---------------- DHCP, answered here ---------------- */

static uint8_t *dhcp_option(uint8_t *out, uint8_t code, const uint8_t *value, uint8_t length)
{
    *out++ = code;
    *out++ = length;
    memcpy(out, value, length);
    return out + length;
}

/* The message type a DHCP request asks with, from its options. */
static uint8_t dhcp_type(const uint8_t *msg, uint16_t length)
{
    for (uint16_t pos = BOOTP_OPTIONS; pos + 2 < length && msg[pos] != DHCP_OPT_END;
         pos = (uint16_t)(pos + 2 + msg[pos + 1]))
        if (msg[pos] == DHCP_OPT_TYPE)
            return msg[pos + 2];
    return 0;
}

/* DISCOVER gets an OFFER and REQUEST an ACK, both of the FujiNet's own address. */
static void dhcp_answer(unsigned sock_idx, uint8_t since, const uint8_t *msg, uint16_t length)
{
    static const uint8_t lease[4] = {DHCP_LEASE >> 24, (DHCP_LEASE >> 16) & 0xFF,
                                     (DHCP_LEASE >> 8) & 0xFF, DHCP_LEASE & 0xFF};
    uint8_t reply[UDP_HEADER + DHCP_REPLY];
    fb_reply_t adapter;
    uint8_t type = dhcp_type(msg, length), answer;
    uint8_t *bootp = reply + UDP_HEADER, *opt;
    const uint8_t *local, *gateway, *netmask, *dns;

    if (length < BOOTP_OPTIONS || (type != DHCP_DISCOVER && type != DHCP_REQUEST)
        || rx_room(sock_idx) < sizeof(reply))
        return;
    if (transact(FUJI_DEVICEID_FUJINET, CMD_FUJI_GET_ADAPTERCONFIG, NULL, 0, NULL, 0, CALL_MS,
                 &adapter) != FB_OK
        || adapter.command != CMD_FUJI_ACK || adapter.data_len < ADAPTER_IP + 16)
        return;
    local = adapter.data + ADAPTER_IP;
    gateway = local + 4;
    netmask = local + 8;
    dns = local + 12;
    answer = type == DHCP_DISCOVER ? DHCP_OFFER : DHCP_ACK;

    memset(reply, 0, sizeof(reply));
    memcpy(reply, gateway, 4);                  /* the 8-byte header: from the server */
    reply[5] = DHCP_SERVER;
    reply[6] = DHCP_REPLY >> 8;
    reply[7] = DHCP_REPLY & 0xFF;
    bootp[0] = 2;                               /* BOOTREPLY */
    bootp[1] = 1;
    bootp[2] = 6;
    memcpy(bootp + 4, msg + 4, 4);              /* xid */
    memcpy(bootp + 10, msg + 10, 2);            /* flags */
    memcpy(bootp + 16, local, 4);               /* yiaddr */
    memcpy(bootp + 20, gateway, 4);             /* siaddr */
    memcpy(bootp + 28, msg + 28, 16);           /* chaddr */
    bootp[236] = 99;                            /* the magic cookie */
    bootp[237] = 130;
    bootp[238] = 83;
    bootp[239] = 99;
    opt = bootp + BOOTP_OPTIONS;
    opt = dhcp_option(opt, DHCP_OPT_TYPE, &answer, 1);
    opt = dhcp_option(opt, DHCP_OPT_SERVER, gateway, 4);
    opt = dhcp_option(opt, DHCP_OPT_LEASE, lease, 4);
    opt = dhcp_option(opt, DHCP_OPT_NETMASK, netmask, 4);
    opt = dhcp_option(opt, DHCP_OPT_ROUTER, gateway, 4);
    opt = dhcp_option(opt, DHCP_OPT_DNS, dns, 4);
    *opt = DHCP_OPT_END;
    rx_put(sock_idx, since, reply, sizeof(reply));
}

/* ---------------- the commands ---------------- */

/* A UDP socket takes its port when it is given one, or at its first send. */
static void udp_bind(unsigned sock_idx)
{
    sock_t *sock = &socks[sock_idx];
    uint16_t port = get16(sock_reg(sock_idx, ZX_SN_PORT));
    uint8_t since = opens(sock_idx);
    char url[24];

    if (sock->bound || state(sock_idx) != ZX_SN_SR_UDP)
        return;
    sock->bound = true;
    sock->dhcp = port == DHCP_CLIENT;
    if (sock->dhcp)
        return;
    snprintf(url, sizeof(url), "N:UDP://:%u", port);
    if (!net_open(sock_idx, url) && opens(sock_idx) == since)
        move_state(sock_idx, ZX_SN_SR_UDP, ZX_SN_SR_CLOSED);
}

static void cmd_open(unsigned sock_idx)
{
    sock_t *sock = &socks[sock_idx];

    net_close(sock_idx);
    sock->tx_rd = sock->rx_wr = 0;
    sock->bound = sock->dhcp = false;           /* Sn_PORT may still be the last socket's */
    /* core1 cleared these at the OPEN, but a read that ended just after may have set them */
    put_rsr(sock_idx);
    put_fsr(sock_idx);
    __atomic_fetch_and(sock_reg(sock_idx, ZX_SN_IR), (uint8_t)~ZX_SN_IR_RECV,
                       __ATOMIC_SEQ_CST);
}

static void cmd_connect(unsigned sock_idx)
{
    uint8_t since = opens(sock_idx);
    char url[40];
    bool opened;

    if (state(sock_idx) != ZX_SN_SR_SYNSENT)
        return;
    address_text(sock_idx, "N:TCP://", url, sizeof(url));
    opened = net_open(sock_idx, url);
    if (opens(sock_idx) != since)
        return;                                 /* reopened: its CLOSE and OPEN follow */
    if (opened) {
        move_state(sock_idx, ZX_SN_SR_SYNSENT, ZX_SN_SR_ESTABLISHED);
        raise_irq(sock_idx, ZX_SN_IR_CON);
    } else {
        move_state(sock_idx, ZX_SN_SR_SYNSENT, ZX_SN_SR_CLOSED);
        raise_irq(sock_idx, ZX_SN_IR_TIMEOUT);
    }
}

/* SpectraNet's ACCEPT listens again at once on a new socket, on the port the accepted
 * connection's network device still holds: that listen opens once the connection closes. */
static void cmd_listen(unsigned sock_idx)
{
    char url[24];

    if (state(sock_idx) != ZX_SN_SR_LISTEN)
        return;
    snprintf(url, sizeof(url), "N:TCP://:%u", get16(sock_reg(sock_idx, ZX_SN_PORT)));
    if (!net_open(sock_idx, url))
        socks[sock_idx].next_listen = clock_ms() + LISTEN_MS;
}

static void command(unsigned sock_idx, uint8_t cmd)
{
    uint8_t since = opens(sock_idx);

    switch (cmd) {
    case ZX_SN_CMD_OPEN:
        cmd_open(sock_idx);
        break;
    case ZX_SN_CMD_LISTEN:
        cmd_listen(sock_idx);
        break;
    case ZX_SN_CMD_CONNECT:
        cmd_connect(sock_idx);
        break;
    case ZX_SN_CMD_DISCON:
        net_close(sock_idx);
        if (opens(sock_idx) == since)
            raise_irq(sock_idx, ZX_SN_IR_DISCON);
        break;
    case ZX_SN_CMD_CLOSE:
        net_close(sock_idx);
        break;
    default:
        break;                                  /* RECV is all core1's */
    }
}

/* SEND: the bytes from TX_RD to TX_WR as the Z80 left it, one datagram for UDP. What
 * fails to go raises TIMEOUT, as the chip's does, and a TCP socket closes. */
void zx_w5100_send(uint16_t note)
{
    unsigned sock_idx = ZX_SN_SEND_SOCK(note);
    sock_t *sock = &socks[sock_idx];
    const uint8_t *base = &zx_w5100[TX_BASE + sock_idx * ZX_W5100_BUF_SIZE];
    uint16_t length = least((unsigned)(note - sock->tx_rd) & ZX_SN_SEND_MASK,
                            ZX_W5100_BUF_SIZE);
    static uint8_t data[ZX_W5100_BUF_SIZE];      /* static: core0's stack is 2K */
    uint8_t status = state(sock_idx), since = opens(sock_idx);
    bool sent = true;
    char dest[32];

    for (uint16_t idx = 0; idx < length; idx++)
        data[idx] = base[(sock->tx_rd + idx) & BUF_MASK];
    sock->tx_rd = (uint16_t)(sock->tx_rd + length);
    switch (status) {
    case ZX_SN_SR_UDP:
        udp_bind(sock_idx);
        if (sock->dhcp) {
            dhcp_answer(sock_idx, since, data, length);
            break;
        }
        address_text(sock_idx, "N:", dest, sizeof(dest));
        sent = net_call(sock_idx, CMD_NET_SET_DESTINATION, NULL, 0, (const uint8_t *)dest,
                        (uint16_t)strlen(dest), NULL)
               && net_write(sock_idx, data, length, true);
        break;
    case ZX_SN_SR_ESTABLISHED:
    case ZX_SN_SR_CLOSE_WAIT:
        sent = net_write(sock_idx, data, length, false);
        if (!sent)
            move_state(sock_idx, status, ZX_SN_SR_CLOSED);
        break;
    default:
        break;
    }
    if (opens(sock_idx) != since)
        return;                                 /* cmd_open() sets the reopened one */
    put_fsr(sock_idx);
    raise_irq(sock_idx, sent ? ZX_SN_IR_SEND_OK : ZX_SN_IR_TIMEOUT);
}

/* ---------------- polling ---------------- */

static void poll_tcp(unsigned sock_idx)
{
    uint8_t since = opens(sock_idx);
    uint16_t waiting, room, got;
    bool connected;

    if (!net_status(sock_idx, &waiting, &connected))
        return;
    room = rx_room(sock_idx);
    if (waiting && room) {
        got = net_read(sock_idx, least(least(waiting, room), READ_MAX));
        if (got)
            rx_put(sock_idx, since, chunk + UDP_HEADER, got);
    } else if (!waiting && !connected && state(sock_idx) == ZX_SN_SR_ESTABLISHED) {
        move_state(sock_idx, ZX_SN_SR_ESTABLISHED, ZX_SN_SR_CLOSE_WAIT);
        raise_irq(sock_idx, ZX_SN_IR_DISCON);
    }
}

static void poll_listen(unsigned sock_idx)
{
    uint8_t since = opens(sock_idx);
    uint16_t waiting;
    bool connected;

    if (net_status(sock_idx, &waiting, &connected) && connected
        && net_call(sock_idx, CMD_NET_ACCEPT, NULL, 0, NULL, 0, NULL)
        && opens(sock_idx) == since) {
        move_state(sock_idx, ZX_SN_SR_LISTEN, ZX_SN_SR_ESTABLISHED);
        raise_irq(sock_idx, ZX_SN_IR_CON);
    }
}

/* One datagram, under its header: where it came from, then its length. */
static void poll_udp(unsigned sock_idx)
{
    uint8_t since = opens(sock_idx);
    uint16_t waiting, got;
    unsigned addr[4], port;
    bool connected;
    fb_reply_t reply;
    char remote[32];

    if (!socks[sock_idx].opened || !net_status(sock_idx, &waiting, &connected) || !waiting)
        return;
    if (waiting > READ_MAX || rx_room(sock_idx) < waiting + UDP_HEADER)
        return;
    got = net_read(sock_idx, waiting);
    if (!got || !net_call(sock_idx, CMD_NET_GET_REMOTE, NULL, 0, NULL, 0, &reply))
        return;
    memset(remote, 0, sizeof(remote));
    memcpy(remote, reply.data, least(reply.data_len, sizeof(remote) - 1));
    if (sscanf(remote, "%u.%u.%u.%u:%u", &addr[0], &addr[1], &addr[2], &addr[3], &port) != 5)
        return;
    for (unsigned idx = 0; idx < 4; idx++)
        chunk[idx] = (uint8_t)addr[idx];
    chunk[4] = (uint8_t)(port >> 8);
    chunk[5] = (uint8_t)port;
    chunk[6] = (uint8_t)(got >> 8);
    chunk[7] = (uint8_t)got;
    rx_put(sock_idx, since, chunk, (uint16_t)(got + UDP_HEADER));
}

void zx_w5100_service(void)
{
    uint32_t now = clock_ms();

    for (unsigned idx = 0; idx < ZX_W5100_SOCKETS; idx++) {
        if ((int32_t)(now - socks[idx].next_poll) < 0)
            continue;
        socks[idx].next_poll = now + POLL_MS;
        switch (state(idx)) {
        case ZX_SN_SR_ESTABLISHED:
        case ZX_SN_SR_CLOSE_WAIT:
            poll_tcp(idx);
            break;
        case ZX_SN_SR_LISTEN:
            if (socks[idx].opened)
                poll_listen(idx);
            else if ((int32_t)(now - socks[idx].next_listen) >= 0)
                cmd_listen(idx);
            break;
        case ZX_SN_SR_UDP:
            poll_udp(idx);
            break;
        default:
            break;
        }
    }
}

/* ---------------- writes and resets ---------------- */

void zx_w5100_reset(void)
{
    for (unsigned idx = 0; idx < ZX_W5100_SOCKETS; idx++)
        net_close(idx);
    memset(zx_w5100, 0, ZX_W5100_SOCK_END);
    memset(socks, 0, sizeof(socks));
    put16(&zx_w5100[ZX_W5100_RTR], RTR_DEFAULT);
    zx_w5100[ZX_W5100_RCR] = RCR_DEFAULT;
    zx_w5100[ZX_W5100_RMSR] = MSR_2K_EACH;
    zx_w5100[ZX_W5100_TMSR] = MSR_2K_EACH;
    for (unsigned idx = 0; idx < ZX_W5100_SOCKETS; idx++)
        put16(sock_reg(idx, ZX_SN_TX_FSR), ZX_W5100_BUF_SIZE);
}

void zx_w5100_init(zx_transact_fn transact_fn, uint32_t (*now_ms)(void))
{
    transact = transact_fn;
    clock_ms = now_ms;
    memset(socks, 0, sizeof(socks));
    zx_w5100_reset();
}

void zx_w5100_write(uint16_t addr, uint8_t data)
{
    unsigned sock_idx = (addr - ZX_W5100_SOCK_BASE) >> 8;

    if (addr == ZX_W5100_MR) {
        if (data & MR_RESET)
            zx_w5100_reset();
        return;
    }
    if (addr < ZX_W5100_SOCK_BASE || addr >= ZX_W5100_SOCK_END)
        return;
    switch (addr & 0xFFu) {
    case ZX_SN_CR:
        command(sock_idx, data);
        break;
    case ZX_SN_PORT + 1:
        udp_bind(sock_idx);
        break;
    default:
        break;
    }
}
