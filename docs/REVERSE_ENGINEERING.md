# Xenon 2: Megablast (Atari ST) - reverse-engineering notes

All addresses are 68000 addresses in hex. Everything here was derived from the Pasti
dumps `Disk 1 of 2 [!]` and `Disk 2 of 2 [!]` and can be reproduced with
`tools/extract.py`. "Verified" means checked against the bytes, not against a running
machine: nothing has been executed in an emulator yet.

## 1. The disk images

Both disks are single-sided, 80 tracks, 10 sectors per track (800 x 512 bytes). The boot
sectors carry a BPB but there is **no filesystem**: everything is read by logical sector
number (`track * 10 + sector - 1`) straight through the WD1772.

| Image | What it is |
| --- | --- |
| `Disk 1 [!].stx` | Original. Track 0 sector 6 is the Copylock key sector (CRC error, fuzzy bits, read time 17073 us against 16384 us nominal) |
| `Disk 1 [a] / [a2] / [a3]` | Same sector data; only the unstable bytes of the key sector differ |
| `Disk 1 (no flags).st` | Not the original: Copylock already removed, main game stored unencrypted, a "PRESS T FOR TRAINER" hook added, loader patched to read the level data from side 1. It is side 0 of a two-sided crack |
| `Disk 1 [cr Fallen Angels].st` | Original plus crack intro (sectors 790-794), fixed key sector, key `$DE534692` patched in |
| `Disk 2 [!] / [a] / [a2] / [b2]` | Identical sector data |
| `Disk 2 [b].st` | Mislabelled: holds part of the cracked disk 1 data, no boot sector |
| `[cr Bitcrack Brothers]`, `[cr Delight]`, `[cr Replicants]` | Two-sided single-disk cracks: disk 2's sectors on side 1, a cracked disk 1 on side 0 |

### Disk 1 layout

| Logical sectors | Content |
| --- | --- |
| 0 | Boot sector, OEM tag `X2` |
| 5 | Copylock key sector: `Rob Northen Comp` + serial |
| 10-329 | Intro/loader, Copylock-wrapped, loaded to `$40000` |
| 340-799 | Main game, XOR-chained, loaded to `$400` |

### Disk 2 layout

Sector 0 is a boot sector tagged `X2B` (the game checks for `X2B ` at offset 2 to
recognise the disk). Sectors 1-799 are one continuous LZHUF-packed stream (section 5).

## 2. Boot sector

1. `$FF8260 & 3 == 2` -> prints "Xenon 2 needs a colour monitor" and hangs.
2. Masks the MFP except the keyboard ACIA, installs a stub ACIA handler at `$118`.
3. Own FDC routine (seek, read-sector, DMA) reads 320 sectors from logical 10 to
   `$40000` and jumps there. TOS is never used again.

## 3. Copylock (Rob Northen, two nested instances)

`$40000` starts with a Copylock wrapper. Its body is encrypted per instruction and
decoded on the fly by the trace exception handler: before each instruction runs,
`long(pc) ^= swap(not(long(pc - 4)))`, and the previous instruction is re-encrypted.
`ILLEGAL` (`$4AFC`) toggles tracing. `tools/x2/copylock.py` does the same decode
statically.

What the wrapper does:

* points exception vectors 2-9 into itself;
* reads track 0 sector 1 and sector 6 while polling the DMA address counter, and requires
  sector 6 to take at least 2 % longer than sector 1 (the slow-bitrate sector);
* requires sector 6 to start with `Rob Northen Comp`;
* key = for the first six longs of the sector: `key = rol(key + long, 3)` -> `$DE534692`;
* the key is written into the trace vector (`$24`), so every later stage depends on it.

Layer 1 (`$406D0`): `$24 ^= $DE553A6C` -> `$67CFE`, a 34-byte handler at the end of the
loaded image. It moves `$406F0-$67CFE` down to `$40000` with
`out[i] = in[i] ^ out[i-1]` (seed `key.b ^ $B8 = $2A`), then restarts at `$40000`.

Layer 2: the decrypted program runs 124 bytes of real start-up code, pushes
`$DE575726` and enters a second Copylock that repeats the disk check. Its tail
(`$40736`) XORs itself with the key, decrypts `$40A7C` upwards with the same running XOR
(seed `$2A`) and finally `$24 ^= $DE575726` -> `$411B4`, the real entry, reached through
a trace exception. Two instructions modify the opcode that follows them and rely on the
68000 prefetch to execute the old one - an anti-emulation trick.

Result: `intro_40000.bin`, 161294 bytes. Cross-checks: the unflagged `.st` image (a
memory-dump crack) matches it byte for byte outside the Copylock areas and one trainer
patch, and the Fallen Angels crack patches in the same key value.

## 4. Intro / loader program (`$40000`, entry `$411B4`)

Only about 2.7 KB is code; the rest is graphics and sample data.

* Timer A (`$134` -> `$417C4`) at 2457600 / 4 / 77 = 7979 Hz plays 8-bit samples through
  the YM2149: each byte indexes a 256 x 8 table at `$41822` of volume triples for
  channels A/B/C. Two samples (`$4BB0A`, 64706 bytes; `$5B7CC`, 48704 bytes) are
  sequenced by the 12-entry playlist at `$41760`.
* While the logos zoom in and out it loads the main game in the background: 460 sectors
  from logical 340 to `$400`, one sector per poll of the FDC interrupt line.
* Graphics: 16x16 two-plane font at `$42022` (character order at `$416C9`), four
  two-plane logos (Image Works `$43C8A` 64x133, Bitmap Brothers `$4347E` 80x103,
  Rhythm King `$42E2A` 80x81, Bomb the Bass `$42722` 96x75), 320x94 four-plane title at
  `$4804A`. Palette at `$40A5C`.
* The sequence (`$411E8` on). A frame (`$40CCC`) clears the screen (`$40C7A`; once the
  title picture is up, only below line 94), draws one thing zooming (`$40B1A`) at the
  scale in `$40A44`, calls three hooks (`$40A46/4A/4E`) that draw what stands still,
  and flips (`$40A7C`), waiting `$40A34` vertical blanks: 3, or 1 while text flies.
  * Scale is in 32nds. A table of 33 longs at `$40BF6` has, for each scale, the rows
    and columns to keep out of every 32 (bit 31 first). A thing's corner is given from
    the middle of the screen and scaled too: x = 160 + (dx * s >> 5), y = 100 +
    (dy * s >> 5). At scale 32 a logo is drawn from a four-plane copy instead.
  * Text in (`$40DC6`): each character that is not a space is the zooming thing, on its
    way from the middle to its place in the line at scales 4, 10, 16, 22, 28; a hook
    (`$40EDC`) draws the characters before it. Text out (`$40E54`): from the last
    character back, each at 32, 21, 10. Text is ORed into the screen (`$40DA8`), after
    the zooming character, so where the two meet both show.
  * Logo in (`$40CFC`) at scales 1 to 32, hold (`$40CE8`) 31 frames, out (`$40D34`) 32
    to 1.
  * Order: "IMAGEWORKS" at line 0, "PRESENTS" at line 184, the Image Works logo in,
    held, out, the lines out from the lower one; then "A BITMAP BROTHERS", "GAME" and
    the Bitmap Brothers logo the same way, with a copyright sign at (112, 139) while it
    is held. Then the palette goes to black, the screen is cleared, the palette comes
    up again in 7 steps (`$41016`) and goes to white and back in 14 frames of one
    blank each with the title picture drawn in the middle of them (`$4106E`). Rhythm
    King zooms in to the lower right and stays, with a copyright sign at (224, 172)
    and a sound-recording sign at (224, 188) - whose last four rows fall off the
    screen - and Bomb the Bass zooms in to the lower left. There it waits for the
    game to be loaded, then both zoom out.
