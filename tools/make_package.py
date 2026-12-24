#!/usr/bin/env python3
"""Pack the game from its start to the end of level 1 for someone who has the machine.

    build/xenon2-level1-test-<version>.zip      (<version>: git describe - a tag, or the commit)
        README.txt          how to put it on the card, start it, play it, and what to report
        sdcard/             what goes in the top folder of the SD card:
            xenon2.pgz      the program, built to stop after level 1
            x2intro.bin  x2front.bin  x2game.bin  x2lev1.bin  x2shop.bin
            probe.pgz       a small check of the card, for when the game does not start

Run by "make package" after oscar64 has compiled the program with X2_LAST_LEVEL=1 into
the package's build folder.  The zip holds the original's pictures and texts: it is for
the tester, not for publishing.
"""
import argparse
import datetime
import os
import shutil
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from x2 import layout  # noqa: E402

LEVEL = 1
README = """\
XENON 2 MEGABLAST for the Foenix F256 - test build, start to the end of level 1
Build {commit}{dirty}, {date}

This is a private test copy.  It contains the original game's pictures and texts,
so please do not pass it on or post it anywhere.

It has only ever run in an emulator (Foenijs).  This is its first time on a real
machine, so anything you see is useful - including "it did nothing".


WHAT YOU NEED

  An F256K, F256K2, F256 Jr or Jr2 with an SD card (FAT32).  No cartridge needed.
  One build serves all four; it uses 512 KB of memory.


PUT IT ON THE CARD

  Copy the {count} files in the "sdcard" folder to the TOP folder of the SD card
  (not into a subfolder; the names must stay as they are):

{files}

START IT

  At the BASIC prompt type

      /- xenon2.pgz

  and press Return.  (If your machine has a file manager, starting xenon2.pgz
  from there is the same thing.)


KEYS

  Move    cursor keys, or W A S D
  Fire    space
  Leave   hold RUN STOP for a second
  A joystick in either port should also work (stick to move, button to fire),
  but that has never been tried - please say whether it does.


WHAT SHOULD HAPPEN

   1. The line "Xenon 2", then a pause while the first file loads.
   2. The intro: two screens of credits, a white flash with the title picture,
      then two logos that grow and shrink.  Space skips it.
   3. The title: the XENON 2 logo zooms in over moving stars, then credits and
      the high-score table take turns, and the tune plays.  Space goes on (the
      tune dies away).
   4. A menu: one player, two players, music.  Up and down move; space on
      ONE PLAYER or TWO PLAYERS starts, space on MUSIC turns the tune in the
      game on or off.  Two players take turns: a lost life passes the turn.
   5. "LOADING LEVEL 1", then "GET READY PLAYER 1".  Space starts the level.
   6. Level 1: the tune starts again, a little quieter, with sound effects
      over it.  The scenery scrolls
      down over a field of stars, creatures fly in waves, growths on the walls
      shoot.  A panel at the bottom shows energy, score, cash and lives.
      Shot capsules leave things to collect; a whole wave shot down leaves a
      credit bubble.
   7. Part of the way up: an open space where worms come out of holes in the
      walls.
   8. After that: the shop.  First he asks what you want to sell, then what you
      want to buy.  Move the mark with the keys; space on a monitor asks about
      it, space again does the deal.  EXIT (bottom left) ends the selling, and
      EXIT again leaves the shop.
   9. The second half of the level, then the creature at its end.  Only shots
      that reach the pulsing spot in its middle hurt it.
  10. When it is destroyed, bubbles to collect, the shop again, and then
      "END OF LEVEL 1".  Space goes back to the title.  This build stops there.

  Losing all three lives leads to the high scores and an offer to continue.

  Everything moves 15 times a second (the original: about 17).  Tell us if it
  feels slower than that, uneven, or if it stutters when a lot is on screen.


KNOWN GAPS - no need to report these

  * No music in the intro, and the shop's doors make no sound.  The tune's
    bass is an octave higher in places than on the Atari ST (the F256's PSG
    cannot go as low).
  * The shop says "THAT ITEM IS OUT OF STOCK" for a few items.


WHAT TO REPORT

  Which machine (K, K2, Jr, Jr2), and what the power-on screen says about its
  kernel or firmware version.  Then, for each numbered step above: did it happen,
  and did it look right?  In particular:

  * Does it start at all?  If the screen shows
        Xenon 2 cannot read <a file name>
    tell us the name.  If it resets or hangs, tell us what was on the screen.
  * How long do the dark pauses take - at the very start, before the title,
    before level 1, and going into and out of the shop?  (In the emulator:
    a few seconds each.)
  * Any wrong colours, flicker, torn or missing pictures, or sprites that
    vanish when the screen is busy.
  * Keys: do the cursor keys and W A S D both work, does holding space keep
    firing, does a key ever stick?
  * Does a screen that should wait for space ("GET READY", the title, the
    menu, "END OF LEVEL 1") ever go on by itself?
  * Does the ship stop at walls, and take damage from creatures and bullets?
  * The tune: is its beat even, or does it drag or hurry when a lot is on the
    screen?  Is the percussion short hits (right) or a long hiss?  Does a note
    ever hang during a dark pause?  On a Jr: is there sound at all?
  * The effects (shots, explosions, things collected, the menu's and the
    shop's clicks): are they there, in both ears, and not much louder or
    quieter than the tune?  Is the tune in both ears too?
  * A photo or a short phone video of anything odd is worth a lot.


IF IT DOES NOT START

  Run the small check that is also on the card:

      /- probe.pgz

  It tries to read xenon2.pgz from the card and prints what it found.  Send us
  what it shows.  (Its lines about a RAM cartridge do not matter here.)

Thank you!
"""


