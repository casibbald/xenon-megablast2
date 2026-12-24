# Port plan: Foenix F256K (C) and Bevy (Rust)

## Targets

1. **Foenix F256K** - C, 65C02, Vicky tile maps and hardware sprites.
2. **Bevy** - Rust, driven by the same extracted assets and the same decoded game data.

Both are fed by `tools/export_assets.py` (after `tools/extract.py`):

| File (per level, in `extracted/assets/levelN/`) | For | Content |
| --- | --- | --- |
| `tiles.bin` | F256K | 256 bytes per 16x16 tile, 8 bpp, pixel 0 transparent; tile 0 is empty; 256 tiles per tile set |
| `map_f256.bin` | F256K | 300 x 20 little-endian tile-map entries, row 0 first (play starts at row 299) |
| `palette.clut` | F256K | 17 entries B,G,R,A: entry 0 transparent, 1-16 the ST palette |
| `level_sprites.bin` + `.json` | F256K | sprite frames padded to 8/16/24/32-pixel cells, with hotspots and sizes |
| `tiles.png`, `level_sprites.png` | Bevy | RGBA atlases (16 tiles per row; sprite cells on a 34-pixel pitch) |
| `level.json`, `level_sprites.json` | Bevy | map as tile ids, masked-tile list, palette, frame rectangles, hotspots and collision boxes |
| `waves.json` | Bevy | wave triggers, wave definitions, animation tables, flight paths, fixed creatures and restart points as plain lists |
| `solid.bin`, `solid_masks.bin` + `solid_index.bin` | both | which pixels of each tile stop the ship: 32 bytes per tile, or each different mask once plus one byte per tile |

`assets/common/` holds the main program's sprites (player, shots, power-ups, HUD).
The F256K tile data has been checked by rebuilding the level 1 and level 4 maps from
`tiles.bin` + `map_f256.bin` + `palette.clut` and comparing them with the reference render.

## Toolchain

* **Compiler**: oscar64, `f256k-support` branch of `sdwfrost/oscar64` (`-tm=f256k`, PGZ output).
  The mainline manual does not list this target; it only exists on that branch.
  Its makefile is in `make/` and the binary lands in `bin/oscar64`.
* **Hardware library**: `sdwfrost/f256lib-oscar64` (tile maps, sprites, CLUTs, kernel
  events, far memory, PSG/SID/OPL3/MIDI helpers).
* **Assets**: `tools/export_assets.py` writes the pictures as plain files under
  `extracted/assets/` and the tables as C: `src/gen_common.h` (main program: sprite
  frames, sine table), `src/gen_dataN.h` (level: sprite frames, waves, definitions,
  animations, paths), `src/gen_title.h` (front end) and `src/gen_layout.h` (where
  everything is kept on the F256, from `tools/x2/layout.py`). `tools/make_sd.py` packs
  the pictures and each level's compiled tables into the files the program loads.
* **Upload**: `FoenixRetro/FoenixMgr` over the USB debug port (`make upload PORT=...`,
  command line not tried yet). **Emulator**: `FoenixRetro/junior-emulator` (Windows, Mac,
  Linux; needs SDL2).
* **Fallback compiler**: Calypsi. `X65/K816` is a high-level assembler for the 65816
  that emits ca65 source - not needed for the C port.

`make deps` fetches these as git submodules under `third_party/`, pinned to the commits
in use (`scripts/deps.sh all` for the reference ones too); `make toolchain`
builds oscar64; `make f256k` builds everything that goes on the SD card into `build/sd/`.