* After "INSERT OTHER DISK" it re-reads sector 0 until it finds `X2B `, runs the running
  XOR (seed `$2A`) **twice** over `$400-$40000`, sets `$24 ^= $415B4` -> `$400`,
  turns tracing on and executes `JMP $800`: the trace exception lands on `$400`.

## 5. Main game program (`$400-$39C00`, entry `$400` -> `$787A`)

* Points every exception vector at `$787A` (any crash restarts the game), stack `$3D7FC`.
* VBL handler `$294E` (alternate `$2924` during disk access), keyboard ACIA `$FC2`.
* Game speed: one logic frame per 3 VBLs at 50 Hz, per 4 at 60 Hz (`$410`).
* Two screens: `$3D800` and `$45F00`; line offset table at `$3D41C`.
* 48 stars (`$3D1DC`, six bytes each: screen offset, pixel mask, a fraction), placed at
  random when a game starts (`$7F0A`). Each tick (`$2ABA`, called with the pixels the
  level scrolled, `$CD8`) star n moves down by that many times (384 + 8n) / 384 lines
  (table `$2A98` holds 384 x the scroll), so the first keeps pace with the scenery and
  the last is nearly twice as fast; they wrap round the 192 lines. `$2B1A` draws them
  only where all four planes are empty, twelve each in colours 4, 5, 6 and 7.
* Music/effects driver: init `$2CF42` (D0 = tune; there is only tune 0), play
  `$2CF50` (once per VBL), effect `$2CF7A` (D0 = effect, D1 = channel), stop `$2CF5E`,
  die away `$2CF96` (a step down every eighth frame). Driver and data run to `$32D5C`.
  Its master volume is the byte at `$2D0BD`. It reads `$FFFA01` bit 7 (colour monitor)
  and `$FF820A` bit 1 (50 Hz) to skip frames on a 60 or 71 Hz display.
  * The tune is started at the title (`$82E2`, volume 15) and, if the menu's music
    line (`$9FC`) is on, when play starts and after every "get ready" (`$7A20`,
    `$7DBC`, `$7E46`, `$7EF8`; volume 12); it dies away when fire leaves the title
    (`$86D4`) and is stopped for the shop (`$7CF8`, `$11C08`).
  * Effects are asked for through `$414` (channel 2, YM channel C) and `$418`
    (channel 1, YM B), which the VBL handler `$2952` passes on; -1 means none, and a
    later request in the same frame replaces an earlier one. Numbers 0 to `$2E` exist,
    2 to 140 frames long; `$15`, `$17`, `$19`, `$1F`, `$23` and `$2E` run until
    stopped. An effect is one channel sounding a tone, the noise or both at a volume
    that falls; the driver's volume (`$2D0BD`) does not change it. Who asks for what:
    `$6996` a shot (`2`, only if `$414` is free); `$3A64` an explosion (`$2C` small,
    `$F` big, on `$418`); `$4AFA` the blasts of `$4A98` (`$F` on both, and at once on
    channel 0 too - so the bomb's own `$11` at `$4B3E` is never heard); `$6548` the
    ship's end (`$F` on both); `$4F9C` a bubble (`3`); `$502A` a capsule (`5`, or `$28`
    for the things whose entry in `$5040` starts with `$FF`: speed-up, autofire, the
    two energies, power); `$5F4A` homing missiles (`4`); `$494E` a cannon (`$24`);
    `$46E0` electro ball (`$12`); `$47F0` laser (`$18`); `$443E` (`$19`, while fire is
    held); `$6C10` when the count at `$434` runs out (`$13`); level 1's `$506D4` when
    the end creature's arm starts out (`$1A` on `$418`); the menu `$8D54`/`$8D74` (`$B`,
    a move) and `$8D96` (`$D`, fire); the shop `$11668` (`$B`), `$1171E` and `$10D94`
    (`$D`: fire, and each hundred counted out), `$12048` (`1`, a monitor about to come
    on, if nothing else sounds), `$10634`-`$10800` (`$16`, `$17`, `$2E`).
  * What the tune uses of the YM2149: tones on channels B and C, noise alone on
    channel A (now and then on B or C too), no envelopes. Its sequencer steps 19
    times in 64 frames; after a lead-in of 2,694 frames it repeats every 2,336 steps,
    which is 7,868.6 frames, so the registers themselves only repeat exactly after
    149,504 frames.
* Disk routine `$9824` (D0 = stream sector, D1 = count, A0 = buffer). Stream sectors
  1-18 are copied from RAM (`$32B5C + n * $200`, embedded in the program); sector
  n > 18 is physical sector n - 18 of disk 2.
* Level table at `$784A`, 8 bytes per level: cache pointer, start sector, byte offset.
  On machines with more than 512 KB (probed by writing `ERIC` above `$80000`) unpacked
  levels are cached so they never reload.
* Left-over assembler source text survives in the padding, e.g. `rsset custom_code`,
  `bgscr_ptr rs.l 1`, `map_ptr rs.l 1`, `modbase_ptr rs.l 1`, `test_bg_hit rs.l 1`.

### Level packing

LZHUF (LZSS with 4096-byte window, matches up to 60 bytes, adaptive Huffman), decoder at
`$9146`. Two deviations from stock LZHUF.C: the window is pre-filled LArc-style, and
each file is framed as zero padding, marker `$2A`, 32-bit **little-endian** unpacked
size, bitstream.

| Level | Stream offset | Packed | Unpacked |
| --- | --- | --- | --- |
| 1 | `$4` | 71513 | 124060 |
| 2 | `$11761` | 78679 | 137836 |
| 3 | `$24ABC` | 83328 | 145496 |
| 4 | `$39040` | 110436 | 183880 |
| 5 | `$53FA8` | 74238 | 165944 |

## 6. Level module format (loaded at `$4F000`)

A level is data **and code**. The header is a table of pointers and `BRA.W` entries:

