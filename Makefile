# DISK1/DISK2 point at your own disk images; PORT is the F256K's USB debug serial port.
DISK1   ?= disk1.zip
DISK2   ?= disk2.zip
PORT    ?= /dev/tty.usbserial
HOSTCC  ?= cc
# The tools' Python: the repo's own environment (make venv) when it runs here, else python3.
VENV    := .venv
PYTHON  ?= $(shell $(VENV)/bin/python -c "print('$(VENV)/bin/python')" 2>/dev/null || echo python3)
OSCAR64 ?= third_party/oscar64/bin/oscar64
F256LIB ?= third_party/f256lib-oscar64/f256lib
PGZ     := build/xenon2.pgz
LEVELS  := 1 2 3 4 5
TABLES  := $(foreach n,$(LEVELS),build/level$(n).raw.pgz)
SD      := build/sd

PKG     ?= build/package
X2_DEFS ?=

.PHONY: venv deps toolchain extract assets f256k probe package upload check test
deps:
	scripts/deps.sh

toolchain: deps
	$(MAKE) -C third_party/oscar64/make compiler

# A Python environment of the repo's own with what the tools need (requirements.txt).
venv:
	python3 -m venv $(VENV)
	$(VENV)/bin/python -m pip install --upgrade pip
	$(VENV)/bin/python -m pip install -r requirements.txt

extract:
	$(PYTHON) tools/extract.py --disk1 "$(DISK1)" --disk2 "$(DISK2)"

assets:
	$(PYTHON) tools/export_assets.py

# The program, each level's tables, and from them everything that goes on the SD card
# ($(SD)/: copy its contents to the card and start "/- xenon2.pgz").
f256k: $(SD)/xenon2.pgz
$(SD)/xenon2.pgz: $(PGZ) $(TABLES) tools/make_sd.py tools/x2/pack.py tools/x2/layout.py
	$(PYTHON) tools/make_sd.py --build build --out $(SD)

$(PGZ): src/f256k_main.c src/main.c src/game.c src/arms.c src/game.h src/front.c src/front_draw.c src/front.h src/intro.c src/intro.h \
        src/shop.c src/shop.h src/pic.c src/pic_draw.c src/pic.h src/sound.c src/sound.h src/platform.h src/x2_formats.h src/gen_layout.h \
        src/gen_common.h src/gen_title.h src/gen_intro.h src/gen_shop.h src/gen_sound.h
	mkdir -p build
	$(OSCAR64) -tm=f256k -n -i=$(F256LIB) -o=build/xenon2.raw.pgz $<
	$(PYTHON) tools/pgz_split.py build/xenon2.raw.pgz $@

build/level%.raw.pgz: src/f256k_level.c src/x2_formats.h src/gen_layout.h src/gen_common.h src/gen_data%.h
	mkdir -p build
	$(OSCAR64) -tm=f256k -n -i=$(F256LIB) -dX2_LEVEL=$* -o=$@ $<

# A small program that reports whether it can read the SD card and write to a RAM cartridge.
probe: build/probe.pgz
build/probe.pgz: tests/f256k_probe.c
	mkdir -p build
	$(OSCAR64) -tm=f256k -n -i=$(F256LIB) -o=build/probe.raw.pgz $<
	$(PYTHON) tools/pgz_split.py build/probe.raw.pgz $@

# The game from its start to the end of level 1 as a zip for someone who has the machine:
# the files for the SD card and a note on what to do and what to report.  The program in
# it is built to stop after level 1 (X2_LAST_LEVEL).
package: $(SD)/xenon2.pgz build/probe.pgz
	mkdir -p $(PKG)
	$(OSCAR64) -tm=f256k -n -i=$(F256LIB) -dX2_LAST_LEVEL=1 $(X2_DEFS) -o=$(PKG)/xenon2.raw.pgz src/f256k_main.c
	$(PYTHON) tools/pgz_split.py $(PKG)/xenon2.raw.pgz $(PKG)/xenon2.pgz
	$(PYTHON) tools/make_package.py --build build --package $(PKG)

# Over the USB debug port; the files it loads have to be on the SD card already.
upload: $(PGZ)
	$(PYTHON) third_party/FoenixMgr/FoenixMgr/fnxmgr.py --port $(PORT) --run-pgz $(PGZ)

# Host-compiler syntax pass over the portable core (no F256K headers needed).
check:
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -fsyntax-only -Isrc src/game.c src/main.c src/front.c src/front_draw.c src/pic.c src/pic_draw.c src/intro.c src/shop.c src/sound.c

# Run the portable core on the host against every level's map and check the collision rule;
# then the front end and the intro, every frame of them against the original's way of drawing.
test:
	mkdir -p build
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -O2 -D_DEFAULT_SOURCE -DX2_TEST_TABLES -o build/host_test tests/host_test.c src/game.c
	for n in 1 2 3 4 5; do echo "level $$n"; build/host_test extracted/assets/level$$n extracted/assets/common $$n || exit 1; done
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -O2 -DX2_TEST_FRONT -o build/front_test tests/front_test.c src/front.c src/front_draw.c src/pic.c src/pic_draw.c
	build/front_test extracted/assets/title
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -O2 -DX2_TEST_INTRO -o build/intro_test tests/intro_test.c src/intro.c src/pic.c src/pic_draw.c
	build/intro_test extracted/assets/intro
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -O2 -Isrc -o build/shop_test tests/shop_test.c src/game.c src/pic.c
	build/shop_test extracted/assets/shop extracted/bin
	$(HOSTCC) -std=c99 -Wall -Wextra -pedantic -O2 -o build/sound_test tests/sound_test.c src/sound.c
	build/sound_test extracted/assets/common
