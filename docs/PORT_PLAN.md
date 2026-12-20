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
| 0-4 | $0280-$9FFF | The program: code, the small tables, variables, a 512-byte stack (40 KB; about 8 KB free with the whole of level 1 in) |
| 5 | $A000-$BFFF | A window on the big read-only tables, one 8 KB block at a time |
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

The F256's program loader loses the part of a segment that starts below $8000 and runs
past it (the machine resets instead of starting). The program no longer reaches $8000;
`tools/pgz_split.py` still cuts such a segment in two if it ever does, and `make f256k`
runs it.

### Cartridges

The F256K's expansion cartridge is flash at MMU blocks `$80`-`$9F` (256 KB). The kernel
starts the first block there that begins with a program header (`$F2 $56`, size in 8 KB
blocks, the slot to map it to, start address, name - `F256_MicroKernel/docs/README.md`),
ahead of anything in on-board flash. What this port already does that suits a cartridge:

* The table blocks are read-only and are reached through an MMU slot, so on a cartridge
  they can be read in place: map the cartridge block instead of the RAM block. Only the
  two block numbers in the generated header change.
* Nothing the game writes lives in a table: the level map (which the fixed creatures and
  the end creature change) is separate and in RAM.

What a cartridge build still needs:

* The video data has to be in RAM for the display (assumed: Vicky's tile, map and sprite
  addresses are RAM addresses; not yet checked against a cartridge), and level 1 alone
  is 268 KB of it
  (tiles 82, map 12, level sprites 40, main sprites 134) - more than the cartridge
  holds. It has to be packed and unpacked into RAM by a loader; the original packs its
  levels too (LZHUF, `docs/REVERSE_ENGINEERING.md`).
* The program itself: either a small loader in the first cartridge block that copies
  the 29 KB program down to RAM and starts it, or the code linked to run from cartridge
  blocks with its variables in RAM. The first is the smaller step from a PGZ.
* An image builder that lays out the header block, loader, program, table blocks and
  packed data, and writes the block numbers the program is built with.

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
   the build.
2. Still to do for level 1: the shop, loading the next level, game-over and
   continue screens, the star field, sound.
3. Run it on the real F256K and fix what the hardware shows.
4. Levels 2-5 as separate builds or loaded from the SD card.
5. Bevy front end on the same data.
6. Music (needs the YM driver decoded or run under emulation).