| Offset | Meaning |
| --- | --- |
| `$00` | pointer: `bgscr_ptr`, the pre-drawn backdrop strip used behind empty and masked tiles |
| `$04` | pointer: background map |
| `$08` | pointer: tile base |
| `$0C` | hook `test_bg_hit`: background test for shots and objects (level 1: always "no hit") |
| `$10`, `$18` | hooks: start a wave / place a fixed creature (called by the trigger scan `$3DC2`) |
| `$20`, `$24`, `$2C` | hooks: level init, per-tick level code (scroll events, animated map tiles), player swap |
| `$14` | pointer: fixed-creature trigger table |
| `$30` | pointer: table of flight-path pointers |
| `$34`, `$38` | pointers: start of the path data, and the wave trigger table (which also ends the path data) |
| `$28` | data pointer (not decoded yet) |
| `$1C` | pointer: 16-word palette (colours 1-3 change per level) |
| `$3C`, `$3E` | two words read at `$7D08`/`$7D30` (not decoded yet) |

**Map**: 300 rows of 20 words (6000 words), one word per 16x16 tile. The level starts at
the last row and scrolls towards row 0.

* `0` - empty: only the star layer is drawn.
* `1..$7FFF` - opaque tile at `tile_base + word * 16`: 16 rows x 4 plane words (128 bytes).
* bit 15 set - masked tile at `tile_base + (word & $7FFF) * 16`: 16 rows x 12 bytes
  (mask long for planes 0/1, data long planes 0/1, data long planes 2/3), drawn over the
  star layer.

**Sprite frame** (routines `$10AE`, `$15A8`, `$191E`; A0 = frame, D0/D1 = x/y): words
`x hotspot`, `y hotspot`, `width`, `height - 1`; then for each row five groups of
`cols` words (`cols` = number of 16-pixel columns): plane 0, plane 1, plane 2, plane 3,
mask (mask bit set = transparent). Frames are found by scanning for this shape, so the
sheets are in memory order and mostly unnamed.

## 7. Object system (main program)

* Five linked lists of objects; list heads are the pointers at `$A88`, `$B4C`, `$AEA`,
  `$BAE` and `$C10`. `$3E42` walks each list calling the update routine of every object,
  then walks them again calling the draw routines.
* Object record fields found so far:

  | Offset | Meaning |
  | --- | --- |
  | `$00` | word, non-zero while the record is in use (zero ends the list walk) |
  | `$02` | pointer to the update routine |
  | `$06` | pointer to the draw routine |
  | `$12` | pointer to the next object |
  | `$16` | pointer to the current sprite frame |
  | `$20`, `$24` | x and y position (words) |
  | `$44` | id word, matched against the 8-entry table at `$43C` |

* The standard draw routine `$10A2` loads x, y and the frame pointer and falls into the
  sprite blitter at `$10AE`; `$1594`/`$1912` do the same for the other two blitters.
* Handlers are only reached through these pointers. `tools/x2/disasm.py` therefore
  collects every `MOVE.L #addr,2(An)` / `6(An)` immediate as an entry point: 34 handlers
  in the main program (27 update, 7 draw: `$10A2 $1594 $1912 $1CD6 $39A2 $6432 $6CBA`)
  and 8 to 14 inside each level module. That raises the code reached in the main
  program from 24.8 KB to 34.5 KB.
* The player object gets frame `$208EA` (32 x 27 pixels, hotspot 15,15) at `$72BE`.
* Main loop (`$7A2E`), in call order: `$1DD0` background, `$2B1A` stars, `$28DC`,
  `$88EA`, `$702C`, `$6F36`, `$1BD4`, `$7006`, `$4F024` (level hook), `$3E42` objects,
  `$6BA8`, `$6A1C`, `$3DC2`. Only the ones named here have been read.

### Player ship (`$6734` handler, `$661C` movement, `$7B5A` scroll)

* Input byte `$A00`: bit 0 up, 1 down, 2 left, 3 right.
* Tilt `$CDE` runs -6..6: held left/right steps it by one per tick towards the limit
  (first snapping to 0 if it was on the other side); released, it decays by one per tick.
  The ship frame comes from the 13-entry table at `$6906` indexed by tilt (five distinct
  frames).
* Horizontal speed per tick is the tilt, or the full 6 while the direction is held,
  halved with no speed-up, x1 with one, x1.5 with two (`$C9E`). X is clamped to 14..304.
* Vertical speed is 3 + speed-ups per tick between y 16 and 176. Pushing up at the top
  keeps the scroll at 1; pushing down at the bottom scrolls **backwards** at 1 until the
  back limit `$CEA` is reached.
* Scroll: position `$CD0` starts at `$1200` and counts down by the scroll speed `$CDA`
  (standard `$CCC` = 1). A non-standard speed doubles after 35 consecutive ticks. The
  back limit trails 16 pixels (`$CEE`) behind the scroll.
* Every tick the handler records (scroll, x, y) in a 17-entry history at `$47C`. When the
  silhouette test reports a hit, the tilt is cleared, the back limit is raised to
  scroll + 16 and the ship is **rewound** through that history, one entry per tick, to
  the same place in the level (scrolling back if that place is now below y 176). If 16
  further steps do not free it, `$6536` destroys the ship.
* Object contact (`$38C4`): damage 8, or 16 if the object's byte `$35` is set, through
  `$65A4`; the ship is then drawn by the flashing blitter `$1594`. Object types `$50`
  and `$54` are exempt.

### Shots and the gun

* The standard gun (shop item 1, weapon type `$94`, handler `$5DC8`) is not drawn. On
  the fire flag (`$A6A`, latched once per tick from `$A01`) it calls `$6990` once:
  velocity (0, -9), offset (0, -6) from the ship, frame table `$2FBE`. An earlier
  version of these notes took `$43B8` for it; that is the **double shot** (item 14,
  type `$C0`), which is drawn on the ship's nose (sprite `$2BC3E`) and calls `$6990`
  twice, offsets (-5, -12) and (+6, -12).
* `$6990` allocates an object in list `$BAE`: type `$10`, update `$6086`, draw `$1CD6`,
  velocity in `$2A`/`$2E`, power level in `$42`.
* `$6086` adds the velocity each tick, retires the shot once x >= `$138` or y >= `$C0`
  (unsigned), and otherwise point-tests it with `$3950`; on a hit it calls the target's
  hit routine with the shot's power as damage.
* Shot sprites use their own format (draw routine `$1CD6`): x hotspot, y hotspot,
  rows - 1, 16 offsets (one per horizontal shift) to pre-shifted two-plane data; drawn
  pixels take colours 4-7.

### Enemies: data, not code

* Object records also carry a **hit routine at `$0A`**; `$615A` jumps to it with the
  damage in D0.
* The main program exposes its routines to the level modules through a jump table at
  `$E1E` onwards (`$E1E` standard enemy update, `$E24` draw, `$E2A` / `$E30` hit routines,
  `$E36` "stay on the first part", `$E3C` / `$E42` animation loop / end, `$E66` allocate
  object, `$E72` start a wave, `$EC6` damage player, `$EDE` hit object, `$EE4` box
  overlap, ...).
