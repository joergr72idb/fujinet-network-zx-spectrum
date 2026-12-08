/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 joergr72idb - see LICENSE */
/* fntest - tests the fujinet-network layer on the ZX Spectrum + Spectranet against
 * test/testserver.py: the TCP tests of fujinet-network-cpc (T1-T7 and the error cases), the same
 * code apart from the screen output. Each result goes to the screen and over a second connection
 * (N2:) to the test server, which prints a summary. Build: make test SERVER=... PORT=...
 */
#include <stdio.h>
#include <string.h>
#include "fujinet-network.h"

#ifndef SERVER_HOST
#define SERVER_HOST "127.0.0.1"
#endif
#ifndef SERVER_PORT
#define SERVER_PORT 6510
#endif
#ifndef TEST_NAME
#define TEST_NAME "localhost"           /* T4: a name the Spectranet's DNS server knows */
#endif

static char spec[64], rspec[64], line[80];
static uint8_t buf[1500];
static uint8_t failed;

/* the screen without the CRs (the Spectrum's ENTER: one would be an empty line) */
static void show(const char *s)
{
    for (; *s; ++s)
        if (*s != '\r')
            putchar(*s);
}

static void report(const char *name, uint8_t ok, const char *detail)
{
    sprintf(line, "%s %s %s\r\n", ok ? "PASS" : "FAIL", name, detail);
    show(line);
    network_write(rspec, line, strlen(line));
    if (!ok)
        failed = 1;
}

static uint8_t pattern(uint16_t i, uint8_t seed)
{
    return (uint8_t)(i * 7 + seed);
}

static FN_ERR open_test(const char *unit, const char *cmd)
{
    FN_ERR e;

    sprintf(spec, "%s:TCP://%s:%u/", unit, SERVER_HOST, SERVER_PORT);
    e = network_open(spec, OPEN_MODE_RW, OPEN_TRANS_NONE);
    if (e == FN_ERR_OK)
        network_write(spec, cmd, strlen(cmd));
    return e;
}

/* T1: 3000 bytes from the server, read the RGB way (status, then read_nb), then EOF */
static void t1(void)
{
    uint16_t bw, n = 0, maxbw = 0;
    uint8_t c, err, ok = 1;
    int16_t r, i;
    char d[40];

    if (open_test("N1", "T1\n") != FN_ERR_OK) {
        report("T1", 0, "open");
        return;
    }
    for (;;) {
        if (network_status(spec, &bw, &c, &err) != FN_ERR_OK) {
            ok = 0;
            break;
        }
        if (bw > maxbw)
            maxbw = bw;
        if (!bw) {
            if (!c)
                break;
            continue;
        }
        r = network_read_nb(spec, buf, bw > 100 ? 100 : bw);
        for (i = 0; i < r; ++i, ++n)
            if (buf[i] != pattern(n, 3))
                ok = 0;
    }
    sprintf(d, "bytes=%u maxbw=%u err=%u", n, maxbw, err);
    report("T1", ok && n == 3000 && err == NETWORK_ERROR_END_OF_FILE && maxbw <= 256, d);
    network_close(spec);
}

/* T2: 2000 bytes to the server in pieces of different sizes, it answers OK2 */
static void t2(void)
{
    static const uint16_t sizes[] = { 1, 99, 1400, 500 };
    uint16_t i, n = 0, k;
    int16_t r;
    char d[40];

    if (open_test("N1", "T2\n") != FN_ERR_OK) {
        report("T2", 0, "open");
        return;
    }
    for (k = 0; k < 4; ++k) {
        for (i = 0; i < sizes[k]; ++i)
            buf[i] = pattern(n + i, 5);
        if (network_write(spec, buf, sizes[k]) != FN_ERR_OK) {
            sprintf(d, "write %u bytes failed after %u", sizes[k], n);
            report("T2", 0, d);
            network_close(spec);
            return;
        }
        n += sizes[k];
    }
    r = network_read(spec, buf, 4);
    buf[r > 0 ? r : 0] = 0;
    sprintf(d, "sent=%u answer=%d", n, r);
    report("T2", n == 2000 && r == 4 && !memcmp(buf, "OK2\n", 4), d);
    network_close(spec);
}

/* T3: network_read waits for 500 bytes sent in slow pieces, then 0 at EOF */
static void t3(void)
{
    uint16_t i;
    int16_t r, r2;
    uint8_t ok = 1;
    char d[40];

    if (open_test("N1", "T3\n") != FN_ERR_OK) {
        report("T3", 0, "open");
        return;
    }
    r = network_read(spec, buf, 500);
    for (i = 0; i < 500; ++i)
        if (buf[i] != pattern(i, 9))
            ok = 0;
    r2 = network_read(spec, buf, 10);
    sprintf(d, "read=%d then=%d err=%u", r, r2, fn_network_error);
    report("T3", ok && r == 500 && r2 == 0 && fn_network_error == NETWORK_ERROR_END_OF_FILE, d);
    network_close(spec);
}

