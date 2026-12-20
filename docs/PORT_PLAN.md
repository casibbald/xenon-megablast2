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
* **Assets**: placed at 24-bit addresses with `#pragma section/region/data` + `#embed`;
  `tools/export_assets.py` generates `src/gen_levelN.h` with those blocks and the palette.
  The portable tables go to `src/gen_common.h` (main program: sprite frames, sine table)
  and `src/gen_dataN.h` (level: sprite frames, waves, definitions, animations, paths).
* **Upload**: `FoenixRetro/FoenixMgr` over the USB debug port (`make upload PORT=...`,
  command line not tried yet). **Emulator**: `FoenixRetro/junior-emulator` (Windows, Mac,
  Linux; needs SDL2).
* **Fallback compiler**: Calypsi. `X65/K816` is a high-level assembler for the 65816
  that emits ca65 source - not needed for the C port.

`make deps` clones all of these into `third_party/` (git-ignored); `make toolchain`
builds oscar64; `make f256k` builds `build/xenon2.pgz`.

Current state: `src/f256k_main.c` + `src/main.c` + `src/game.c` compile to a 276 KB PGZ
(level 1 tiles at $010000, map at $028000, level sprites at $02C000, common sprites at
$04C000, 30 KB of program and tables from $0280). In the Foenijs web emulator
(https://www.white-flame.com/foenijs/, F256K model) it shows the level 1 map with the
right colours, scrolls it at one pixel per tick (15 ticks a second), draws the player
ship with its tilt frames, moves it with the original's speeds, rewinds it out of the
walls and fires the standard twin shot (keyboard: W A S D and space, tried with key
events in the emulator). The attack waves fly their paths, can be shot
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
| 0-4 | $0280-$9FFF | The program: code, the small tables, variables, a 512-byte stack (40 KB; about 6.5 KB free with the whole of level 1 and the calls into the front end in) |
| 5 | $A000-$BFFF | A window on the big read-only tables, one 8 KB block at a time - or on the front end, which is code and tables in RAM block 5 (7.0 KB of 8.2) |
| 7 | $E000-$FFFF | The kernel; f256lib maps other memory here, with interrupts off, for its far pokes |

The tables come in two sets (`src/platform.h`): the *main* set (sprite frames of the main
program, tile solidity masks and their index, the ship's mask: 7.8 KB for level 1) and
the *paths* set (attack waves, flight paths and where each path starts: 8.0 KB of 8.2
for level 1). The main set is in the window unless the core has asked for the other,
which it does only while it scans the waves or steps an object along its path
(`plat_tables()`; on the F256K that is one store to the MMU). The core takes what it
needs of a wave by value before it switches back, so it never holds a pointer into a set
that is out of reach. `make test` checks exactly that: it keeps each set in memory of its
own and makes the one not asked for unreadable, so a wrong read stops the test with a
memory fault (and both are read-only, so a write would too).

How the blocks get there without a change to the compiler: oscar64 links a table at the
address it is loaded at, and keeps the low 16 bits for pointers. So each block is given
a region in high memory whose address ends in $A000 - `$7A000` and `$4A000`, the two such
blocks the video data leaves free - and its tables come out linked for the window. The
PGZ loads them there like the tiles and sprites. The generated headers carry the section
pragmas (`#ifdef X2_BANKED_TABLES`), so the host build and a later Bevy build see plain
arrays.

A block's contents depend only on the slot it is read through, not on where it is kept.
A third set, when it is needed (level 4's solidity masks will not fit beside the main
frames), is another block and another number for `plat_tables()`; there are no more free
addresses ending in $A000 below 512 KB without moving sprite data, so that will want
either the sprites moved or a post-link step that moves the block.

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
  2) at `$36000`, shown instead of the tile maps, sprites and text by switching the
  master control register; the original's 200 lines sit in the middle of it. Fonts and
  logo are loaded one byte a pixel at `$6CC00` (35 KB together); work space is at
  `$75700` (a line of text at full size) and `$24000` (the rows of a picture on their
  way to the screen).
* **Drawing** is all rectangle copies and fills by Vicky's DMA (`plat_pic_copy`,
  `plat_pic_fill`), which works anywhere in RAM without mapping anything. The original
  clears the screen and draws everything again each frame; here nothing is cleared, and
  when a line or the logo changes size the strips it no longer covers are emptied, so
  nothing flickers. Scaling uses the original's masks: the kept rows go to the work
  space, then the kept columns go from there to the picture, neighbours in one copy -
  at most 195 copies and fills in a frame. Stars are single bytes peeked and poked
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
  one), music (the choice is kept), the extra credit for a finished level, and the
  intro program's logos and title picture, which need the SD card loading that the
  next level needs too. The bitmap sits where only level 1 leaves room; with levels
  loaded from the SD card the front end's memory has to be planned again.
* **Not tried on hardware**: DMA while the display is on (f256lib waits for the
  vertical blank before each DMA; this code does not, and the emulator would not show
  the difference), and DMA to addresses above 256 KB.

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

What that gives the port:

* One level per PGZ becomes the program plus one set of files per level on the card
  (tiles, map, level sprites, the level's table blocks), read into place when a level
  starts. This is the way to the next level, and it takes the 268 KB of video data out
  of the PGZ.
* The table blocks are read-only and are reached through an MMU slot, and their
  contents do not depend on which block they are in. With a cartridge they can live in
  `$80`-`$9F`: there is room for every level's tables at once and for the third set
  level 4 needs, without moving sprite data. Only the block numbers given to
  `plat_tables()` change, and the program has to read the blocks in from the card
  (whether `pexec` will load a PGZ segment there has not been checked).
* The game should use a cartridge when it finds one and not need it: level 1 fits
  without.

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

To run a build in Foenijs: drop `build/xenon2.pgz` on "Drop here to save and run" (it
needs an SD card image inserted from the Card Library first).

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

## Order of work

1. Done: attack-wave, animation and flight-path tables; player, shots, wave enemies,
   bullets, explosions and their collisions; level 1's fixed creatures; lives and
   restart points; status panel; capsules, pick-ups (speed, energy, rear shot, power,
   zapper, side launcher with its missiles - every kind level 1 holds), credit bubbles; the mid-level scroll event; the arena worms before the
   shop (a shot part goes up in a small explosion; the original throws it off as debris);
   the end creature (block, arm, weak spot, its end with bubbles and explosions - seven
   explosions at a time, not twenty at once) and the end of the level. The level then
   starts again with score, lives, cash and weapons kept, because only one level is in
   the build. The front end: title sequence with the logo, credits and high scores,
   select menu, loading and get-ready messages, name entry, continue, game over.
2. Still to do for level 1: the shop, loading the next level, the in-game star field,
   sound; the intro program's logos and title picture; two players.
3. Run it on the real F256K and fix what the hardware shows.
4. Levels 2-5 as separate builds or loaded from the SD card.
5. Bevy front end on the same data.
6. Music (needs the YM driver decoded or run under emulation).
