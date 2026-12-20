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
| `waves.json` | Bevy | wave triggers, wave definitions, animation tables and flight paths as plain lists |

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

Current state: `src/f256k_main.c` + `src/main.c` + `src/game.c` compile to a 257 KB PGZ
(level 1 tiles at $010000, map at $028000, level sprites at $02C000, common sprites at
$04C000, 32 KB of program and tables from $0280). In the Foenijs web emulator
(https://www.white-flame.com/foenijs/, F256K model) it shows the level 1 map with the
right colours, scrolls it at one pixel per tick (15 ticks a second), draws the player
ship with its tilt frames, moves it with the original's speeds, rewinds it out of the
walls and fires the standard twin shot; the attack waves fly their paths, can be shot
(explosion, score) and hurt the ship when they touch it. Sprite slots: ship 0, shots
1-16, enemies 17-40, enemy bullets 41-52, explosions 53-60. Keyboard and joystick input
are untested, there is no energy or score display yet, and it has not run on real
hardware.

Two f256lib-oscar64 helpers are avoided because they did not work in that emulator:
`platformSetGraphicMode()` (its bit layout is shifted by one, so GRAPH stays off and the
screen is black - the port writes `$34` to `VKY_MSTR_CTRL_0` itself) and
`graphicsWaitVerticalBlank()` (waits for raster row 482 and never returned - the port
paces frames with a MicroKernel frame timer instead). Whether either also fails on the
real machine is not known yet.

To run a build in Foenijs: drop `build/xenon2.pgz` on "Drop here to save and run" (it
needs an SD card image inserted from the Card Library first).

## Fit with the F256K hardware

| ST original | F256K |
| --- | --- |
| 320x200, 16 colours | 320x200 at 70 Hz (`CLK_70`) or 320x240 at 60 Hz, 256-colour CLUTs |
| 20 x 12 visible 16x16 tiles | Tile map with 16x16 tiles, hardware scroll |
| Up to 352 tiles in a level | Two tile sets (256 tiles each) selected per map entry |
| Masked tiles over the star field | Transparent pixels in the tile layer; stars on a layer behind |
| Software sprites, 5 words per 16 px | 64 hardware sprites, 8-32 pixels square |
| Logic every 3rd VBL at 50 Hz (16.7 fps) | Every 4th frame at 70 Hz (17.5 fps) |
| YM2149 | Two SN76489 PSGs (SID sockets optional) - tune needs re-arranging |

Worst-case level (level 4): 90 KB tiles + 12 KB map + 117 KB level sprites + 128 KB
common sprites, about 350 KB of video data in a 512 KB machine.

Still to check on hardware: whether a 300-row tile map is accepted (otherwise feed it
through a smaller rolling window), scroll direction and offsets, and joystick bit
polarity. Still to decode: how bosses and other shapes larger than 32x32 are built (only
three frames exceed one sprite cell). The tile-set field of a map entry is bit 8 upwards
(confirmed by f256lib's tilemap example).

## Requirements

* The craft must never fly over walls, and must never pass through the plants and
  creatures. Background (walls and wall growths): done in `src/game.c` with the
  original's own mask rule, and checked by `make test` on all five level maps.
  The plants on the walls are map tiles, so the same rule covers them.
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
   bullets, explosions and their collisions in the portable core.
2. Next in the core: fixed creatures, the wave types that use level routines, capsules
   and power-ups, bonus bubbles, losing a life, energy and score display, bosses, shop.
3. Run it on the real F256K and fix what the hardware shows.
4. Levels 2-5 as separate builds or loaded from the SD card.
5. Bevy front end on the same data.
6. Music (needs the YM driver decoded or run under emulation).