/* T4: a host name instead of an address (TEST_NAME, through the Spectranet's DNS), unit N3 */
static void t4(void)
{
    int16_t r = -1;
    char d[40];

    sprintf(spec, "N3:TCP://%s:%u/", TEST_NAME, SERVER_PORT);
    if (network_open(spec, OPEN_MODE_RW, OPEN_TRANS_NONE) == FN_ERR_OK) {
        network_write(spec, "T4\n", 3);
        r = network_read(spec, buf, 3);
    }
    sprintf(d, "read=%d", r);
    report("T4", r == 3 && !memcmp(buf, "HI\n", 3), d);
    network_close(spec);
}

/* T6/T7: translation of line ends - LF, and CR LF (one split over two sends) */
static void trans_test(const char *name, uint8_t trans, const char *cmd, const char *want,
                       const char *send)
{
    uint16_t bw;
    uint8_t c, err, ok;
    int16_t r, n = strlen(want);
    char d[60];

    sprintf(spec, "N1:TCP://%s:%u/", SERVER_HOST, SERVER_PORT);
    if (network_open(spec, OPEN_MODE_RW, trans) != FN_ERR_OK) {
        report(name, 0, "open");
        return;
    }
    network_write(spec, cmd, strlen(cmd));      /* "T6\r" goes as "T6\n" (T7: "T7\r\n") */
    r = network_read(spec, buf, n);
    buf[r > 0 ? r : 0] = 0;
    ok = r == n && !strcmp((char *)buf, want);
    network_status(spec, &bw, &c, &err);
    ok &= bw == 0;                      /* nothing more waiting: the count was exact */
    ok &= network_write(spec, send, strlen(send)) == FN_ERR_OK;
    r = network_read(spec, buf + 100, 3);
    ok &= r == 3 && !memcmp(buf + 100, "OK\r", 3);
    sprintf(d, "r=%d bw=%u", r, bw);
    report(name, ok, d);
    network_close(spec);
}

/* T5: the Spectrum as a TCP server on SERVER_PORT + 4 - the test server connects twice */
static uint8_t bad;

static void check(uint8_t cond, uint8_t step)
{
    if (!cond && !bad)
        bad = step;
}

/* waits until a client is there for network_accept; 1 = it came */
static uint8_t wait_client(const char *s)
{
    uint16_t bw, i;
    uint8_t c = 0, err;

    for (i = 0; i < 30000 && !c; ++i)
        network_status(s, &bw, &c, &err);
    return c && bw == 0;
}

static void t5(void)
{
    static char lspec[24], cmd[16];
    uint16_t bw;
    uint8_t c, err;
    int16_t r;
    char d[60];

    bad = 0;
    sprintf(lspec, "N4:TCP://:%u/", SERVER_PORT + 4);
    if (network_open(lspec, OPEN_MODE_RW, OPEN_TRANS_NONE) != FN_ERR_OK) {
        sprintf(d, "open err=%u", fn_network_error);
        report("T5-server", 0, d);
        return;
    }
    /* nobody there yet */
    network_status(lspec, &bw, &c, &err);
    check(!c && !bw && err == NETWORK_SUCCESS, 1);
    check(network_accept(lspec) == FN_ERR_IO_ERROR && fn_network_error == NETWORK_ERROR_NO_CONNECTION_WAITING, 2);
    check(network_write(lspec, "x", 1) == FN_ERR_IO_ERROR && fn_network_error == NETWORK_ERROR_NOT_CONNECTED, 3);
    check(network_read(lspec, buf, 1) < 0, 4);
    check(network_accept("N2:") == FN_ERR_IO_ERROR && fn_network_error == NETWORK_ERROR_SERVER_NOT_RUNNING, 5);

    sprintf(cmd, "T5 %u\n", SERVER_PORT + 4);
    if (open_test("N1", cmd) != FN_ERR_OK) {
        report("T5-server", 0, "open N1");
        network_close(lspec);
        return;
    }
    /* first client: PING -> PONG, it closes */
    check(wait_client(lspec), 6);
    check(network_accept(lspec) == FN_ERR_OK, 7);
    check(network_accept(lspec) == FN_ERR_IO_ERROR
          && fn_network_error == NETWORK_ERROR_CONNECTION_ALREADY_IN_PROGRESS, 8);
    r = network_read(lspec, buf, 5);
    check(r == 5 && !memcmp(buf, "PING\n", 5), 9);
    check(network_write(lspec, "PONG\n", 5) == FN_ERR_OK, 10);
    r = network_read(lspec, buf, 1);
    check(r == 0 && fn_network_error == NETWORK_ERROR_END_OF_FILE, 11);
    network_status(lspec, &bw, &c, &err);
    check(!c && !bw && err == NETWORK_ERROR_END_OF_FILE, 12);
    check(network_write(lspec, "x", 1) == FN_ERR_IO_ERROR && fn_network_error == NETWORK_ERROR_NOT_CONNECTED, 13);
    /* second client: AGAIN -> BYE, the Spectrum ends it */
    network_write(spec, "NEXT\n", 5);
    check(wait_client(lspec), 14);
    check(network_accept(lspec) == FN_ERR_OK, 15);
    r = network_read(lspec, buf, 6);
    check(r == 6 && !memcmp(buf, "AGAIN\n", 6), 16);
    check(network_write(lspec, "BYE\n", 4) == FN_ERR_OK, 17);
    check(network_close_client(lspec) == FN_ERR_OK, 18);
    network_status(lspec, &bw, &c, &err);
    check(!c && err == NETWORK_SUCCESS, 19);
    check(network_close_client(lspec) == FN_ERR_OK && fn_network_error == NETWORK_ERROR_NOT_CONNECTED, 20);
    /* the test server's verdict */
    r = network_read(spec, buf, 5);
    check(r == 5 && !memcmp(buf, "T5OK\n", 5), 21);
    network_close(spec);
    network_close(lspec);               /* stops listening */
    check(network_accept(lspec) == FN_ERR_IO_ERROR, 22);
    sprintf(d, "failed at step %u (err=%u)", bad, fn_network_error);
    report("T5-server", !bad, bad ? d : "two clients");
}

