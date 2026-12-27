# fujinet-network for the ZX Spectrum + Spectranet

> **Made with AI:** most of this project was built together with Claude, Anthropic's AI assistant:
> much of the code, the documentation and the texts. The idea, the testing and the decisions about
> what goes in are mine. If you'd rather not spend your time on AI-assisted work, that's completely
> fine - thanks for stopping by!

> **Not an official FujiNet project.** This is a private experiment, not made or endorsed by the FujiNet
> team: a try to use the same network code on the ZX Spectrum as on the machines that have a FujiNet, for
> example in [Quest of the Four](https://github.com/joergr72idb/quest-of-the-four), where all clients
> share one C core. The official project is [fujinet.online](https://fujinet.online/).

The network functions of FujiNet's [fujinet-lib](https://github.com/FujiNetWIFI/fujinet-lib)
for the **ZX Spectrum** with the **Spectranet** Ethernet interface, in C for z88dk. A program
written for the FujiNet on the Atari, C64 or Apple II uses the same calls on the Spectrum:

```c
#include "fujinet-network.h"

network_init();
network_open("N1:TCP://bbs.example.org:6502/", OPEN_MODE_RW, OPEN_TRANS_NONE);
network_write("N1:", "HELLO\r\n", 7);
network_status("N1:", &waiting, &connected, &err);
n = network_read_nb("N1:", buf, waiting);
network_close("N1:");
```

There is no FujiNet for the Spectrum. This library gives a Spectrum with a Spectranet the
same programming interface, as [fujinet-network-cpc](https://github.com/joergr72idb/fujinet-network-cpc)
does for the CPC with the M4 board. Underneath it uses the Spectranet's socket library
(`libsocket` from [spectrumero/spectranet](https://github.com/spectrumero/spectranet)). It is
own code with the same names, constants and behaviour, and contains no fujinet-lib code.

## What works

| | |
|---|---|
| `network_init` | finds the Spectranet (`FN_ERR_NO_DEVICE` without one) |
| `network_open` | `Nx:TCP://host:port/`, host name (the Spectranet's DNS) or a.b.c.d, waits for the connection |
| `network_status` | bytes waiting (up to 256 per unit), connected, error (136 = end of data) |
| `network_read_nb` | waits for at least one byte, returns what is there |
| `network_read` | waits for all requested bytes or the end of the connection |
| `network_write`, `network_close`, `network_unit`, `nw_status` / `fn_network_*` | |
| TCP server | `Nx:TCP://:port/` listens; `network_accept`, `network_close_client` |
| Translation | `OPEN_TRANS_CR`, `_LF`, `_CRLF`: line ends to and from the Spectrum's CR (not `_PET`) |

Units `N1:`-`N4:` (`N:` = `N1:`). The Spectranet's W5100 chip has four sockets: a server unit
with a client uses two, and a host name lookup needs one for a moment.

Not yet: HTTP, JSON, UDP. They return `FN_ERR_BAD_CMD` with `NETWORK_ERROR_NOT_IMPLEMENTED`,
as fujinet-network-cpc does for what it lacks. fujinet-network-cpc has an HTTP client and JSON
in the same style, and they could come here the same way.

## Building

It needs [development-kit-zx-spectrum-and-spectranet](https://github.com/joergr72idb/development-kit-zx-spectrum-and-spectranet)
next to this folder (z88dk, the Spectranet libraries, Fuse with the Spectranet emulated):

```sh
make            # build/fujinet-network.o
make test       # the tests in the kit's Fuse (no window) against test/testserver.py
```

Your program:

```sh
zcc +zx -vn -Iinclude prog.c build/fujinet-network.o \
    -lndos -llibsocket -llibspectranet -create-app -o prog
```

## Tests

`make test` builds `build/fntest.tap`: the TCP tests of fujinet-network-cpc (T1-T7: reading in
pieces, writing in pieces, waiting reads, host names, a TCP server with two clients one after
the other, line end translation; then the error cases). The program runs in Fuse, reports every
result over a second connection to `test/testserver.py`, and the server decides PASS or FAIL.

For a real Spectrum: `make fntest SERVER=<your computer's LAN address>`, start
`python3 test/testserver.py`, load `build/fntest.tap`.

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE).