Current state: `src/f256k_main.c` + `src/main.c` + `src/game.c` + the front end compile
to a 34 KB PGZ that is the program alone; the pictures, sprites and tables are in files
beside it on the card ("Loading from the SD card" below). In the Foenijs web emulator
(https://www.white-flame.com/foenijs/, F256K model) it shows the level 1 map with the
right colours, scrolls it at one pixel per tick (15 ticks a second), draws the player
ship with its tilt frames, moves it with the original's speeds, rewinds it out of the
walls and fires the standard shot (keyboard: the cursor keys or W A S D, and space,
tried with key events in the emulator). The attack waves fly their paths, can be shot
(explosion, score) and hurt the ship when they touch it; the growths on the walls
animate, shoot and can be destroyed; a status panel under the play area shows energy,
score, cash and lives; a destroyed ship explodes and play resumes at the last restart
point; capsules release things to collect and a wave shot down to the last enemy leaves
a credit bubble.
Sprite slots: ship 0, shots 1-16, enemies 17-40, enemy bullets 41-56, explosions 57-63
(the most seen at once in `make test`: 23 enemies, 16 bullets, 6 explosions; in level 2
one bullet in the whole level finds no free sprite and is not fired).
The joystick is untested, and it has not run on real hardware.

Memory: the F256K gives a program $0000-$BFFF as six 8 KB MMU slots; $C000-$DFFF is
I/O and $E000-$FFFF the kernel. The port uses them like this:

| Slot | Addresses | Holds |
| --- | --- | --- |
| 0-4 | $0280-$9FFF | The program: code, the small tables, variables, a 512-byte stack (40 KB; about 3.9 KB free with the whole of level 1, the calls into the front end, the weapons, the stars and the player of the tune and the effects in - see "Room left") |
| 5 | $A000-$BFFF | A window on the big read-only tables, one 8 KB block at a time - or on the front end, which is code and tables in RAM block 5 (7.0 KB of 8.2) |
| 7 | $E000-$FFFF | The kernel; f256lib maps other memory here, with interrupts off, for its far pokes |

The tables come in sets (`src/platform.h`), each an 8 KB block, one at a time in the
window:

* the *main* set: the sprite frames of the main program and everything the level's
  struct points to but its waves and paths - the level's own frames, definitions,
  animations, fixed creatures, worms, end creature (7.0 KB of 8.2 for level 1);
* the *paths* set: attack waves, flight paths and where each path starts (8.0 KB for
  level 1);
* the *solid* set: the ship's mask, the level's palette, a byte per tile naming its
  solidity mask, and the masks (5.6 KB for level 1).

The main set is in the window unless the core has asked for another: the paths set
while it scans the waves or steps an object along its path, the solid set while it
tests the ship against the scenery (`plat_tables()`; on the F256 that is one store to
the MMU). The core takes what it needs of a wave by value before it switches back, and
the level's struct itself is copied into the program when a level is loaded, so it never
holds a pointer into a set that is out of reach. `make test` checks exactly that: it
keeps each set in memory of its own and makes the ones not asked for unreadable, so a
wrong read stops the test with a memory fault (and all are read-only, so a write would
too). Moving the level's tables out of the program this way found one such read, in the
routine that starts a wave.

None of the tables is in the program any more (level 1's were 4.5 KB of it; 9 KB of the
40 are free now). Each level's tables are compiled on their own (`src/f256k_level.c`, once per
level) for the address they are read at: the main set for $A000, with the level's
struct and the main program's frames at fixed places so that the program can find them,
and the paths set for $1A000, an address of its own that reads the same through the
window because oscar64 keeps the low 16 bits of an address for pointers.
`tools/make_sd.py` takes these pieces out of the PGZ the compiler makes and gives them
the addresses of the blocks they are kept in. The solid set is plain bytes at fixed
places and needs no compiler. The generated headers carry the section pragmas
(`#ifdef X2_BANKED_TABLES`), so the host build and a later Bevy build see plain arrays.

The F256's program loader loses the part of a segment that starts below $8000 and runs
past it (the machine resets instead of starting). The program no longer reaches $8000;
`tools/pgz_split.py` still cuts such a segment in two if it ever does, and `make f256k`
runs it.

### A copy for someone with the machine

`make package` writes `build/xenon2-level1-test-<version>.zip`: the files for the SD card
(the program, intro, front end, common sprites, level 1, the shop, and the probe) and a
`README.txt` for the tester - how to copy and start it, the keys, what should happen
step by step, the known gaps, and what to report. The program in it is built with
`X2_LAST_LEVEL=1`: after the shop that follows the end creature it shows "END OF LEVEL
1" (not the original's) and goes back to the title, so the other levels' files are not
needed. The zip holds the original's pictures and texts; it is for the tester, not for
publishing, and like everything under `build/` it stays out of git.

### Loading from the SD card

The card holds the program and nine files beside it (`make f256k` puts them all in
`build/sd/`; copy its contents to the card and start `/- xenon2.pgz`):

| File | Size | Holds | Read |
| --- | --- | --- | --- |
| `xenon2.pgz` | 34 KB | the program and the front end's code | by the machine's loader |
| `x2intro.bin` | 102 KB | the intro's code, font, four logos (each twice) and title picture | when the program starts |
| `x2front.bin` | 35 KB | big font, small font, logo | after the intro |
| `x2game.bin` | 55 KB | the sprites every level uses | with the first level of the first game |
| `x2lev1.bin` ... `x2lev5.bin` | 88-153 KB | a level's tiles, map, sprites and its three blocks of tables | when a level is entered that is not the one in memory; the tiles alone again after a shop half-way |
| `x2shop.bin` | 146 KB | the shop: its screen, what moves on it, its texts and its code | every time the shop opens |

A file is a list of pieces of memory (`tools/x2/pack.py`): four bytes `X2P1`, then for
each piece its address and length (three bytes each) and its bytes, then six zero bytes.
The program reads it through the kernel 255 bytes at a time and copies each lot to its
place through the window of slot 5 (`load_pack()` in `src/f256k_main.c`). A file that
cannot be read stops the game with its name on the screen. Only the sprite cells of
frames the tables name are in the files: 55 KB of the main program's 134, and for
levels 2-5, whose own creatures are not ported yet, 12-29 KB each of 42-120.

One memory map serves every level (`tools/x2/layout.py`; the tools refuse data that does
not fit its place). Everything is below 512 KB, so the Jr and the K need nothing more:

