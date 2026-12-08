/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 joergr72idb - see LICENSE */
/* fujinet-network.h for the ZX Spectrum with the Spectranet (z88dk, sccz80).
 *
 * The same function names, constants and behaviour as the network part of FujiNet's
 * fujinet-lib (github.com/FujiNetWIFI/fujinet-lib), so that a program written for the
 * FujiNet on the Atari, C64 or Apple II builds for the Spectrum too. Underneath it uses the
 * Spectranet's socket library (libsocket of github.com/spectrumero/spectranet, built by
 * development-kit-zx-spectrum-and-spectranet). Own code, not taken from fujinet-lib; the sister
 * of fujinet-network-cpc (the CPC + M4).
 *
 * Supported so far: TCP client and server connections ("N:TCP://host:port/", "N:TCP://:port/"),
 * translation of line ends (OPEN_TRANS_CR, _LF, _CRLF; the Spectrum's end of line is CR) and
 * units N1:-N4: (N: = N1:; the Spectranet's W5100 has four sockets: a server with a client uses
 * two). Everything else (HTTP, HTTPS, UDP, TNFS, JSON, PETSCII translation, ...) returns
 * FN_ERR_BAD_CMD with fn_network_error = NETWORK_ERROR_NOT_IMPLEMENTED.
 */
#ifndef FUJINET_NETWORK_H
#define FUJINET_NETWORK_H

#include <stdint.h>

/* return values of the network_* functions */
enum {
    FN_ERR_OK        = 0x00,
    FN_ERR_IO_ERROR  = 0x01,
    FN_ERR_BAD_CMD   = 0x02,
    FN_ERR_OFFLINE   = 0x03,
    FN_ERR_WARNING   = 0x04,
    FN_ERR_NO_DEVICE = 0x05,
    FN_ERR_UNKNOWN   = 0xff
};
typedef uint8_t FN_ERR;

/* device error codes (fn_network_error, the err of network_status) */
enum {
    NETWORK_SUCCESS                             = 1,
    NETWORK_ERROR_WRITE_ONLY                    = 131,
    NETWORK_ERROR_INVALID_COMMAND               = 132,
    NETWORK_ERROR_READ_ONLY                     = 135,
    NETWORK_ERROR_END_OF_FILE                   = 136,
    NETWORK_ERROR_GENERAL_TIMEOUT               = 138,
    NETWORK_ERROR_GENERAL                       = 144,
    NETWORK_ERROR_NOT_IMPLEMENTED               = 146,
    NETWORK_ERROR_INVALID_DEVICESPEC            = 165,
    NETWORK_ERROR_ACCESS_DENIED                 = 167,
    NETWORK_ERROR_FILE_NOT_FOUND                = 170,
    NETWORK_ERROR_CONNECTION_REFUSED            = 200,
    NETWORK_ERROR_NETWORK_UNREACHABLE           = 201,
    NETWORK_ERROR_CONNECTION_RESET              = 204,
    NETWORK_ERROR_CONNECTION_ALREADY_IN_PROGRESS = 205,
    NETWORK_ERROR_NOT_CONNECTED                 = 207,
    NETWORK_ERROR_SERVER_NOT_RUNNING            = 208,
    NETWORK_ERROR_NO_CONNECTION_WAITING         = 209,
    NETWORK_ERROR_INVALID_USERNAME_OR_PASSWORD  = 212,
    NETWORK_ERROR_COULD_NOT_PARSE_JSON          = 213,
    NETWORK_ERROR_CLIENT_GENERAL                = 214,
    NETWORK_ERROR_SERVER_GENERAL                = 215,
    NETWORK_ERROR_NO_DEVICE_AVAILABLE           = 216,
    NETWORK_ERROR_COULD_NOT_ALLOCATE_BUFFERS    = 255
};

#define OPEN_MODE_READ          (0x04)
#define OPEN_MODE_WRITE         (0x08)
#define OPEN_MODE_RW            (0x0C)

/* HTTP (not implemented on the Spectranet yet: network_open returns FN_ERR_BAD_CMD with
   NETWORK_ERROR_NOT_IMPLEMENTED). The constants are here so that FujiNet programs compile. */
#define OPEN_MODE_HTTP_GET      (0x04)  /* GET */
#define OPEN_MODE_HTTP_PUT      (0x08)  /* PUT of everything written (up to FN_RXBUF bytes),
                                           sent with the first read or at close */