* **Triggers** (`$3DC2`): two tables of 14-byte entries, scanned whole every tick. An
  entry fires when the scroll position passes it for the first time (`$CD2` remembers
  the lowest position seen, so scrolling back never repeats a wave). Words: scroll
  position, type, count, flight-path number (from 1), spacing, fire rate, speed.
  Level 1 has 113 wave entries (types 0-10) and 51 fixed-creature entries (types 0-4).
* **Wave definitions**: the level's hook indexes a table of stubs
  `lea <definition>,a2 / jmp $E72.w`. A definition is 24 bytes per part, parts follow
  each other until a zero word: object type, score, update / draw / hit routine, pointer
  to the animation table, a word, the "big" byte (`$35`) and the "has parts" byte
  (`$34`). Type 0 uses a definition in the main program (`$3ADA`): a capsule that holds
  the power-up named by the entry's speed word.
* **Spawner** (`$3B18`): creates `count` objects in list `$B4C`. Spacing below 100 puts
  them one behind the other (each starts that many path steps later); 100 + n puts them
  side by side, n pixels apart. Hit points come from `$424` (small) or `$426` (big),
  which the level's init code sets to the round counter `$E18` times a constant
  (level 1: 1 and 2).
* **Animation tables**: entries of frame pointer + ticks, closed by a zero long and a
  routine: `$34EA` restarts at the pointer that follows, `$34FA` retires the object. A
  tick count of 0 holds the frame for ever (`$34C2`).
* **Flight paths** (`$9ACA`): word scripts, pointer table at header `$30`. Each tick an
  object takes `speed` steps. Commands: `0` end (the object leaves); `2` curve - start
  angle, turn per step in 1/256, change of turn per step, number of steps; `4` wait n
  steps; `6` jump to one of eight offsets at random; `8` jump; `$A` start position x, y
  (read by the spawner). One step moves one pixel: x += cos, y += sin from the table at
  `$9C80` (amplitude 64, 256 steps per turn, angle `$40` = straight down). Positions are
  16.16 screen coordinates. Checked by tracing all 87 level 1 paths: every one that
  ends does so off screen, and they draw as smooth loops and arcs.
* **Shooting** (`$9A48`): the fire-rate byte is added to an accumulator every tick, each
  overflow is a bullet (`$39FE`, routine `$4180`, sprite from header `$28`): rates of
  100 + n aim at the ship in one of eight directions (`$39A4`), plain n picks a direction
  at random. Bullets fly at 6 pixels a tick, drift with the scroll, cost 4 energy.
* **Hits**: `$6240` (one part) flashes the object, subtracts the damage from its hit
  points and at zero spawns an explosion (`$3A5E`, small `$2EFE` or big `$2F2A`) at the
  centre of the sprite, adds the score and retires it; `$6160` does the same for every
  part of a multi-part object, with the hit points kept on the first part. A shot does
  `$7AF4` (1) + the gun's power level. When every object of a wave has been destroyed a
  bonus bubble appears (table `$43C`) - not ported yet.
* **Ship against enemies** (`$6734`, `$38C4`, `$28B8`): the ship's box against each
  enemy's box (the four words in front of a sprite frame, placed by `$3D58`). Touching
  costs 8 energy, 16 for a big enemy, out of `$27` (39), and hits the enemy with `$7F`.
* Not decoded yet: level routines used by a few wave types (level 3 types 3 and 4,
  level 5 type 7).

### Capsules, things to collect, weapons

* A capsule (wave type 0) opens on any hit (`$3EEC`): it is replaced by a pick-up whose
  object type and animation come from the 19-entry table at `$3F96`, indexed by the
  speed word of the capsule's wave entry.
* The pick-up (`$4EA0`) heads for the middle of the screen (160, 100) at 2 pixels a
  tick, re-aiming every 8 ticks; within 20 pixels of it, it circles for 34 ticks, then
  drops off the bottom. Touching it with the ship collects it.
* Effects, by index (table `$5040`): 0 speed-up (`$C9E`, at most 2); 2 / 3 energy +20 /
  +40; 4 rear shot (`$5A3C`, weapon `$44`, one shot straight back per press, or one
  level more if already fitted); 6 one level more for the weakest weapon that is not at
  its top level (`$5126`); 18 zapper - everything in the enemy list is hit with `$7F`
  (`$5190`); 7 side launcher (below). The other levels use 3, 5, 13 and 16 as well.
  Level 1's seven capsules hold, in the order they are met: speed-up, speed-up, power,
  rear shot, zapper (scroll 2176), energy +20 (1216), side launcher (512).
* **Side launcher** (`$5C70`): weapon `$34`, update `$4902`, in the next free of four
  places beside the ship (`$2BBC`; offsets at `$2BD0`: -26,16 then 26,16 then -44,24
  then 44,24). A second object (`$44E8`, animation `$30DE`) draws its flame at the same
  place. A press of fire while the pod shows its frame at rest starts the launch
  frames (`$2FE2`, one tick each); on the second one a missile (`$4E50`, animation
  `$307E`, two ticks a frame) leaves from 11 lines above the pod. The missile climbs
  10 lines a tick, is tested with the box of its frame against the enemy list
  (`$38C4`) and does 2 damage (`$7AEE`). Unlike a shot, which retires itself when it
  hits (`$60F0`), a missile is not used up: it damages one thing a tick for as long as
  it is over it and flies on. Only a hit routine that destroys the shot (`$6210`) stops
  it.
* When play resumes after a lost life the weapons are fitted again from the list saved
  at the restart point (`$755E`), so anything collected after that point is lost.
* Weapons are objects in seven slots at `$C66` (six bytes each: type, object): slot 0
  the nose, slots 1-4 the places at the sides (filled in order), slot 5 the rear,
  slot 6 one more. The standard gun, the double shot, the rear shot and the side shot
  have levels 0-2 (`$42`, top level in `$32`). A plain shot's damage is its weapon's
  level + 1 and its picture comes from the table at `$2FB2`: three each for left,
  forward (`$2FBE`), right (`$2FCA`) and back (`$2FD6`).
* **Rear shot** (item 8, `$5E18`, slot 5): velocity (0, 9) from (0, 18); the gun at
  the tail is drawn with the animation at `$302A` (rest and four frames after a shot).
* **Side shot** (item 10, `$5DE8`, slot 6): (-9, 0) from (-2, -3) and (9, 0) from
  (2, -3). It and the rear shot exclude each other: fitting one takes the other off.
* **Missile launcher** (item 17, `$49C8`, a side place, one level): pod animation
  `$348C` (rest and six frames). One tick after a press it lets go two plain shots
  (animation `$3108`, two frames) from (-3, -16) and (5, -16) of the pod, 9 lines a
  tick, damage 1.
* **Fire period** (`$C62`): what the count for held fire starts from. Fitting the
  forward shot, double shot, side shot or flamer sets it to 8; the bomb sets it to 12
  and the homing missiles to 30 - so with those the ship's guns fire less often too.