| Address | Holds | Room | Most used |
| --- | --- | --- | --- |
| `$0A000` | the front end's code, its copy of the picture routines and its own variables (RAM block 5) | 8 KB | 7.5 KB |
| `$10000` | tiles: two Vicky tile sets; before the first level, the intro (font `$10000`, logos `$11C00` and `$1C000`, code `$1A000`, picture `$24000`); while the shop is open, the shop (code `$1A000`, pieces either side) | 90 KB | 90 KB (level 4) |
| `$26000` | the map on show; at `$29000` the end creature's small map | 14.5 KB | all |
| `$2A000` | the level's sprites | 64 KB | 39 KB now; all of level 4's would be 117 KB, so that level must leave some out or share frames |
| `$3A000` | the weapons' code (`src/arms.c`), loaded with the common sprites; `$3C000` is a block to spare | 8 KB | 3.7 KB |
| `$3E000` | sound: the tune's three tracks for the PSG, then the effects' (three blocks taken from the level's sprites; loaded with the front end and kept) | 24 KB | 23.7 KB |
| `$44000` | the sprites every level uses (two blocks taken from the level's sprites for the weapons' pictures) | 72 KB | 64 KB |
| `$56000` | tables: main, paths, solid | 3 x 8 KB | 7.0, 8.0, 5.6 KB |
| `$5C000` | the map as it was loaded | 16 KB | 12 KB |
| `$60000` | the front end's picture | 77 KB | all |
| `$72C00` | big font, small font, logo | 36 KB | all |
| `$7B700` | the front end's work space | 18 KB | all |

Play changes the map (growths are shot away, holes open), so the map on show is a copy:
entering a level always starts from the map as loaded, as the original starts from a
clean copy of its level module. A new game on a level that is still in memory therefore
loads nothing and shows no "LOADING" line, as in the original.

What is in memory at each stage:

* **Intro**: `x2intro.bin`, in the room the first level's tiles will take. Its code is
  a block of its own at `$1A000` (3.6 KB), mapped in at `$A000` while it runs; it draws
  into the front end's picture and uses the front end's work space.
* **Title, select, credits**: `x2front.bin`, read when the intro is over. It stays for good - "GET READY", the high
  scores and "GAME OVER" need it in the middle of a level.
* **A level**: `x2game.bin` (once) and that level's file, which replaces the level
  before it. Loading shows "LOADING LEVEL n" and then "GET READY PLAYER 1", as the
  original does (`$7E58`).
* **The shop**: `x2shop.bin`. Its screen goes into the front end's picture, its
  pieces and its code (7.5 KB, a block at `$1A000` like the intro's) over the level's
  tiles, and the shopkeeper's window is kept in the front end's work space. The rest
  of the level stays, so after the shop half-way only the tiles are read again - the
  first piece of the level's file. Nothing is on show while files are read: about 3
  seconds going in and 2 coming out in the emulator.

After a finished level the next one is entered with score, lives, cash and weapons
kept; after level 5 the player gets a credit and level 1 comes again (the original's
second, harder round is not ported). Levels 2-5 have no end creature in the port yet:
they are finished when the scroll reaches the top of the map.

Checked in Foenijs with the files saved to its SD card image. On the K2 model: the
program starts, reads `x2front.bin` and shows the title; a game reads `x2game.bin` and
`x2lev1.bin`; forcing each level to be finished in turn loaded levels 2, 3, 4, 5 and 1
again, and after the loads of levels 3, 4, 5 and 1 every piece of the files in memory
matched its file byte for byte (a checksum of each piece against the emulator's RAM).
On the Jr model: the same start, level 1 loaded with every piece matching, and play. Reading takes 2 to
3.3 seconds a level there (about 46 KB a second; the real card's speed is not known).
After a game over a new game on level 1 loaded nothing and its map was the clean copy
again. Asking for a level that has no file gave the message. Not played through: the
levels were entered by setting the game's "level finished" state, not by flying them.

### The front end on the F256

Title, select menu, "LOADING LEVEL 1", "GET READY PLAYER 1", high scores with name
entry, continue and "GAME OVER" are in (`src/front.c`; what the original does is in
REVERSE_ENGINEERING.md). The title's credits end with two pairs of the port's own:
"PORTED BY / CHARLES SIBBALD" and "ALL RIGHTS REMAIN / WITH BITMAP BROTHERS".

* **Where the code is.** The front end is never needed at the same time as the game's
  big tables, so it shares their slot: `front.c`, `front_draw.c` and the F256 routines
  they call are compiled into a region at $A000 (`#pragma code(x2front)`), which the
  PGZ loads into RAM block 5 - the memory that is behind slot 5 when nothing else is
  mapped there. `main.c` wraps every call into it in `FRONT()`, which asks for that
  block with `plat_tables(X2_TABLES_FRONT)` and for the main tables again afterwards.
  It costs the 40 KB program area 1.3 KB (the calls and the front end's variables); the
  rest of the 7.0 KB is in the block. Anything initialised in `front.c` lives there too,
  so it must only be read inside `FRONT()`.
* **The picture.** A 320 x 240 bitmap (Vicky bitmap 0 on the third layer, colour table
  2) at `$60000`, shown instead of the tile maps, sprites and text by switching the
  master control register; the original's 200 lines sit in the middle of it. Fonts and
  logo are read from `x2front.bin`, one byte a pixel, to `$72C00` (35 KB together); work
  space is at `$7B700` (a line of text at full size) and `$7D300` (the rows of a picture
  on their way to the screen).
* **Drawing** is all rectangle copies and fills (`plat_pic_copy`, `plat_pic_fill`), done by
  the CPU a line at a time, through MMU slots 5 (read) and 7 (write). Vicky's DMA did it
  until 24 December 2026: on a real F256K2 it stopped the machine for good, see below. The original
  clears the screen and draws everything again each frame; here nothing is cleared, and
  when a line or the logo changes size the strips it no longer covers are emptied, so
  nothing flickers; what already stands at full size is not drawn again. Scaling uses the
  original's masks: `plat_pic_pick()` takes the kept columns of the kept rows straight to
  the picture. (The host build still goes by the work space.) Stars are single bytes peeked and poked
  through f256lib.
* **Checked on the host** (`tests/front_test.c`, part of `make test`): the test is told
  of every drawing call, draws each frame the original's way - clear, then pixel by
  pixel through the masks - and compares the two pictures after every frame (3,600
  frames: two rounds of the title, the menu, every message, name entry, continue). It
  also checks the frame counts against the original's tables. Taking out one of the
  strip fills, moving a line by a pixel or reversing the mask each fail it.
* **One deliberate difference**: in the first frame in which a credit heading zooms
  out, the original draws it twice (full size and at 15 sixteenths on top); the port
  draws it once.
* **Not there yet**: two-player play (the menu line can be chosen; the game is for
  one) and music (the choice is kept).
* **Vicky's DMA is not used, and should not be.** Skipping the intro on a real F256K2 (kernel
  of 19/02/25) stopped it with a black screen: the CPU stood still in the menu's first frame,
  just after a run of small copies. `tests/f256k_dma.c` does it within seconds (rounds are 24
  rectangles): DMA as the game had it stopped at round 537, DMA with interrupts held off and
  six NOPs after the start, as f256lib has it, at round 1; the CPU's copying went on without a
  mistake. The chip copies only in the display's vertical blank, and is meant for one large
  transfer a frame (github.com/jfed6000/f256_porting, section 6a). Emulators copy at once.

Frame pacing changed with this: `plat_wait_frames()` now counts its frames from the end
of the previous wait, as `$28D4` does, instead of from the moment it is called. The
front end holds 15 frames a second in the emulator on the Jr and the K2 alike, and the
game no longer runs slower by however long a tick takes to work out. A key tapped and
let go inside one tick now counts for that tick.

The F256's program loader loses the part of a segment that starts below $8000 and runs
past it (the machine resets instead of starting). The program no longer reaches $8000;
`tools/pgz_split.py` still cuts such a segment in two if it ever does, and `make f256k`
runs it.

### One build for the F256 Jr, K, Jr2 and K2

The four machines differ in memory and processor, but they share the part this port
uses (Foenix wiki "Memory Management" and "Hardware" pages; Foenijs models all four):

| | F256 Jr | F256K | Jr2 | K2 (the machine here) |
| --- | --- | --- | --- | --- |
| Processor | 65C02 (65816 optional) | 65C02 (65816 optional) | 65816 | 65816 |
| RAM | 512 KB | 512 KB | 2 MB SRAM | 2 MB SRAM, 128 MB DDR3 |
| Flash | 512 KB | 512 KB | 512 KB | 512 KB per core |
| Expansion slot | 256 KB RAM or flash | 256 KB RAM or flash | 256 KB RAM or flash | 256 KB RAM or flash |
| SD card slots | 1 | 1 | 2 | 2 |
| Machine id at `$D6A7` | `$02` | `$12` | `$22` | `$11` |

* Common to all, with the "classic MMU" core: eight 8 KB slots, RAM at blocks `$00`-`$3F`,
  flash at `$40`-`$7F`, the expansion slot at `$80`-`$9F`. The port's memory map (program
  in slots 0-4, tables through slot 5 from blocks `$25` and `$3D`, video data below
  512 KB) stays inside that, so it needs no change from one machine to another.
* The program is plain 6502 code: the build contains no 65C02-only instruction, so it
  runs the same on the 65C02 and on the 65816 (which starts in 6502 emulation mode).
* Tried: the same `build/xenon2.pgz` starts and plays in Foenijs set to each of the four
  models. On the real machines only the K2 is to hand.
* What the bigger machines add is not needed and is not used: the K2's RAM above 512 KB
  is beyond what an 8-bit block number can name (Foenijs puts it at `$20:0000`,
  `$40:0000` and `$60:0000`, reachable only by a 65816 addressing 24 bits; whether the
  video chip can show data kept there has not been found in the documentation), and the
  wiki lists DDR3 support as planned. Using either would mean a K2-only build.
* So the rule for staying on every machine: nothing outside blocks `$00`-`$3F` unless it
  is optional, and the one optional extra worth having is the 256 KB RAM cartridge,
  which every model takes.
* The K2 wants 12 V, 2 A on a 2.5 mm barrel plug (wiki "Hardware" page).

### SD card and the RAM cartridge

What the documentation says (FoenixRetro `Documentation/f256`, `F256_MicroKernel/docs`,
the F256 reference manual) and what was tried:

* **Programs come from the SD card by being loaded into RAM.** The kernel only starts a
  program that is in memory; `pexec` (`/- xenon2.pgz`) is the firmware program that reads
  a PGZ from the card into RAM and starts it. That is how the game already runs in the
  emulator.
* **A running program can read files from the card** through the kernel (`File.Open`,
  `File.Read`, ...; the SD card is drive 0, FAT32; reads block and may return fewer
  bytes than asked for). f256lib wraps these (`fileOpen` needs a heap - the game has
  none - so the game will call the kernel itself or be given a small heap). Tried:
  `make probe` builds `tests/f256k_probe.c`, which read all 313,264 bytes of
  `xenon2.pgz` from the card in Foenijs.
* **The cartridge is 256 KB of RAM at MMU blocks `$80`-`$9F`.** The program reaches it by
  mapping blocks into its slots; the video chip cannot ("TinyVicky cannot access the
  data in the flash or in any expansion RAM", reference manual ch. 1), so tiles, maps
  and sprites have to stay in the 512 KB of system RAM.
* When it starts or is reset, the kernel looks through the expansion blocks for one that
  begins `$F2 $56` and runs it as a program. Nothing the game keeps there may start with
  those two bytes.

What that gave the port ("Loading from the SD card" above is what was built):

* The program plus one file per level on the card, read into place when a level starts.
* The table blocks are read-only and are reached through an MMU slot, and their
  contents do not depend on which block they are in. With a cartridge they could live in
  `$80`-`$9F`; only the block numbers given to `plat_tables()` would change. Nothing
  needs that now: every level fits the 512 KB.

Emulators:

| | SD card | RAM cartridge |
| --- | --- | --- |
| Foenijs | Yes: card images, `pexec` and file reads by the program work | No: blocks `$80`-`$9F` can be read but writes are refused (`js/memory.js`; the probe finds 0 of 32 blocks writable) |
| junior-emulator | None found in its source | No: it has 1 MB, RAM and flash only |

So anything that uses the cartridge can only be tried on the real machine; the probe is
the first thing to run there.

Things in the toolchain that did not work and are avoided:

* f256lib `platformSetGraphicMode()`: its bit layout is shifted by one, so GRAPH stays
  off and the screen is black - the port writes `VKY_MSTR_CTRL_0` itself.
* f256lib `graphicsWaitVerticalBlank()`: waits for raster row 482 and never returned -
  the port paces frames with a MicroKernel frame timer.
* f256lib `textFillBox()` over more than one row: it works out the offset of each later
  row with the text page mapped over the multiplier it uses - the port fills one row
  per call.
* oscar64 and `(int16_t)((uint32_t)v >> 16)`: the result was treated as never negative
  and compared as unsigned (found because every wall slider still above the screen was
  dropped as "far below it"). `whole()` in `src/game.c` uses a signed shift instead.
* oscar64 and small arrays in a region above 64 KB: an array of up to 256 bytes that would
  cross a page is moved to the next page with 16-bit arithmetic, which throws it and
  everything after it out of the region (and out of the PGZ). The table blocks'
  sections are declared `packed`, which switches that off.
* oscar64 `-O2` and `-Os`: the program is 1 to 2.4 KB smaller, but the status panel is
  filled in the wrong places and the frame timer never comes back, so the game stops
  after its first tick (in Foenijs; the cause was not tracked down). The build uses the
  default optimisation.

Whether the first two also fail on the real machine is not known yet.

To run a build in Foenijs: drop all eight files of `build/sd/` together on "Drop here to
save and run" (it needs an SD card image inserted from the Card Library first); it saves
them to the card image and starts `xenon2.pgz`.

## Fit with the F256K hardware

| ST original | F256K |
| --- | --- |
| 320x200, 16 colours | 320x200 at 70 Hz (`CLK_70`) or 320x240 at 60 Hz, 256-colour CLUTs |
| 20 x 12 visible 16x16 tiles | Tile map with 16x16 tiles, hardware scroll |
| Up to 352 tiles in a level | Two tile sets (256 tiles each) selected per map entry |
| Masked tiles over the star field | Transparent pixels in the tile layer; stars on a layer behind |
| Blocks of tiles drawn anywhere over the scenery (level 1's end creature, 96 x 112) | A second, small tile map on the layer in front, placed with its scroll registers |
| What was hit drawn for one tick as a shape in colour 7 | A second palette in which every entry is that colour: a sprite names it in its control byte; the block has a second copy in its tile map whose entries name it |
| Software sprites, 5 words per 16 px | 64 hardware sprites, 8-32 pixels square |
| Logic every 3rd VBL at 50 Hz (16.7 fps) | Every 4th frame at 70 Hz (17.5 fps) |
| YM2149 | Two SN76489 PSGs (SID sockets optional) - tune needs re-arranging |

Worst-case level (level 4): 90 KB tiles + 12 KB map + 117 KB level sprites + 128 KB
common sprites, about 350 KB of video data in a 512 KB machine.

Still to check on hardware: whether a 300-row tile map is accepted (otherwise feed it
through a smaller rolling window), scroll direction and offsets, two tile maps on two
layers, and joystick bit polarity. Level 1's end creature is a block of map tiles, not
a sprite; how the other levels build theirs is still to decode (only three frames exceed
one sprite cell). The tile-set field of a map entry is bit 8 upwards
(confirmed by f256lib's tilemap example).

## Requirements

* The craft must never fly over walls, and must never pass through the plants and
  creatures. Background (walls and wall growths): done in `src/game.c` with the
  original's own mask rule, and checked by `make test` on all five level maps.
  The growths on the walls are map tiles, so the same rule covers them, including the
  pictures they change to while they animate and after they are destroyed.
  One deliberate difference from the original: it shows the ship overlapping scenery for
  a tick before rewinding it, the port finishes the rewind inside the tick.
  Flying creatures: the original's box test. The ship cannot pass through one - touching
  it destroys the creature and costs the ship energy - and `make test` checks after every
  tick that no creature's box is left on the ship's and no shot is left inside a creature.
  The original deals with one touching creature per tick; the port deals with all of them.

## Sharing logic between C and Rust

The game is data-driven (maps, object tables, animation tables, per-level hooks). The
plan is to decode those tables into neutral files once, write the behaviour as a small
portable C core (`src/`), build that core natively for tests, and have the Bevy version
read the same data files and follow the same core as its reference.

### The shop on the F256

`src/shop.c` is the shop as decoded (reverse-engineering notes, "The shop"), on the
picture the front end uses.

* The screen comes loaded with everything that stands still (`tools/x2/shop.py` puts
  it together as `$10520` does). What changes is copied in when it changes: a
  monitor's cover, interference (rows out of a strip of it) and lit screen; his mouth,
  eyelids, brows and the seven things in his window, cut to the lines between the
  doors; doors, shutter and rollers; the mark, the buttons, the cash, each character.
* Hardware sprites for what lies over other things: the goods on the monitors (20,
  cells of 16 x 16, a few of 32 x 32), his hand (the part inside his window is copied
  into a cell of its own each frame), the edges of his doors (12 halves; for the one
  step at which they are half under the bars, cells with those rows left out).
* **What it sells**: the game core has speed-up, the two healths, autofire, rear shot,
  side shot, double shot, power-up, cannon (the side launcher), missile launcher, the
  two mine layers, bomb and homing missiles, and the shop adds advice, extra life and
  protection. The other seven (Nashwan power, electro ball, dive, laser, drone,
  flamer, shades) are weapons and extras the game does not have yet: they show the
  original's out-of-stock sign and he says "THAT ITEM IS OUT OF STOCK !". Their
  pictures are not in the file yet either. The shop's pieces now also use the front
  end's strip (`$7B700`), which is idle while the shop is open.
* **What it buys**: whatever is fitted in the ship's seven places except the forward
  shot, in the order of the places (nose, the four sides, rear, the seventh).
* **The ship's weapons** (`game.c`): `weapon[7]` and `power[7]` mirror the original's
  slots. Shots, missiles, the bomb, homing missiles and mines share a pool of 24
  (`X2_MAX_SHOTS`); the original has no fixed number, so with everything fitted and
  fire held a volley can still come up short. The pictures on the ship
  (`game_fitting`) are the pods, cannon flames, the double shot's nose, the rear gun
  and the mine layer.
* **Sprites** (`main.c`): the 64 hardware sprites are no longer split into fixed
  groups. Each frame they are handed out in drawing order - ship, shots, creatures,
  the end creature's parts, the weapons' pictures, worms, bullets, explosions - with
  as many held back as the creatures and bullets need, so those are never left out.
* **Where the port departs from the original, knowingly**: after a lost life the fire
  period is set from the refitted weapons in the order of the places (the original
  refits from a list whose order is not decoded); the area hit takes creatures in
  pool order, not in the order of the original's list.
* **What a homing missile goes after** (`homing_at`): the creatures of the pool, the
  parts of the arena worms, the parts of the end creature's arm and the end creature
  itself - in the original all of these are objects of the one list `$2C68` picks
  from. The first version only knew the pool, so in the arena the missiles flew out,
  waited and burst. Where a level's own creatures are not ported yet (levels 2 to 5)
  there is still often nothing on the screen for them, and they burst as the
  original's do with nothing to go after.
* **The stars** (`game_move_stars`, `main.c`, `plat_star`): behind the two tile maps
  the game now shows bitmap 0 - the picture the front end and the shop draw into -
  emptied each time the game's display comes back. A star is one pixel of it in the
  level's colours 4 to 7; a tick erases and plots only the ones that changed line.
  Being behind the tiles and sprites they show only where nothing else is, as in the
  original.
* **Room left**: 2.8 KB of the main region, 3.4 KB of the weapons' block, 0.5 KB of
  the front end's and 0.3 KB of the shop's (the linker map's "heap" is what is left
  of the main region: `$8E40`-`$9E00` in the package's build). What made the room:
  * The arrays only the front end or only the shop uses (star positions, high-score
    rows, the shop's monitors) have a first value, so oscar64 keeps them in that
    code's own block and not in the main region's variables - 0.9 KB. The other way
    round bites: a variable that main.c reads must *not* have a first value in
    front.c - `front_music` did, lived in the front end's block, and main.c read
    whatever table byte was at that address.
  * The picture's wiping, settling and scaling (`src/pic_draw.c`, 1.4 KB), which only
    the front end and the intro call, is compiled into each of those two blocks
    (`f256k_main.c` includes the file twice under other names).
  * The weapons (`src/arms.c`, 3.7 KB: what fires, the launchers, bomb, homing
    missiles, mine layer, electro ball, and what is fitted to the ship to draw) are a
    block of code of their own at `$3A000`, in slot 5 only while they run. game.c
    switches it in around each call into it (`ARMS()`: `fire_gun()`, the three
    `move_...()` of the weapons' objects, `game_fitting()`), and the three things it
    needs of game.c that read the level's tables - an area hit, an explosion, where a
    homing missile's target is - go through `far_...()` functions in the main region
    that put the tables back for the call. Everything else it calls (random numbers,
    aiming, asking for a sound) needs no tables. In the host build the file is simply
    the end of game.c. Checked in Foenijs with each weapon firing: 15 ticks a second,
    no life lost to a stray jump.
* **Drone, laser, super Nashwan power** (`src/arms.c`, `nashwan_on()` in game.c):
  the drone's shots and the lasers' bolts are not sprites but "marks" - blocks of one
  colour filled into the bitmap behind the scenery, where the stars are (`plat_bar()`,
  a fill; main.c wipes last tick's and has the stars drawn again where they were).
  So they pass behind rock. Departures from the original, on purpose: at most 15
  shots of the drone at a time, not 80 (asked for; a 6502 could not test 80 against
  every creature each tick anyway); a shot is a 3 x 3 block of colour 7; a bolt is a
  bar of colour 5 with colour 7 down the middle, without the stripes and the caps,
  and goes straight up from where it started instead of staying with its pod for
  three ticks; the bar that shows how long Nashwan power lasts is not drawn. The
  laser and the drone can be bought only once their pictures fit the shop's memory
  (they are out of stock; no shop of level 1 could sell them). Checked: host test
  (rings of 4 and 8, never more than 15, a shot takes 1, a bolt 3 a tick, Nashwan
  fits the seven things and gives the ship's own back after 170 ticks or a lost
  life); in Foenijs it was bought in the shop for 600, the ship carried cannons,
  lasers, drone, side and double shot, the game kept 15 ticks a second with fire
  held, and afterwards it had its forward shot again.
* **Effects**: recorded like the tune - the driver's effect routine (`$2CF7A`) run
  for each effect the port uses, with no tune playing - and kept as two short tracks
  each (a tone, the noise; 0.7 KB for fourteen). They play on the second PSG (every
  F256 has two; `plat_init()` puts both in both ears), so an effect does not take a
  voice from the tune as it does on the ST. The game asks (`sound_effect()`, voice 0
  for the original's `$414`, 1 for `$418`) and the effect starts with the next sound
  frame; the last asked for a voice in a frame wins, and a shot only asks if nothing
  else has. Where they sound: shots; small and big explosions; the ship's end and a
  bomb's or mine's blast (the big explosion on both voices); bubbles and capsules
  (two sounds); homing missiles leaving; a cannon firing; the end creature's arm
  coming out; the menu's and the shop's mark and fire, cash counted out, a monitor
  coming on. A YM channel that sounds tone and noise together chops one with the
  other; the PSG can only add them, each 4 dB down. Not in: the three effects that
  run until stopped (the shop's doors and its dark screen: `$16`, `$17`, `$2E`), the
  sound when a timed power runs out (`$13`; the port has no such timer yet) and those
  of the weapons that are not ported (`$12`, `$18`, `$19`). Checked: `tests/sound_test.c`
  plays every effect on either voice against the recorded frames; in Foenijs the bytes
  the second chip gets for the menu's two sounds equal the host player's, the game
  keeps 15.0 ticks a second with fire held, and with the music line off the game and
  the shop are silent but for the effects.
* **Music** (`src/sound.c`, `tools/x2/sound.py`): the tune is not transcribed but
  recorded. The exporter runs the original's own driver (init `$2CF42`, frame routine
  `$2CF50`) under an emulated 68000 (unicorn) and notes what it leaves in the YM2149's
  registers each frame, for the lead-in (2,694 frames) and one turn of the part that
  repeats (7,869). That is turned into what a PSG (SN76489, which every F256 has)
  should be doing in each frame - the YM's channels B and C are its two tones, the
  noise (channel A, the percussion) is the PSG's noise clocked by its third tone, which
  is kept silent - and packed as three tracks of frame commands (wait, set attenuation,
  set period and attenuation, repeat an earlier stretch, jump back): 23.0 KB for what
  would be 95 KB as plain frames. What does not carry over: the PSG's lowest note is
  109 Hz, so bass notes below that are an octave up (3,193 of the 10,563 frames); its
  volume steps are 2 dB to the YM's 3; and the noise that steps faster than can be
  heard (the hi-hat) is stepped at a rate an emulator can also make and lowered to
  match (`psg_noise()`). `tests/sound_test.c` checks the player against the recorded
  frames for the lead-in and three turns, in play (quieter, as the original's volume 12
  to the title's 15) and dying away.
* The player runs fifty times a second and nothing in the program runs on an
  interrupt, so `plat_sound_poll()` is called wherever time is spent: in
  `plat_wait_frames()`'s loop (which no longer uses a kernel timer event - it watches
  the kernel's frame count), between the parts of a game tick, every eighth line drawn and every eighth star of the front end. It calls the player in five of
  every six display frames. Measured in Foenijs (K2 and Jr): the bytes sent to the
  chip equal the host player's (first 20,000 at the title, 5,000 in play); a poll
  finds one frame gone by about three times in four and two otherwise, at the title
  and in play; the game still runs 15.0 ticks a second.
* Two things oscar64 (f256k-support, 9f73d35) did with this code, found only in the
  emulator because the host tests compile it with another compiler: `f(a) | f(a + 1)
  << 8` lost the first call's result (`snd_word()` now fetches the high byte first
  into a variable; the listing in `build/xenon2.raw.asm` shows what was made of it);
  and a build that differs in anything - here a debugging option - moves the main
  region's functions, so the intro's and the shop's code in the stage files, which
  call them, must come from the same compilation (`make package` and `make f256k`
  see to that; mixing their files does not work).
* A frame is one of the game's ticks (four display frames; the original's three at 50
  Hz). Measured in Foenijs: 14.95 frames a second while he talks.
* With held fire now repeating as in the original, the game's own behaviour changed
  too: every eighth tick, faster with autofire.
* `tests/shop_test.c` runs three shops with a script at the stick and checks every
  deal against the original's rules; types every text a second time the original's
  way on the original program's own font, and compares the window; checks on every
  frame that the parts of the screen that never change are untouched and that every
  lit monitor has its sprite. Paying full price for a sold weapon, wrapping a column
  late, ignoring the level's price limit or the room on the ship, or drawing a
  character a pixel off each fail it. What the monitors and the shopkeeper look like
  frame by frame is not compared with a second drawing of the original: that was
  checked by eye, on pictures of the test's screens and in the emulator.
* **oscar64**, three more things it would not take: a variable with the name of its
  struct (it stops without a message), `a ? b ? c : d : e` without brackets, and `?:`
  inside the arguments of one call in a loop (an assertion in its optimiser fails).
* Checked in Foenijs. K2 model, the shop half-way (opened by setting the game's "shop
  due" with a rear shot, two cannons and 5000 in cash): the rear shot sold for 1500
  with the hand at his chin, advice and a speed-up bought, EXIT; the level came back
  with every piece of its file in memory again byte for byte, the ship with its
  cannons and the cash it had left, also after the next lost life. Jr model: the shop
  after level 1 with nothing to sell, on to level 2; then the goodbye after level 5
  with the spot on the dark screen, and level 1 again.

### The intro on the F256

`src/intro.c` is the intro program's sequence (reverse-engineering notes, section 4) on
the same picture and the same scaling code as the front end (`src/pic.c`, taken out of
the front end for this: kept rows to the work space, kept columns from there, each run
of neighbours one copy; on the F256 now in one step, `plat_pic_pick()`).

* The original clears and redraws everything for every frame. Here the zooming logo or
  character, each line of text, the logo that stays and the two signs are elements
  that are drawn again when they change; what an element no longer covers is emptied.
* Text is ORed over the flying character in the original. That matters for the last
  step of a character arriving in the right half of the screen, which reaches back
  over the one before it: there the port puts the line's pixels back a pixel at a
  time (at most 2 x 14 x 4 of them).
* Logo frames last four display frames (the original's three at 50 Hz), text frames
  one. Measured in Foenijs: 66 ms a logo frame, 16.6 ms a text frame.
* Fire ends the intro at once. The last screen stays 100 frames, where the original
  waits for the game to be loaded, and "INSERT OTHER DISK" is left out. The tune starts
  with the title and dies away when fire leaves it (`$82E2`, `$86D0`).
* `tests/intro_test.c` draws every frame the original's way and in its order - zooming
  thing pixel by pixel through the 32-bit masks, then the text ORed in - and compares
  it with the port's picture (835 frames), and counts the frames at each scale against
  the original's loops. Leaving out the OR, reversing the masks, rounding the corner
  towards zero or starting the text scales at 6 each fail it.
* **oscar64 and code above 64 KB**: the intro's section is `packed`. Otherwise the
  linker, for an object it wants to keep from crossing a page, rounds the address up
  with `& 0xff00` and so drops everything above 64 KB: the object gets an address
  outside its region and is left out of the program, without a message.
  `tools/make_sd.py` reads the linker's map and refuses a build in which an object of
  the intro is outside its block. The intro's code is taken out of the PGZ
  (`tools/pgz_split.py`) and put in `x2intro.bin`, so the machine's loader is never
  asked to load above 64 KB.
* Checked in Foenijs on the K2 and Jr models from the SD image: both credits, the flash
  with the title picture, the two logos with their signs, then the title sequence;
  fire in the middle of the first credit went straight to the title; a game started
  from there loaded level 1 over the intro and played.

## Order of work

1. Done: attack-wave, animation and flight-path tables; player, shots, wave enemies,
   bullets, explosions and their collisions; level 1's fixed creatures; lives and
   restart points; status panel; capsules, pick-ups (speed, energy, rear shot, power,
   zapper, side launcher with its missiles - every kind level 1 holds), credit bubbles; the mid-level scroll event; the arena worms before the
   shop (a shot part goes up in a small explosion; the original throws it off as debris);
   the end creature (block, arm, weak spot, its end with bubbles and explosions - seven
   explosions at a time, not twenty at once) and the end of the level. A hit that counts
   on the end creature goes up in an explosion at its weak spot, a big one once two
   thirds of its energy are gone: that is the port's own - the original draws the
   creature for a tick as a shape in one colour, which is how ordinary enemies still
   show a hit. The front end: title sequence with the logo, credits and high scores,
   select menu, loading and get-ready messages, name entry, continue, game over.
   Loading from the SD card: the program alone is started, and it reads the intro, the
   front end, the common sprites and each level as it needs them; a finished level
   leads to the next. The intro program's sequence: both credits, the title picture,
   the two music logos. The shop, half-way through a level and after it, with what the
   game core can deliver; the goodbye after level 5. Held fire repeats, and autofire.
2. Still to do for level 1: the intro's sampled music. (Two players take turns now:
   `game_player_save()` / `game_player_load()` put by and bring back what a player
   restarts with - score, lives, level, restart point, the ship as saved there, cash -
   and main.c passes the turn at every lost life while the other has lives; a player
   whose lives are gone gets his game-over screens and the other plays on. Unlike the
   original a player's level starts afresh when his turn comes: scenery he destroyed
   is back and the end creature has its energy again. Checked in Foenijs: "GET READY
   PLAYER 2", the turn and each one's lives through five lost lives, and player 2
   playing on after player 1 was out.)
3. Run it on the real F256K and fix what the hardware shows.
4. Levels 2-5: their own creatures and end creatures (their maps, waves and paths load
   and play now).
5. Bevy front end on the same data.
6. The intro's sampled music, and the shop's three sounds that run until stopped.
