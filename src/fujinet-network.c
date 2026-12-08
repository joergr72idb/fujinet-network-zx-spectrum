/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 joergr72idb - see LICENSE */
/* fujinet-network for the ZX Spectrum + Spectranet: see include/fujinet-network.h
 *
 * One Spectranet socket per unit (a TCP server with a client: two). The Spectranet's recv()
 * waits until data comes, and nothing says how many bytes are waiting - so network_status asks
 * poll_fd() first and, when data is there, takes it into the unit's buffer with one recv(). The
 * buffer's fill is the "bytes waiting" the program sees: exact, as the FujiNet's.
 *
 * Translation (OPEN_TRANS_LF, _CRLF): the line ends of received data become CR, the Spectrum's
 * ENTER (the FujiNet's default end of line outside the Atari); CRs sent become LF or CR LF. It is
 * done in the receive buffer as the data comes. OPEN_TRANS_CR changes nothing here;
 * OPEN_TRANS_PET is not supported.
 *
 * TCP server ("N1:TCP://:port/"): socket, bind, listen. poll_fd() reports POLLCON when a client
 * has connected; accept() gives it a socket of its own, and the listening socket stays.
 *
 * Same behaviour as fujinet-network-cpc (the CPC + M4), whose tests (test/fntest.c) run here too.
 */
#include <stdlib.h>              /* outp */
#include <string.h>
#include <sys/socket.h>
#include <netdb.h>
#include <sockpoll.h>
#include <spectranet.h>
#include "fujinet-network.h"

#ifndef FN_RXBUF
#define FN_RXBUF 256            /* receive buffer per unit */
#endif
#define UNITS    4
#define FN_HOST  64             /* longest host name + 1 */

#define S_LISTEN 1              /* a server unit without a client */
#define S_CLIENT 2              /* a server unit with an accepted client */

typedef struct {
    uint8_t open;               /* the unit is open */
    int fd;                     /* the connection (a server: the accepted client, or -1) */
    int lfd;                    /* a server: the listening socket, else -1 */
    uint8_t srv;                /* S_LISTEN or S_CLIENT, 0 = not a server */
    uint8_t closed;             /* the other side has closed (what it sent can still be read) */
    uint8_t trans;              /* OPEN_TRANS_*: line ends translated (CR is the Spectrum's) */
    uint8_t lastcr;             /* OPEN_TRANS_CRLF: the last byte received was a CR */
    uint16_t start, len;        /* buffered bytes: rx[start .. start+len) */
    uint8_t rx[FN_RXBUF];
} Unit;

NetworkStatus nw_status;

static Unit units[UNITS];
static uint8_t ready;           /* network_init found the Spectranet */

FN_ERR network_init(void)
{
    uint8_t border;

    if (!ready) {
        /* spectranet_detect() leaves the border cyan: put back the one BASIC set (BORDCR) */
        border = (*(uint8_t *)23624 >> 3) & 7;
        ready = spectranet_detect() == 0;
        outp(0xFE, border);
    }
    return ready ? FN_ERR_OK : FN_ERR_NO_DEVICE;
}

uint8_t network_unit(const char *devicespec)
{
    if (devicespec[0] != 'N' && devicespec[0] != 'n')
        return 0;
    if (devicespec[1] == ':')
        return 1;
    if (devicespec[1] >= '1' && devicespec[1] <= '9' && devicespec[2] == ':')
        return devicespec[1] - '0';
    return 0;
}

static FN_ERR fail(FN_ERR e, uint8_t code)
{
    nw_status.avail = 0;
    nw_status.status = 0;
    nw_status.errcode = code;
    return e;
}

/* the open unit of a devicespec, or 0 (nw_status says why) */
static Unit *open_unit(const char *devicespec)
{
    uint8_t n = network_unit(devicespec);

    if (n == 0 || n > UNITS || !units[n - 1].open) {
        fail(FN_ERR_IO_ERROR, NETWORK_ERROR_NOT_CONNECTED);
        return 0;
    }
    return &units[n - 1];
}

/* ---- receiving ------------------------------------------------------------------------ */