* **Bomb** (item 21, `$555E` fits it in slot 6 in place of what is there; weapon
  `$5E5A`, object `$4B12`, pictures `$2DAE`): on a volley, if none is in flight and 16
  ticks have passed since the last, one starts 12 lines above the ship. It rises 6
  lines a tick for (its y / 16) + 4 ticks, waits 3 more, then leaves four big blasts
  (`$4A98`, at random within 20) and calls `$3908` with the box 32 around it and 8
  damage (`$7AFA`). The object is already marked as spent when it does, and `$3908`
  stops after a hit once its caller is spent - so the bomb hurts the first thing in
  the list that it reaches, not everything.
* **`$3908`**, the area hit: every object of the enemy list whose box touches the
  area is hit; it stops early when the caller is spent or while something to collect
  is on the screen (`$CA4`); with the list done, the level's own routine (`$4F00C`)
  may name one more target.
* **Homing missiles** (item 23, `$55FC`: rear slot if free, else slot 6, replacing
  what is in slot 6 if both are taken - the shop only sells them with one of the two
  free; weapon `$5F0C`, object `$4210`): on a volley, if none is in flight and 19
  ticks have passed, four leave the ship in directions 7, 5, 3 and 1 (0 = up,
  clockwise; steps at `$4340`/`$4330`: 5 straight, 4 and 4 diagonally). Each flies 5
  ticks, hangs for 8, then takes a target (`$2C68`: one of the objects of the enemy
  list `$B4C` whose box is on screen, at random - the arena worms' parts and the end
  creature's arm are objects of that list too) and every third tick turns one eighth
  towards the top left of its box (`$39A4`). It is a point
  (`$3950`), does 1 damage (`$7AEA`) and is used up; off the screen it is dropped;
  with nothing to go after it bursts. Pictures: for each direction one for the first
  ten ticks, then two in turn (`$3102` + 30 x direction).
* **Mine layer** (items 9 and 13, `$58E2`/`$598E`: rear slot, in place of what is
  there; with one fitted already the level goes up, top level 1; object `$4BAC`,
  pictures `$30A2` / `$30C0`): at rest it sits 25 lines behind the ship. Held fire
  sends it up 12 lines a tick until it is within 16 of the top; from then on the
  stick moves it 8 a tick and it lays a mine - a copy of itself - whenever it is 32
  from the last one in x or y, ten at most (`$43A`), the nth with a fuse of 4n ticks.
  With fire let go it comes back at up to 8 a tick each way, and the fuses run: three
  blasts and an area hit, 16 around and 4 damage at level 0, 24 around and 6 at
  level 1. Item 13 is the layer at level 1 with bigger pictures.
* Not ported yet, as far as they are decoded: flamer (item 20, `$4402`: two flame
  objects a tick while fire is held, `$5FF2`, up 12 a tick with a random drift);
  dive (16, `$CA0` += 3); shades (25, `$C90`). Ported since: the drone, the laser and
  super Nashwan
  power (6, `$CA2` = 170 ticks, `$5240`): it puts the weapons' table (`$C66`, 21
  words) and object list aside, clears them and fits two cannons, two lasers, a drone,
  the side shot and the double shot, the last four at level 2; when `$CA2` has run
  down (`$6C16`, with a bar drawn by `$6B94`) `$6C68` removes them and puts the old
  ones back. A lost life ends it (`$7512`).
* **Laser** (item 18, weapon `$20`, fitted by `$5BC2` in the next free place beside the
  ship, levels 0-2, update `$47A8`): a pod of eight pictures in turn (`$2DDE`). At fire
  (the repeating one, `$A6A`), if its count `$5E` has run out, it sounds `$18`, starts a
  bolt (`$4848`, drawn by `$6CBA`) and waits six ticks. The bolt belongs to its pod for
  three ticks while it grows (`$28` = 0, `$20`, `$40`), then flies up 32 a tick until
  it is above the screen. Every tick everything in a band 32 high and 8, 12 or 16
  wide (by level) takes its level + 1 times 3 (`$7AF8`) through the area hit `$3908`;
  the band goes up 32 a tick from the pod. It is drawn as a striped beam (`$6E22`:
  colours 5, 6, 8, 7, 7, 8, 6, 5 across at level 0) with a cap at each end (`$6CA2`,
  `$6CAE`).
* **Drone** (item 19, weapon `$2C`, fitted by `$579C` at the rear, levels 0-2, update
  `$454A`, four pictures `$2D8A`): it rides where the electro ball rests (25 lines below `$46C`)
  and never leaves. While fire is held it lets go a ring of small shots every sixth
  tick (`$28` counts down from 6): four at level 0, eight at level 1, twelve at level
  2 (lists at `$45D4`, `$45F6`, `$4638` through `$45C8`: for each shot where it starts
  from the drone and how far it goes a tick - 6 or 8 along the axes, 6 or 7/4 on the
  diagonals). The shots are not objects: a table of 80 at `$3CF5C` (x, y, step x, step
  y; x negative = free; cleared at `$746E` and `$754A`). `$6A1C` moves them each tick,
  frees one that leaves 0-315 x 0-187, lets the creature at its place (`$3950`) have
  `$7AF2` (1) and frees it, or else draws it straight into the screen as a dot three
  pixels square, its corners in colour 5 and the rest in colour 7.
