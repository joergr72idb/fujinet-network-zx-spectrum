# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 joergr72idb - see LICENSE
# fujinet-network for the ZX Spectrum + Spectranet (z88dk): the network part of FujiNet's
# fujinet-lib on the Spectranet. Uses the ZX Spectrum kit
# (../development-kit-zx-spectrum-and-spectranet: z88dk, the Spectranet libraries, Fuse);
# `make DEV=/path/to/kit` for another place.
#
#   make                  build/fujinet-network.o (link it into your program, see below)
#   make test             builds build/fntest.tap and runs it in the kit's Fuse (no window) against
#                         test/testserver.py: PASS or FAIL
#   make fntest           only the tape (SERVER=, PORT= for a real Spectrum + Spectranet)
#
# Your program: zcc +zx -vn -Iinclude prog.c build/fujinet-network.o
#               -lndos -llibsocket -llibspectranet -create-app

DEV     ?= $(abspath ../development-kit-zx-spectrum-and-spectranet)
export PATH := $(DEV)/opt/z88dk/bin:$(PATH)
export ZCCCFG := $(DEV)/opt/z88dk/lib/config/

SERVER  ?= 127.0.0.1
PORT    ?= 6510
NAME    ?= localhost
FRAMES  ?= 6000

ZCC     := zcc +zx -vn -O2 -I$(CURDIR)/include
NETLIBS := -lndos -llibsocket -llibspectranet
OBJ     := build

.PHONY: all lib fntest test clean

all: lib
lib: $(OBJ)/fujinet-network.o

$(OBJ)/fujinet-network.o: src/fujinet-network.c include/fujinet-network.h | $(OBJ)
	$(ZCC) -c -o $@ src/fujinet-network.c

fntest: $(OBJ)/fntest.tap

# the server's address is compiled in: rebuild when it changes
$(OBJ)/fntest.tap: test/fntest.c $(OBJ)/fujinet-network.o $(OBJ)/fntest.id | $(OBJ)
	cd $(OBJ) && $(ZCC) -DSERVER_HOST='"$(SERVER)"' -DSERVER_PORT=$(PORT) -DTEST_NAME='"$(NAME)"' \
	    ../test/fntest.c fujinet-network.o $(NETLIBS) -create-app -o fntest

$(OBJ)/fntest.id: FORCE | $(OBJ)
	@echo "$(SERVER) $(PORT) $(NAME)" | cmp -s - $@ || echo "$(SERVER) $(PORT) $(NAME)" > $@

# the test server and the Spectrum (Fuse without a window) side by side; the server's verdict
# counts. When it has one, Fuse is stopped; without one (timeout) Fuse runs its FRAMES and leaves
# its last screen in build/shot.png.
test: $(OBJ)/fntest.tap
	@rm -f $(OBJ)/shot.png $(OBJ)/shot.txt; \
	python3 test/testserver.py $(PORT) $$(( $(FRAMES) / 50 + 30 )) > $(OBJ)/server.log 2>&1 & srv=$$!; \
	sleep 1; $(DEV)/tools/zx.sh shot $(CURDIR)/$(OBJ)/fntest.tap '' $(FRAMES) > $(OBJ)/emu.log 2>&1 & emu=$$!; \
	wait $$srv; rc=$$?; \
	pkill -P $$emu 2>/dev/null; kill $$emu 2>/dev/null; wait $$emu 2>/dev/null; \
	cp $(DEV)/build/shot.png $(DEV)/build/shot.txt $(OBJ)/ 2>/dev/null; cat $(OBJ)/server.log; \
	[ $$rc -eq 0 ] && echo "TEST PASS" || { echo "TEST FAIL (screen: $(OBJ)/shot.png)"; exit 1; }

$(OBJ):
	mkdir -p $@

.PHONY: FORCE
FORCE:

clean:
	rm -rf $(OBJ)
