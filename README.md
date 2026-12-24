# xenon-megablast2

Reverse engineering of the Atari ST release of *Xenon 2: Megablast* (The Bitmap Brothers /
The Assembly Line, Image Works 1989), with the aim of a C reimplementation for the Foenix
F256K and a Rust/Bevy version driven by the same extracted data.

## Status

| Area | State |
| --- | --- |
| Disk format, boot loader, Copylock protection | Done, removed statically (`tools/x2/copylock.py`) |
| Intro/loader program (`$40000`) | Decrypted and disassembled |
| Main game program (`$400`, 235 KB) | Decrypted; ~25 KB of code reached by the disassembler so far, not yet annotated |
| Level modules 1-5 (LZHUF on disk 2) | Unpacked; maps, tiles, palettes and sprite frames decoded |
| Graphics extraction | Intro logos/title/font, level maps + tiles, sprite sheets (PNG) |
| Audio extraction | Intro samples to WAV; the in-game tune and the sound effects recorded from the original's own YM2149 driver, run under emulation, and converted to tracks for the F256's PSGs (`tools/x2/sound.py`) |
| Game logic | Decoded: player, shots, attack waves, flight paths, bullets, contact rules, level 1's fixed creatures, lives and restart points, capsules and pick-ups, credit bubbles. level 1's arena worms, side launcher and end creature; the main program's front end (title, menu, messages, high scores, continue); the intro program's sequence; the shop. the ship's weapon places with the forward, double, side and rear shots, cannon, missile launcher, mine layers, bomb and homing missiles. the electro ball, the drone, the laser and super Nashwan power. Not yet: the shop's other things (flamer, dive, shades; decoded in part), the other levels' own creatures and end creatures |
| Asset export | F256K-ready tiles, maps, CLUTs and sprite cells, plus PNG/JSON for Bevy (`tools/export_assets.py`); packed for the SD card by `tools/make_sd.py` |
| F256K port | Level 1 with the player ship, wall collision, firing, attack waves, wall growths that shoot and can be destroyed, pick-ups, the arena worms, the end creature, lives and a status panel, behind the original's intro (publisher and developer credits, title picture, music logos) and front end: title sequence, select menu, "get ready", high scores, continue and game over, and with the shop half-way through a level and after it (it sells what the port's game has - speed-up, health, autofire, super Nashwan power, rear shot, side shot, electro ball, double shot, power-up, cannon, missile launcher, mine layers, bomb, homing missiles, advice, extra life, protection - and is out of stock of the rest) (`make test` checks the collision rules on all five levels and every frame of the intro and the front end against the original's way of drawing them, and the shop's deals and texts against the original's rules); `make f256k` builds the program and the files it loads from the SD card into `build/sd/` (oscar64 `f256k-support` + f256lib-oscar64): the intro, the front end, the common sprites, the shop and one file per level, so a finished level leads to the next; with the tune and the sound effects on the two PSGs; one player or two taking turns; runs in the Foenijs emulator; being tried on a real F256K2 since 24 December 2026 |
| Bevy version | Not started |

Details are in [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md); the port plan
is in [docs/PORT_PLAN.md](docs/PORT_PLAN.md).

## Extracting from your own disks

```sh
make venv        # .venv/ with pillow, capstone, unicorn and pyserial (requirements.txt)
make extract DISK1="Xenon 2 - Megablast (1989)(Image Works)(Disk 1 of 2)[!].zip" \
             DISK2="Xenon 2 - Megablast (1989)(Image Works)(Disk 2 of 2)[!].zip"
```

`make` runs the tools with `.venv/bin/python` once that exists (and with `python3`
where it does not, or where it was made for another machine); to run one by hand use
`.venv/bin/python tools/extract.py ...`.

Disk 1 has to be a dump of the original that still carries the Copylock key sector
(track 0, sector 6); the cracked images use different layouts. Output goes to
`extracted/` (`bin/`, `gfx/`, `audio/`, `lst/`, `MANIFEST.txt`). Then
`make assets` writes the target-ready assets to `extracted/assets/`.

## A test copy for the real machine

`make package` builds the game from its start to the end of level 1 as
`build/xenon2-level1-test-<version>.zip` (the tag, or the commit), with a note for the tester inside. It contains
the original's graphics and texts, so it is for a tester you trust, not for publishing.

The game finds its files in the folder it was started from, so it can live in `Applications/Xenon 2` on a card
used with [Forge](https://github.com/casibbald/f256k-forge). Hold RUN STOP for a second to leave it.

## Continuous integration and releases

Every push to `main` runs [.github/workflows/ci.yml](.github/workflows/ci.yml) on GitHub
Actions: it builds oscar64 from the pinned submodule, extracts the game from the disk
images and runs `make assets check test f256k package`.

The disk images are not here. CI reads them from a private companion repository
(`casibbald/xenon-megablast2-private`: `disks/disk1.zip`, `disks/disk2.zip`) through
deploy keys kept as the secrets `DISKS_READ_KEY` (read-only) and `RELEASE_WRITE_KEY`
(write, used on tags only). `scripts/ci-keys.sh` issues the keys and stores the
secrets, and reissues them when run again.

A tag `v*` publishes:

```sh
git tag v0.1.0 && git push origin v0.1.0
```

The release here has the source and a note. The playable package
(`xenon2-level1-test-<tag>.zip`) is committed to the private repository and released
there, because it contains the original's graphics, music and text and everything on
this repository - releases, workflow artifacts, logs - is public.

## What is and is not in this repository

The repository holds tools, notes and new code. The game's program code, graphics and
music are copyrighted (the music is Bomb the Bass's "Megablast"), so `extracted/` and
disk images are git-ignored and are regenerated locally from your own disks.

The toolchain and the reference repositories are git submodules under `third_party/`,
pinned to the commits in use: `make deps` fetches what building needs, `scripts/deps.sh all`
the rest as well.
