#!/usr/bin/env python3
"""Put together what goes on the SD card: the program and the files it loads.

    build/sd/xenon2.pgz    the program (started with "/- xenon2.pgz")
    build/sd/x2intro.bin   the intro's code, font, logos and title picture, loaded when the program starts
    build/sd/x2front.bin   fonts and logo of the front end, loaded after the intro
    build/sd/x2game.bin    the sprites every level uses, loaded with the first level
    build/sd/x2levN.bin    tiles, map, sprites and tables of level N
    build/sd/x2shop.bin    the shop: its code, its screen and what moves on it

Run by "make f256k" after oscar64 has compiled the program and each level's tables.
"""
import argparse
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from x2 import layout, pack  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--assets", default="extracted/assets")
    ap.add_argument("--build", default="build", help="where xenon2.pgz, xenon2.raw.pgz and levelN.raw.pgz are")
    ap.add_argument("--out", default="build/sd")
    a = ap.parse_args()
    layout.check()
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.build, "xenon2.raw.pgz"), "rb") as fh:
        program = fh.read()
    with open(os.path.join(a.build, "xenon2.raw.map")) as fh:
        linker_map = fh.read()
    files = {layout.FILE_INTRO: pack.intro(a.assets, program, linker_map), layout.FILE_FRONT: pack.front(a.assets),
             layout.FILE_GAME: pack.game(a.assets, program, linker_map), layout.FILE_SHOP: pack.shop(a.assets, program, linker_map)}
    for n in range(1, 6):
        with open(os.path.join(a.build, f"level{n}.raw.pgz"), "rb") as fh:
            files[layout.FILE_LEVEL % n] = pack.level(a.assets, n, fh.read())
    for name, data in files.items():
        with open(os.path.join(a.out, name), "wb") as fh:
            fh.write(data)
        spans = ", ".join(f"${addr:05X}+{len(d)}" for addr, d in pack.pieces_of(data))
        print(f"{name:12} {len(data):7} bytes: {spans}")
    shutil.copyfile(os.path.join(a.build, "xenon2.pgz"), os.path.join(a.out, "xenon2.pgz"))
    print(f"{'xenon2.pgz':12} {os.path.getsize(os.path.join(a.out, 'xenon2.pgz')):7} bytes")


if __name__ == "__main__":
    main()