def git(*args):
    try:
        return subprocess.run(["git", *args], cwd=os.path.dirname(HERE), capture_output=True, text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--build", default="build", help="where levelN.raw.pgz and probe.pgz are")
    ap.add_argument("--package", default="build/package", help="where the program built for the package is")
    ap.add_argument("--assets", default="extracted/assets")
    a = ap.parse_args()
    for n in range(1, 6):                          # make_sd.py wants every level's tables beside the program
        shutil.copyfile(os.path.join(a.build, f"level{n}.raw.pgz"), os.path.join(a.package, f"level{n}.raw.pgz"))
    sd = os.path.join(a.package, "sd")
    subprocess.run([sys.executable, os.path.join(HERE, "make_sd.py"), "--assets", a.assets, "--build", a.package, "--out", sd],
                   check=True, stdout=subprocess.DEVNULL)
    names = ["xenon2.pgz", layout.FILE_INTRO, layout.FILE_FRONT, layout.FILE_GAME, layout.FILE_LEVEL % LEVEL, layout.FILE_SHOP]
    paths = [os.path.join(sd, n) for n in names] + [os.path.join(a.build, "probe.pgz")]
    commit = git("describe", "--tags", "--always") or "unknown"
    dirty = "+" if git("status", "--porcelain") else ""
    listing = "".join(f"      {os.path.basename(p):12} {os.path.getsize(p):7,} bytes\n" for p in paths)
    readme = README.format(commit=commit, dirty=dirty, date=datetime.date.today().isoformat(), count=len(paths), files=listing)
    top = f"xenon2-level{LEVEL}-test-{commit}{dirty and '-dirty'}"
    out = os.path.join(a.build, top + ".zip")
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(f"{top}/README.txt", readme.replace("\n", "\r\n"))
        for p in paths:
            z.write(p, f"{top}/sdcard/{os.path.basename(p)}")
    print(f"{out}: {os.path.getsize(out):,} bytes; {len(paths)} files for the card, {sum(os.path.getsize(p) for p in paths):,} bytes")


if __name__ == "__main__":
    main()