#define OPEN_MODE_HTTP_GET_H    (0x0C)  /* GET, request headers can be added */
#define OPEN_MODE_HTTP_POST     (0x0D)  /* POST */
#define OPEN_MODE_HTTP_PUT_H    (0x0E)  /* PUT, like POST */
#define OPEN_MODE_HTTP_DELETE   (0x05)  /* DELETE */
#define OPEN_MODE_HTTP_DELETE_H (0x09)  /* DELETE, request headers can be added */

/* HTTP channel modes (network_http_set_channel_mode) */
#define HTTP_CHAN_MODE_BODY             (0) /* reads give the response body */
#define HTTP_CHAN_MODE_COLLECT_HEADERS  (1) /* before the request: each write is a response
                                               header name to keep ("Content-Type") */
#define HTTP_CHAN_MODE_GET_HEADERS      (2) /* each read gives the next kept value + 0x9B */
#define HTTP_CHAN_MODE_SET_HEADERS      (3) /* writes add request headers ("Name: value") */
#define HTTP_CHAN_MODE_POST_SET_DATA    (4) /* writes add to the POST/PUT data */

#define OPEN_TRANS_NONE         (0x00)
#define OPEN_TRANS_CR           (0x01)
#define OPEN_TRANS_LF           (0x02)
#define OPEN_TRANS_CRLF         (0x03)
#define OPEN_TRANS_PET          (0x04)

/* the status of the most recent poll (network_status, network_read, network_read_nb) */
typedef struct {
    uint16_t avail;     /* bytes waiting */
    uint8_t status;     /* 1 = connected, 0 = closed */
    uint8_t errcode;    /* NETWORK_SUCCESS, NETWORK_ERROR_END_OF_FILE, ... */
} NetworkStatus;

extern NetworkStatus nw_status;

#define fn_network_bw    (nw_status.avail)
#define fn_network_conn  (nw_status.status)
#define fn_network_error (nw_status.errcode)

/* Looks for the Spectranet (its ROM signature). FN_ERR_NO_DEVICE without one. Call it first. */
FN_ERR network_init(void);

/* Opens "Nx:TCP://host:port/" (host = name or a.b.c.d; names through the Spectranet's DNS).
 * Waits until connected or failed. */
FN_ERR network_open(const char *devicespec, uint8_t mode, uint8_t trans);

FN_ERR network_close(const char *devicespec);

/* bw = bytes waiting, c = connected, err = device error code. Does not wait. */
FN_ERR network_status(const char *devicespec, uint16_t *bw, uint8_t *c, uint8_t *err);

/* Waits for at least one byte, then returns what is there (up to len).
 * 0 at the end of the connection, negative FN_ERR_* if the unit is not open. */
int16_t network_read_nb(const char *devicespec, void *buf, uint16_t len);

/* Waits for len bytes, or fewer at the end of the connection. */
int16_t network_read(const char *devicespec, void *buf, uint16_t len);

FN_ERR network_write(const char *devicespec, const void *buf, uint16_t len);

/* ---- TCP server ("Nx:TCP://:port/", no host) ----
 * network_open listens on the port. One client at a time per unit: network_status says
 * connected = 1 when one is waiting (err NETWORK_SUCCESS), network_accept takes it, then status,
 * read and write are that client's (at its end: NETWORK_ERROR_END_OF_FILE, and connected = 0, or 1
 * as soon as the next client is waiting - as on the FujiNet).
 * network_close_client ends it; network_accept takes the next one. On the Spectranet a client takes a
 * second socket of the four (accept() gives the connection its own socket; the listening one
 * stays). network_close stops listening. */

/* FN_ERR_IO_ERROR with NETWORK_ERROR_NO_CONNECTION_WAITING, _CONNECTION_ALREADY_IN_PROGRESS
 * (the client before is still connected) or _SERVER_NOT_RUNNING (not a server unit) */
FN_ERR network_accept(const char *devicespec);

/* Close an accepted TCP client connection, keeping the server listening */
FN_ERR network_close_client(const char *devicespec);

/* the unit of a devicespec: "N:" = 1, "N3:" = 3 */
uint8_t network_unit(const char *devicespec);

#endif