/* translates the line ends of the n bytes just added at the end of the buffer */
static void translate(Unit *u, uint16_t n)
{
    uint8_t *p, *q, *end, c, t, cr;

    t = u->trans;
    if (t != OPEN_TRANS_LF && t != OPEN_TRANS_CRLF)
        return;
    end = u->rx + u->start + u->len;
    p = q = end - n;
    cr = u->lastcr;
    while (p != end) {
        c = *p++;
        if (c == '\n') {
            if (t == OPEN_TRANS_LF)
                c = '\r';
            else if (cr) {              /* CR LF -> CR (also split over two reads) */
                cr = 0;
                continue;
            }
        }
        cr = c == '\r';
        *q++ = c;
    }
    u->lastcr = cr;
    u->len -= (uint16_t)(end - q);
}

/* takes what has arrived into the unit's buffer, without waiting */
static void fill(Unit *u)
{
    uint8_t ev;
    int r;

    if (u->closed || u->fd < 0 || u->len == FN_RXBUF)
        return;
    ev = poll_fd(u->fd);
    if (ev & POLLNVAL) {
        u->closed = 1;
        return;
    }
    if (ev & POLLIN) {
        if (u->start) {
            memmove(u->rx, u->rx + u->start, u->len);
            u->start = 0;
        }
        r = recv(u->fd, u->rx + u->len, FN_RXBUF - u->len, 0);
        if (r < 0) {
            u->closed = 1;
            return;
        }
        u->len += r;
        translate(u, r);
        if (r > 0)
            return;                     /* a hang-up behind the data shows at the next poll */
    }
    if (ev & POLLHUP)
        u->closed = 1;
}

static void set_status(const Unit *u)
{
    nw_status.avail = u->len;
    nw_status.status = !u->closed;
    nw_status.errcode = u->closed && !u->len ? NETWORK_ERROR_END_OF_FILE : NETWORK_SUCCESS;
}

/* ---- open/close ----------------------------------------------------------------------- */

static uint8_t lower(uint8_t c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* length of a case-insensitive prefix of s, or 0 */
static uint8_t prefix(const char *s, const char *pre)
{
    uint8_t i;

    for (i = 0; pre[i]; ++i)
        if (lower(s[i]) != pre[i])
            return 0;
    return i;
}

/* "host[:port][/path]": the host (FN_HOST bytes) and the port; 0 if it is not like that */
static const char *host_port(const char *p, char *host, uint16_t *port)
{
    uint8_t i;

    for (i = 0; *p && *p != ':' && *p != '/'; ++p) {
        if (i == FN_HOST - 1)
            return 0;
        host[i++] = *p;
    }
    host[i] = 0;                        /* "" = listening */
    if (*p == ':') {
        if (*++p < '0' || *p > '9')
            return 0;
        for (*port = 0; *p >= '0' && *p <= '9'; ++p)
            *port = *port * 10 + (*p - '0');
    }
    return *p && *p != '/' ? 0 : p;
}

/* a connected socket, or -1 (nw_status says why). The Spectranet's gethostbyname() takes
   "a.b.c.d" as well as a name. */
static int connect_to(char *host, uint16_t port)
{
    static struct sockaddr_in sa;
    struct hostent *he;
    int fd;
    uint8_t code;

    if ((he = gethostbyname(host)) == 0)
        code = NETWORK_ERROR_NETWORK_UNREACHABLE;
    else if ((fd = socket(AF_INET, SOCK_STREAM, 0)) < 0)
        code = NETWORK_ERROR_NO_DEVICE_AVAILABLE;
    else {
        memset(&sa, 0, sizeof sa);
        sa.sin_family = AF_INET;
        sa.sin_port = port;             /* the Spectranet takes the port in host order */
        sa.sin_addr.s_addr = he->h_addr;
        if (connect(fd, &sa, sizeof sa) >= 0)
            return fd;
        sockclose(fd);
        code = NETWORK_ERROR_CONNECTION_REFUSED;
    }
    fail(FN_ERR_IO_ERROR, code);
    return -1;
}

/* a listening socket on the port, or -1 */
static int listen_on(uint16_t port)
{
    static struct sockaddr_in sa;
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0)
        return -1;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = port;
    if (bind(fd, &sa, sizeof sa) < 0 || listen(fd, 1) < 0) {
        sockclose(fd);
        return -1;
    }
    return fd;
}

