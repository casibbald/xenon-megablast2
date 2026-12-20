# DISK1/DISK2 point at your own disk images; PORT is the F256K's USB debug serial port.
DISK1   ?= disk1.zip
DISK2   ?= disk2.zip
LEVEL   ?= 1
PORT    ?= /dev/tty.usbserial
HOSTCC  ?= cc
OSCAR64 ?= third_party/oscar64/bin/oscar64
F256LIB ?= third_party/f256lib-oscar64/f256lib
PGZ     := build/xenon2.pgz

.PHONY: deps toolchain extract assets f256k upload check
deps:
	scripts/deps.sh

toolchain: deps
	$(MAKE) -C third_party/oscar64/make

extract:
	python3 tools/extract.py --disk1 "$(DISK1)" --disk2 "$(DISK2)"

assets:
	python3 tools/export_assets.py

f256k: $(PGZ)
$(PGZ): src/f256k_main.c src/main.c src/platform.h src/x2_formats.h src/gen_level$(LEVEL).h
	mkdir -p build
	$(OSCAR64) -tm=f256k -n -i=$(F256LIB) -o=$@ $<

upload: $(PGZ)
	python3 third_party/FoenixMgr/FoenixMgr/fnxmgr.py --port $(PORT) --run-pgz $(PGZ)

# Host-compiler syntax pass over the portable core (no F256K headers needed).
check:
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -fsyntax-only src/main.c