static void expect(const char *name, const char *s, uint8_t mode, uint8_t trans, FN_ERR want, uint8_t code)
{
    FN_ERR e = network_open(s, mode, trans);
    char d[40];

    sprintf(d, "e=%u err=%u", e, fn_network_error);
    report(name, e == want && (!code || fn_network_error == code), d);
    network_close(s);
}


int main(void)
{
    uint16_t bw;
    uint8_t c, err;
    char d[40];

    show("FNTEST - fujinet-network on the Spectranet\n");
    if (network_init() != FN_ERR_OK) {
        show("FAIL init: no Spectranet\n");
        return 0;
    }
    sprintf(rspec, "N2:TCP://%s:%u/", SERVER_HOST, SERVER_PORT);
    if (network_open(rspec, OPEN_MODE_RW, OPEN_TRANS_NONE) != FN_ERR_OK) {
        printf("FAIL no test server at %s:%u\n", SERVER_HOST, SERVER_PORT);
        return 0;
    }
    network_write(rspec, "REPORT\n", 7);

    t1();
    t2();
    t3();
    t4();
    t5();
    trans_test("T6-trans-lf", OPEN_TRANS_LF, "T6\r", "L1\rL2\r", "X\rY\r");
    trans_test("T7-trans-crlf", OPEN_TRANS_CRLF, "T7\r", "A\rB\rC\rD\n", "Q\r");
    sprintf(spec, "N1:TCP://127.0.0.1:%u/", SERVER_PORT + 1);   /* nobody listens there */
    expect("refused", spec, OPEN_MODE_RW, OPEN_TRANS_NONE, FN_ERR_IO_ERROR, NETWORK_ERROR_CONNECTION_REFUSED);
    expect("no-host", "N1:TCP://nosuch.invalid:80/", OPEN_MODE_RW, OPEN_TRANS_NONE,
           FN_ERR_IO_ERROR, NETWORK_ERROR_NETWORK_UNREACHABLE);
    expect("unit5", "N5:TCP://127.0.0.1:80/", OPEN_MODE_RW, OPEN_TRANS_NONE,
           FN_ERR_BAD_CMD, NETWORK_ERROR_INVALID_DEVICESPEC);
    expect("no-http", "N1:HTTP://127.0.0.1/", OPEN_MODE_HTTP_GET, OPEN_TRANS_NONE,
           FN_ERR_BAD_CMD, NETWORK_ERROR_NOT_IMPLEMENTED);
    expect("no-port", "N1:TCP://127.0.0.1/", OPEN_MODE_RW, OPEN_TRANS_NONE,
           FN_ERR_BAD_CMD, NETWORK_ERROR_INVALID_DEVICESPEC);
    expect("trans-pet", "N1:TCP://127.0.0.1:80/", OPEN_MODE_RW, OPEN_TRANS_PET,
           FN_ERR_BAD_CMD, NETWORK_ERROR_NOT_IMPLEMENTED);
    sprintf(d, "r=%d", network_read_nb("N4:", buf, 10));
    report("not-open", network_read_nb("N4:", buf, 10) < 0
           && network_status("N4:", &bw, &c, &err) != FN_ERR_OK, d);

    sprintf(line, "DONE %s\r\n", failed ? "FAIL" : "PASS");
    show(line);
    network_write(rspec, line, strlen(line));
    network_close(rspec);
    return 0;
}