FN_ERR network_open(const char *devicespec, uint8_t mode, uint8_t trans)
{
    char host[FN_HOST];
    uint8_t n, i;
    uint16_t port;
    const char *p;
    Unit *u;

    n = network_unit(devicespec);
    if (n == 0 || n > UNITS)
        return fail(FN_ERR_BAD_CMD, NETWORK_ERROR_INVALID_DEVICESPEC);
    if (network_init() != FN_ERR_OK)
        return fail(FN_ERR_NO_DEVICE, NETWORK_ERROR_NO_DEVICE_AVAILABLE);
    if (trans > OPEN_TRANS_CRLF)        /* PETSCII: not on the Spectrum */
        return fail(FN_ERR_BAD_CMD, NETWORK_ERROR_NOT_IMPLEMENTED);

    p = strchr(devicespec, ':') + 1;
    if ((i = prefix(p, "tcp://")) == 0
        || (mode != OPEN_MODE_READ && mode != OPEN_MODE_WRITE && mode != OPEN_MODE_RW))
        return fail(FN_ERR_BAD_CMD, NETWORK_ERROR_NOT_IMPLEMENTED);
    port = 0;                           /* TCP needs a port */
    if ((p = host_port(p + i, host, &port)) == 0 || port == 0)
        return fail(FN_ERR_BAD_CMD, NETWORK_ERROR_INVALID_DEVICESPEC);

    network_close(devicespec);
    u = &units[n - 1];
    u->fd = u->lfd = -1;
    u->srv = 0;
    if (!host[0]) {                     /* "TCP://:port/": a server */
        if ((u->lfd = listen_on(port)) < 0)
            return fail(FN_ERR_IO_ERROR, NETWORK_ERROR_GENERAL);
        u->srv = S_LISTEN;
    } else if ((u->fd = connect_to(host, port)) < 0)
        return FN_ERR_IO_ERROR;
    u->open = 1;
    u->closed = 0;
    u->trans = trans;
    u->lastcr = 0;
    u->start = u->len = 0;
    set_status(u);
    return FN_ERR_OK;
}

FN_ERR network_close(const char *devicespec)
{
    uint8_t n = network_unit(devicespec);
    Unit *u;

    if (n == 0 || n > UNITS)
        return fail(FN_ERR_BAD_CMD, NETWORK_ERROR_INVALID_DEVICESPEC);
    u = &units[n - 1];
    if (u->open) {
        if (u->fd >= 0)
            sockclose(u->fd);
        if (u->lfd >= 0)
            sockclose(u->lfd);
        u->fd = u->lfd = -1;
        u->open = 0;
    }
    return FN_ERR_OK;
}

/* ---- TCP server ----------------------------------------------------------------------- */

/* the server unit of a devicespec, or 0 (nw_status: SERVER_NOT_RUNNING) */
static Unit *server_unit(const char *devicespec)
{
    Unit *u = open_unit(devicespec);

    if (u && !u->srv) {
        fail(FN_ERR_IO_ERROR, NETWORK_ERROR_SERVER_NOT_RUNNING);
        return 0;
    }
    return u;
}

/* 1 = a client has connected to the listening socket (not yet taken by network_accept) */
static uint8_t client_waiting(Unit *u)
{
    return u->lfd >= 0 && (poll_fd(u->lfd) & POLLCON) != 0;
}

/* drops the client of a server unit */
static void drop_client(Unit *u)
{
    if (u->fd >= 0)
        sockclose(u->fd);
    u->fd = -1;
    u->srv = S_LISTEN;
    u->closed = 0;
    u->lastcr = 0;
    u->start = u->len = 0;
}

FN_ERR network_accept(const char *devicespec)
{
    Unit *u = server_unit(devicespec);
    int fd;

    if (!u)
        return FN_ERR_IO_ERROR;
    if (u->srv == S_CLIENT) {
        if (!u->closed)
            return fail(FN_ERR_IO_ERROR, NETWORK_ERROR_CONNECTION_ALREADY_IN_PROGRESS);
        drop_client(u);                 /* the last one has gone (what it sent is dropped) */
    }
    if (!client_waiting(u))
        return fail(FN_ERR_IO_ERROR, NETWORK_ERROR_NO_CONNECTION_WAITING);
    if ((fd = accept(u->lfd, 0, 0)) < 0)
        return fail(FN_ERR_IO_ERROR, NETWORK_ERROR_GENERAL);
    u->fd = fd;
    u->srv = S_CLIENT;
    set_status(u);
    return FN_ERR_OK;
}