* **Electro ball** (item 11, weapon `$4C`, `$584A`, `$469A`; at the rear instead of
  what is there, one level): nine pictures in turn (`$31F2`). It rides 25 lines below
  where the ship was four ticks ago (`$46C`: the last four of the ship's places
  before its move, `$4E4`, shifted along every tick at `$68D8`; the mine layer and
  the drone rest there too). With fire held it is let go: each tick it moves four
  times as far as the ship did (`$3923C` - `$4E4`), kept inside 0-319 and 0-191, and
  the first creature whose box touches its own (`$38C4`: the enemy list, then the
  level's own) takes 4 (`$7AEC`, through `$615A`) with effect `$12`. With fire let go
  it comes back, 8 a tick at most each way, and is at rest again when it arrives.
* What a weapon may be bought over (`$11024`): a nose weapon replaces the forward
  shot or raises the same weapon; a side weapon needs a free place; the rear and
  slot 6 take a weapon when empty, or the same weapon below its top level. `$5D76`
  puts the forward shot back when the nose is empty (on leaving the shop).
* **Credit bubbles**: each wave is registered in an 8-entry table (`$43C`) with its
  object count. Destroying an object counts it down (`$628E`); the last one leaves a
  bubble - the same pick-up object - worth 50 credits, or 100 for a wave of big
  enemies. A wave that lets one object fly off is struck from the table. Credits are
  `$C9A`.
* A restart point also records the credits and each weapon slot's level (`$3D96`); they
  are put back when play resumes there (`$755E`, `$75D8`).

### Level 1's own routine, and the shop

* Hook `$24` of level 1 (`$4FA06`) runs every tick. While the scroll is between `$A40`
  and `$D10` the back limit is kept at `$D10` at least, so the ship can fly back through
  that whole stretch - an arena, guarded by worms (below).
* When the ship passes `$A80` in the level, the hook sets `$A6C` and moves the scroll to
  `$9C0`. `$A6C` makes the main loop (`$7CF8`) open the shop (`$10520`, below) after
  topping the credits up to a least amount (header `$3E` mid-level, `$3C` + 400 at the
  end of the level). The same word is the dearest price that shop sells at (`$9FA`).
* After the last life (`$7C7C`) the original shows its game-over and continue screens
  (three continues, `$CF0`); not decoded.

### The shop (`$10520`)

* **Screen**: twenty monitors, 41 pixels apart from (4, 4), each 32 x 28 inside
  (table `$120F2`, 16 bytes each: +0 state, +2 x, +4 y, +6 item, +8 its list of frames,
  +`$C` the ship's weapon object when selling). Right of them the shopkeeper's window
  (x 215-310, y 9-104) behind two doors, and the window he talks in (y 114-181) behind
  a shutter. Below: EXIT at (4, 168), SELL or BUY at (45, 168), the cash in seven
  digits at (136, 172). Palette `$1FB72`. Every frame draws monitors (`$11FDC`),
  shopkeeper and doors (`$11D12`) again and waits three blanks (`$28D4`).
* **Monitors**: state -9 = cover down, up to 0 the cover goes up in nine frames
  (`$120C6`: 28, 25 .. 4 rows) over interference (`$12232`: a random word a row in
  colour 7); above 2 the item's frames run, one a frame, centred at (16, 14); each
  monitor with an item flickers to interference for two frames every 20-275 frames
  (`$11FA8`); one without shows interference all the time.
* **Shopkeeper**: head `$1A862`, four mouths `$1B5F2` (one at random each frame while
  he talks, `$4F0`), seven little animations in his window (`$124A4`), eyelids and
  eyebrows (`$11EA4`: shut until he is woken, a blink or raised brows once in 64
  frames, a wink while he gives advice, one brow up while he works out a price), a
  hand (`$11B74`, clipped at line 104) that snaps its fingers to wake him (`$11BB6`)
  and strokes his chin when asked what he will pay (`$11380`). Doors `$4EC` (48 =
  shut) and shutter `$4EE` (68) move 4 a frame (`$109A6`, `$109F4`).
* **Text** (`$122D0`): 4 x 8 font at `$1F412`, a character every 4 pixels from x 220,
  lines 7 apart from y 118, ORed in, two characters a frame; a word that would pass
  column 75 starts a new line; `$0D` is a new line. Numbers a digit a frame (`$1234E`).
* **Stick** (`$11646`): moves a mark under the monitors (row 4 = the buttons), one
  place and then four frames' rest; fire on a monitor asks about it, fire on the same
  monitor again or on SELL / BUY does the deal, EXIT ends the phase.
* **Selling** (`$1122E`, first): the monitors show the ship's weapons (`$111E2`: the
  list at `$AEA`, without objects of type `$94`, the standard gun). He pays (price +
  2000 x the weapon's level) / 2 (`$1147E`) and the weapon is taken off (`$6474`).
* **Buying** (`$10C88`): items 2-25 (names `$10EAC`, prices `$10F7C`, pictures
  `$10F10`, what they do `$10E2E`), nineteen to a page and a "more" sign (`$10B18`).
  An item dearer than `$9FA` or than the cash shows the out-of-stock sign and cannot
  be had; after each deal the list is gone through again (`$10C28`). Before he takes
  the cash - a hundred a frame - `$11024` checks that the ship has room: speed-up
  below 2, energy below 39, autofire not at 3, a weapon below its top level for the
  power-up, an empty place or the same weapon below its top level for a weapon, lives
  below 9, and so on. Most of what they do is what the capsules' contents do
  (`$5040`); also advice (`$10FE0`: two texts for each of the level's shops, set up
  by the level at `$CF2` and `$CFE`, then "HAVEN'T YOU HAD ENOUGH ADVICE ?"), an extra
  life, protection (`$D99`: what hurts the ship costs half, `$65AA`, until the next
  shop), super Nashwan power (`$CA2` = 170 ticks), dive (`$CA0`), shades (`$C90`).
* **Level 5**: half price (`$10B2A`) and "WELCOME TO COLIN'S BARGAIN BASEMENT". After
  level 5 (`$1178C`, set at `$7D5C`) there is nothing to buy: he says goodbye
  (`$10792`), the shop closes and the screen goes dark but for a spot in the middle
  (`$108C4`, 150 frames) - "DON'T FORGET TO TURN OFF YOUR SET...".
* **Fire in the game** (`$6C40`), found with autofire: while fire is held, `$C60`
  goes down by `$C64` (1; autofire adds 1, up to 4) each tick, and when it runs out
  it is set up by `$C62` (8 for the standard gun) and the gun fires again. A lost life
  sets `$C64` back to 1 (`$7C5C`).

### Level 1's arena worms (the first-half guardian)

* An emitter (`$5002C`) runs while the scroll is in the arena. It keeps five slots
  (`$D9C..$DA0`) and, when one is free, starts a worm (`$50050`) from one of sixteen
  holes in the scenery, picked at random. The hole table (`$4FF6C`) gives each hole a
  place, the map cell it sits in, the cell to wake when the worm has gone, and a flight
  path of its own, written in the same commands as the wave paths.
* The sixteen cells (table `$4FAA2`: map offset and four tile words) are animated holes:
  a counter per cell (`$D3C`) steps the cell through its pictures every 20 ticks.
* A worm is an unseen leader (type `$10C`, update `$503B4`) and eleven parts from the
  list at `$4FEE6`: a head (type `$114`, 250 points, hit `$4FE46`) and ten body parts
  (type `$110`, 50 points, hit `$4FE2E`), each with one hit point. The leader follows
  the hole's path at the speed in level word `$62` (4) and moves with the scroll. Every
  tick each part (`$502C2`) takes the place and heading that the one ahead of it had
  the tick before, so the body trails the head along the same line; pictures come from
  two eight-direction tables (`$50374` head, `$50394` body).
* A part with nothing left ahead of it retires, one per tick, so a worm whose leader has
  finished its path runs into the end and is gone; the last one wakes the hole's cell.
  A part that is shot turns into flying debris (`$5025A`), and the parts behind it close
  up. Touching a part costs the ship energy like any enemy.
* Objects of types `$B8`/`$BC` bracket each worm in the list; they are bookkeeping only.

### Level 1's end creature

* Made when the level starts (`$508A8`): object type `$50`, update `$505AA`, draw
  `$5081A`, hit `$503DA`, top at level line `$10`, energy from level word `$58` (30).
  The level's start routine is not run again after a lost life (`$7586`), so the
  creature keeps its state.
* **Picture** (`$5081A`, while the scroll is below `$280`): a block of 6 x 7 map-format
  tile words from the table at `$509EE`, drawn at x 112 by the tile routine `$21AC`,
  and one of four frames (`$50866`) at (152, top + 66). `$D71` picks the frame; it gains
  30 minus the creature's energy every tick, so the spot beats faster as it weakens.
  Every four ticks two rows of four words in the table are swapped for one of three
  pictures (`$50A42`, `$50A52`, `$50A62`, in the order 0 1 2 1).
* **Waking** (`$505AA`): nothing happens until the scroll reaches `$1C0`. Then, once, an
  arm of eight objects is made (types `$FC`, the last `$100`; update `$50478`, hit
  `$6210`, frame `$5405A`), flag `$DA1` is set, and from then on the back limit is kept
  at `$1C0` at least.
* **Fight**: starts when the scroll reaches `$30`; before that the creature has no box.
  Counter `$28` runs 1..99 while word `$54` grows to 11, then -40..-1 while it shrinks
  to 0. The creature moves one line a tick: still for 171 ticks, down for 51, still for
  61, up for 51 (`$2E`, `$30`). Its box is x 128..200, top + 4..top + 84.
* **Arm** (`$50478`): each part takes the place, heading, turn and turn change of the one
  before it and then goes on `$54` lines along that curve through the ordinary path
  code (`$9AEC`); the first starts at (160, top + 96) with the heading, turn and turn
  change the creature worked out from the tick count `$CDC` the tick before (`$2C`: 32
  to 95 and back; `$4E`, `$52`). So the arm grows out of the mouth, sways and is drawn
  back in. With `$54` at 0 the parts have no box. The last part faces the ship (frames
  at `$5058A`) and, with the arm fully out, adds 15 to a byte every tick; on overflow
  it fires at the ship at speed 4 (animation `$4F4B0`). The parts cannot be hurt: their
  hit routine only destroys the shot.
* **Hits** (`$503DA`): a shot that meets the box is used up, but it only counts if it
  also meets x 152..167, top + 68..top + 82. Ramming and the zapper do not hurt it.
  A hit that counts swaps the draw routine for one tick to `$50876`, which draws the
  whole block through `$2504` instead of `$21AC` and leaves the weak spot's frame out.
  `$2504` writes every pixel of every tile with bitplanes 0-2 set and plane 3 clear:
  the creature shows as a flat shape in colour 7 (`#ffdaff` in level 1). A shot that
  only meets the box leaves no mark at all. There is no impact sprite.
* **End**: at energy 0 the whole enemy list is dropped (`$F14`), nine small and nine
  big credit bubbles appear at random places (`$E7E` -> `$2996`; `$CA4` counts them),
  twenty explosions go off across the screen (`$E84` -> `$4A98`) and `$A07` is set.
  When the last bubble has been collected or has dropped away, `$A6C` is set (`$4EE6`):
  the main loop opens the shop, with at least level word `$3C` + 400 in cash, and then
  loads the next level (`$7DCE`), keeping score, lives, cash and weapons.

### Fixed creatures and restart points

* The second trigger table (header `$14`, scanned by `$3E00` with its own mark `$CD4`)
  places things at a spot in the level. Entry words: scroll position, type, 0, a
  parameter, x, y in the level (both 8 more than the top-left corner), side (0 = on the
  left wall, 1 = on the right). The level's hook `$18` dispatches on the type.
* **Type 0** in every level is the main program's `$3D86`: a **restart point**. It
  stores the entry's x and scroll position (`$CE2`, `$CE6`). Level 1 has eight.
* Every other type is code in the level module. `$3CCC` / `$3D0E` creates the object and
  works out its map cell (`$46`). Level 1's four types:
  * Types 1-3 are growths **drawn as 2 x 2 map tiles** (their draw routine does nothing).
    Each tick the update routine (`$4F7A2`, `$4F4CE`, `$4F602`) sets the collision box
    from the level position, writes the tile words of the current animation frame into
    the map, and adds a fire rate to an accumulator; an overflow fires one bullet
    sideways (direction 2 from the left wall, 6 from the right). Type 3 only animates
    when the overflow starts a run of 40 steps, and fires at step 24. Its tables are
    read through constants at `$4F040`-`$4F062` (rates, bullet picture numbers into the
    pointer table at `$67BD2`, bullet speeds, hit points).
  * The hit routine `$63A8` subtracts the damage; at zero it adds the score, starts a
    big explosion in the middle of the block and writes the "wrecked" tiles.
  * Type 4 (`$4FCE4`, update `$4F8DC`) is a sprite that slides up and down the wall over
    the distance given by the entry's parameter. When it is level with the ship (within
    10 below, 30 above) it fires three bullets in a spread, one time in five ticks on
    average, changes its animation and leaves the list of things that can be hit.
  * An object is dropped once it is `$D0` pixels below the back limit.
* Levels 2-5 have their own routines for these types; only their restart points are
  exported.

### Start, death and restart

* Level start (`$7708`): scroll `$1200`, both trigger marks `$7FEE` (so entries at or
  beyond the start are placed on the first tick), ship at (160, 176) (`$72CA`), energy
  `$27`, three lives (`$CCA`).
* Death (`$6536`, from energy reaching zero or from being crushed): the ship plays the
  explosion animation `$2F50` with collisions off (`$430`, `$D9A`); shots in flight are
  dropped.
* Then (`$7C58`): one life less, energy full, and unless that was the last life
  `$7586` resumes at the restart point: ship at (`$CE2`, 176), scroll and back limit at
  `$CE6`, wave mark one above it, fixed-creature mark 192 above it (so the fixed
  creatures in view are placed again), all moving objects removed.
* After every resume the player sees "GET READY PLAYER 1" and has to press fire
  (`$7622`, the end of `$7586`).
* After the last life (`$7C7C`): a place in the high-score table if the score earns one,
  then, if a credit is left, the offer to continue; taking it (`$7C94`) gives three
  lives and a score of 0 and resumes at the restart point. Otherwise "GAME OVER" and
  back to the title. All of these screens are in the next section.

### The front end: title, select, messages, high scores, continue

The main program's outer loop (`$798A`) is: title sequence `$82D2`, select menu `$8CAA`,
fetch level 1 (`$8FDE`), "GET READY PLAYER 1", play (`$7A58`). (The four company logos,
the title picture and the sampled music before all this are the separate intro program
of section 4.)

* **Display.** Every screen is drawn from nothing each frame: clear (`$7F96`), draw,
  stars (`$85B4`), show (`$28D4`). `$28D4` waits until `$410` vertical blanks have
  passed since the last frame was shown - 3 at 50 Hz - so the cadence does not depend
  on how long the drawing took. The palette is the one at `$86FA`.
* **Fonts and logo.** Big font: 41 glyphs of 16 x 22 pixels, four planes, at `$9DC0`
  (176 bytes each), in the order of the string at `$871A`
  (`A-Z . : > < 0-9 +`). Small font: 38 glyphs of 16 x 16 at `$B9F0` (128 bytes each),
  order at `$8744` (`A-Z . : 0-9`). The "XENON 2 MEGABLAST" logo is a 208 x 54 picture
  at `$CCF0`. A line of big text is always 20 characters, centred by its own spaces.
* **Scaling.** One table of 17 words at `$876C` serves every zoom: for a scale of s
  sixteenths, the word has s bits set, and of every 16 rows and every 16 columns the
  ones whose bit is set (bit 15 first) are kept and packed together. Text (`$803A`):
  character i starts at x = 160 - 10s + i s, the line's top is at `line - s/2`; at 16
  and above `$7FF2` draws it unscaled with its top at `line - 8`. Logo (`$8152`): top
  left corner at (160 - 7s, 100 - 5s), which at 16 is its resting place (48, 20), where
  `$7F44` copies it unscaled.
* **Stars** (`$85B4`): 48 of them, each a signed x, y and a distance z. Every frame z
  drops by `$200`; the star is drawn at (16x/z + 160, 16y/z + 100) if that pixel is
  empty, in a colour picked by bits 10-12 of z from `$867C` (7, 7, 8, 8, 6, 5, 4, 9: near
  is bright). A star nearer than `$201` or off the screen gets a new random x and y and
  z = `$1FFF`.
* **Title** (`$82D2`). 34 frames of stars; the logo zooms in through scales 1-15
  (`$8242`); then the six pairs of credit lines at `$878E` (heading, name). Each pair
  runs through the three parts of the table at `$83D4` (-1 ends a part): the heading
  zooms in at line 120 (1-16, then 16 four times); it stays while the name goes 1-16,
  16 twelve times, 17, 16-1 and five frames of nothing at line 150; the heading zooms
  out (15-1, eight frames of nothing). After the last pair the logo zooms out
  (`$829C`), the high scores are shown (`$89FC`: heading in, 85 frames, heading out),
  the logo zooms in again and it all repeats. Fire ends it at any point; during a
  credit the logo zooms out first (`$86D0`).
* **Message presenter** (`$8530`: line, text, table of scales). One scale a frame; a
  line meant for `line` is drawn at `100 + (line - 100) s / 16`, so a heading grows out
  from the middle of the screen to its place. With the flag `$84C2` set it stops at the
  table's 17 until fire is pressed. `$84C4` wraps it for a line in the middle of the
  screen with the table at `$83FE` (in, hold, out): "GET READY PLAYER n" with the flag,
  "GAME OVER" without. Headings use `$8BEC` (1-16) to arrive at line 12 and `$8C0E`
  (16-0) to leave.
* **Select** (`$8CAA`): heading "SELECT", then "1 PLAYER GAME", "2 PLAYER GAME" and
  "MUSIC  ON"/"MUSIC OFF" at lines 60, 84, 108; the chosen line is the variant with
  `>` and `<` round it. Up and down move (each needs a new push of the stick: `$A00`
  is cleared after a move), fire on the music line flips `$9FC`, fire on the others
  sets the number of players (`$422`) and leaves. It also sets the credits (`$CF0`) to
  3 and shows them ("CREDITS n", small font, at (176, 184): `$8F4A`).
* **Fire** is a latch (`$A01`), set by the joystick packet handler (`$104A`) when the
  button goes down and cleared by whoever acts on it.
* **Loading** (`$8FDE`). If the level wanted is not the one in memory: "LOADING LEVEL n"
  arrives as a heading, the level is read and unpacked, the heading leaves. So a second
  game on level 1 shows nothing.
* **High scores** (`$8966`: ten rows of 15 characters, `" 1. 0000000 :::"`; the scores
  as longs at `$893E`). `$8A36`: a score above the tenth is moved up to its place (digits
  and name move, the place numbers stay), then three letters are chosen: left and right
  step through the small font, once at once and again every four frames while held; fire
  takes a letter, and the next starts from it.
* **Continue** (`$8E7C`): "CONTINUE GAME" at line 80, a count from 9 to 0 at line 120
  (one step every 8 frames, 79 frames in all) and the credits. Fire in time continues.
  Finishing level 5 adds a credit (`$7DF0`).
* **After a level** (`$7E58`, when the shop is done): the level number goes up; after 5
  it is 1 again and the round counter `$E18` goes up. The level is fetched (`$8FDE`,
  with its "LOADING" line if it is not in memory - the main program keeps a clean copy
  of each level module it has read and plays on a copy of that), the weapons are
  fitted again (`$755E`) and play resumes through `$76B0`, so "GET READY PLAYER 1"
  comes next.
* Two players take turns (`$428` is whose turn, `$A03`/`$A04` who is still in the
  game). At the start (`$741E`) the second player's state is set up like the first's
  and `$765A` exchanges the two; each has a copy of the level's changing data of his
  own (`$73EA`). After a lost life `$7D72` passes the turn if the menu chose two
  players. Not decoded further than that; the port keeps for each player what he
  restarts with and enters his level afresh when the turn is his.

### Collision

* **Ship against the background** (`$387C`, called from the player handler `$6734`):
  the ship's silhouette is a 25-row, 32-pixel-wide bit mask kept in 16 pre-shifted
  copies (pointer table at `$3515C`), positioned 14 pixels up and left of the ship
  position. `$3582` builds the matching strip of background solidity from the three map
  cells per row under it: an empty cell is free, an opaque tile is solid everywhere, a
  masked tile is solid wherever its mask is clear. The two are ANDed; any set bit is a
  hit. So walls, and the plants drawn as masked tiles on them, block the ship with pixel
  accuracy.
* **Ship or shot against objects** (`$38C4` box, `$3950` point): every object in list
  `$B4C` carries a bounding box in words `$36`-`$3C` (x1, y1, x2, y2); `$28B8` tests two
  boxes for overlap. If no object is hit, control passes to the level module's hook at
  `$4F00C` (`test_bg_hit` in the left-over source); in level 1 that hook just returns
  "no hit". Objects of type `$B8` are containers whose children hang off `$5A`.
* **What a hit looks like**: nothing is spawned where a shot lands. The ordinary hit
  routine (`$6240`) swaps the object's draw routine for one tick to `$1594`, which draws
  the object's mask with bitplanes 0-2 set and plane 3 clear - its shape in colour 7 -
  and puts the usual routine (`$10A2`) back. Level 1's end creature does the same with
  its tile block (`$2504`). Only an object that runs out of energy gets an explosion.

## 8. Not done yet

* What each object handler does: the weapons the shop sells that are not ported (below), the other levels' own creatures.
* The intro program's sequence (how its logos and picture are timed), two-player turns.
* The rest of the object record and the per-object animation tables.
* The remaining level-header fields and hook routines.
* Code reached only through jump tables (the disassembler follows direct branches only).
* Converting the YM2149 tune to a portable format (needs the driver run frame by frame).
* Any run-time verification in an emulator.