FN_ERR network_close_client(const char *devicespec)
{
    Unit *u = server_unit(devicespec);

    if (!u)
        return FN_ERR_IO_ERROR;
    if (u->srv == S_LISTEN) {           /* no client: as the FujiNet, ok with NOT_CONNECTED */
        fail(FN_ERR_OK, NETWORK_ERROR_NOT_CONNECTED);
        return FN_ERR_OK;
    }
    drop_client(u);
    return FN_ERR_OK;
}

/* ---- status, read, write -------------------------------------------------------------- */

FN_ERR network_status(const char *devicespec, uint16_t *bw, uint8_t *c, uint8_t *err)
{
    Unit *u = open_unit(devicespec);
    FN_ERR e = FN_ERR_IO_ERROR;

    if (u && u->srv == S_LISTEN) {      /* connected = a client is waiting for network_accept */
        nw_status.avail = 0;
        nw_status.status = client_waiting(u);
        nw_status.errcode = NETWORK_SUCCESS;
        e = FN_ERR_OK;
    } else if (u) {
        fill(u);
        set_status(u);
        if (u->srv && u->closed && !u->len)     /* the client has gone: as the FujiNet, */
            nw_status.status = client_waiting(u);   /* connected = the next one is there */
        e = FN_ERR_OK;
    }
    *bw = nw_status.avail;
    *c = nw_status.status;
    *err = nw_status.errcode;
    return e;
}

/* copies up to len buffered bytes */
static uint16_t take(Unit *u, uint8_t *buf, uint16_t len)
{
    if (len > u->len)
        len = u->len;
    memcpy(buf, u->rx + u->start, len);
    u->start += len;
    u->len -= len;
    if (!u->len)
        u->start = 0;
    return len;
}

static Unit *read_unit(const char *devicespec)
{
    Unit *u = open_unit(devicespec);

    if (u && u->srv == S_LISTEN) {      /* a server without a client */
        fail(FN_ERR_IO_ERROR, NETWORK_ERROR_NOT_CONNECTED);
        return 0;
    }
    return u;
}

int16_t network_read_nb(const char *devicespec, void *buf, uint16_t len)
{
    Unit *u = read_unit(devicespec);
    uint16_t n;

    if (!u)
        return -(int16_t)FN_ERR_IO_ERROR;
    do
        fill(u);
    while (!u->len && !u->closed);      /* at least one byte, or the end */
    n = take(u, buf, len);
    set_status(u);
    return (int16_t)n;
}

int16_t network_read(const char *devicespec, void *buf, uint16_t len)
{
    Unit *u = read_unit(devicespec);
    uint16_t n = 0;

    if (!u)
        return -(int16_t)FN_ERR_IO_ERROR;
    while (n < len) {
        fill(u);
        n += take(u, (uint8_t *)buf + n, len - n);
        if (u->closed && !u->len)
            break;
    }
    set_status(u);
    return (int16_t)n;
}

/* sends all of it (send() may take less) */
static FN_ERR send_all(int fd, const uint8_t *buf, uint16_t len)
{
    int r;

    while (len) {
        if ((r = send(fd, (void *)buf, len, 0)) <= 0)
            return fail(FN_ERR_IO_ERROR, NETWORK_ERROR_GENERAL);
        buf += r;
        len -= r;
    }
    return FN_ERR_OK;
}

/* sends with the CRs as LF or CR LF */
static FN_ERR send_translated(Unit *u, const uint8_t *buf, uint16_t len)
{
    static uint8_t out[64];
    uint8_t n = 0, c;

    while (len--) {
        c = *buf++;
        if (c == '\r') {
            if (u->trans == OPEN_TRANS_CRLF)
                out[n++] = '\r';
            c = '\n';
        }
        out[n++] = c;
        if ((n >= sizeof out - 1 || !len) && send_all(u->fd, out, n) != FN_ERR_OK)
            return FN_ERR_IO_ERROR;
        if (n >= sizeof out - 1)
            n = 0;
    }
    return FN_ERR_OK;
}

FN_ERR network_write(const char *devicespec, const void *buf, uint16_t len)
{
    Unit *u = open_unit(devicespec);

    if (!u)
        return FN_ERR_IO_ERROR;
    if (u->srv && (u->srv == S_LISTEN || u->closed))  /* no client */
        return fail(FN_ERR_IO_ERROR, NETWORK_ERROR_NOT_CONNECTED);
    if (u->trans == OPEN_TRANS_LF || u->trans == OPEN_TRANS_CRLF)
        return send_translated(u, buf, len);
    return send_all(u->fd, buf, len);
}
