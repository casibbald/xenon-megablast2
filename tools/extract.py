#!/usr/bin/env python3
"""Unpack everything from your own Xenon 2 (Atari ST) disk images into ./extracted.

    python3 tools/extract.py --disk1 "Disk 1 [!].zip" --disk2 "Disk 2 [!].zip"

Disk 1 must be an image of the original (the Pasti .stx dump, or any dump that still has
the Copylock key sector).  Nothing written here belongs in git: the output is the game's
copyrighted code and data.
"""
import argparse
import hashlib
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from x2 import audio, copylock, gfx, images, lzhuf  # noqa: E402


def save(path, data):
    with open(path, "wb") as f:
        f.write(data)
    return f"{os.path.basename(path)}  {len(data)} bytes  md5 {hashlib.md5(data).hexdigest()}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--disk1", required=True)
    ap.add_argument("--disk2", required=True)
    ap.add_argument("--out", default="extracted")
    ap.add_argument("--no-listings", action="store_true", help="skip the 68000 disassembly listings")
    a = ap.parse_args()
    for sub in ("bin", "gfx", "audio", "lst"):
        os.makedirs(os.path.join(a.out, sub), exist_ok=True)
    log = []
    d1, d2 = images.load(a.disk1), images.load(a.disk2)
    if d2[2:6] != b"X2B ":
        sys.exit("disk 2 does not carry the 'X2B' boot-sector tag the game checks for")
    for s in images.protection_report(a.disk1):
        log.append(f"disk 1 protected sector: {s}")

    key, intro, entry = copylock.decrypt_intro(d1)
    log.append(f"Copylock key {key:08x}, intro entry ${entry:x}")
    main_img = copylock.decrypt_main(d1)
    log.append(save(f"{a.out}/bin/boot.bin", d1[:512]))
    log.append(save(f"{a.out}/bin/intro_40000.bin", intro))
    log.append(save(f"{a.out}/bin/main_00400.bin", main_img))

    levels = []
    for n, (off, packed, data) in enumerate(lzhuf.unpack_levels(lzhuf.level_stream(main_img, d2)), 1):
        levels.append(data)
        log.append(save(f"{a.out}/bin/level{n}_4f000.bin", data) + f"  (stream ${off:x}, packed {packed})")

    for name, img in gfx.intro_images(intro).items():
        img.save(f"{a.out}/gfx/intro_{name}.png")
    main_pal = gfx.palette_at(main_img, gfx.MAIN_PALETTE_ADDR - gfx.MAIN_BASE)
    frames = gfx.scan_sprites(main_img, gfx.MAIN_SPRITES_START - gfx.MAIN_BASE, audio.MUSIC_INIT - gfx.MAIN_BASE)
    gfx.sprite_sheet(frames, main_pal).save(f"{a.out}/gfx/main_sprites.png")
    log.append(f"main program: {len(frames)} sprite frames")
    for n, data in enumerate(levels, 1):
        lv = gfx.render_level(data)
        lv["map_image"].save(f"{a.out}/gfx/level{n}_map.png")
        lv["tile_sheet"].save(f"{a.out}/gfx/level{n}_tiles.png")
        frames = gfx.scan_sprites(data, 0x40)
        gfx.sprite_sheet(frames, lv["palette"]).save(f"{a.out}/gfx/level{n}_sprites.png")
        with open(f"{a.out}/bin/level{n}_map.bin", "wb") as f:
            for row in lv["rows"]:
                f.write(struct.pack(f">{len(row)}H", *row))
        hdr = ", ".join(f"{k}=${v:x}" for k, v in lv["header"].items())
        log.append(f"level {n}: map {len(lv['rows'])} rows x 20, {len(lv['tile_words'])} distinct tiles, "
                   f"{len(frames)} sprite frames, {hdr}")

    log += audio.export_intro(intro, f"{a.out}/audio")
    o = audio.MUSIC_INIT - gfx.MAIN_BASE
    log.append(save(f"{a.out}/audio/ym_music_driver_2cf42.bin", main_img[o:audio.MUSIC_END - gfx.MAIN_BASE]))

    if not a.no_listings:
        try:
            from x2 import disasm
            with open(f"{a.out}/lst/intro_40000.lst", "w") as f:
                f.write(disasm.listing(intro, 0x40000, [0x40000, entry, 0x40A54, 0x417C4]))
            main_end = audio.MUSIC_INIT
            seeds = disasm.handler_seeds(main_img, 0x400, main_end)
            for data in levels:        # level modules call main-program routines by short address
                for addr in disasm.short_call_seeds(data):
                    seeds.setdefault(addr, set()).add("called from a level")
            log.append(f"main program: {len(seeds)} object handlers found via stored pointers")
            with open(f"{a.out}/lst/main_00400.lst", "w") as f:
                f.write(disasm.listing(main_img, 0x400, [0x400, 0x294E, 0x2924, 0xFC2, 0x2CF42, 0x2CF50, 0x2CF7A]
                                       + sorted(seeds) + sorted(disasm.jump_table_seeds(main_img, 0x400, 0x400, main_end))))
            for n, data in enumerate(levels, 1):
                ents = [0x4F000 + o for o in range(0xC, 0x40, 4) if data[o:o + 2] == b"\x60\x00"]
                ents += sorted(disasm.handler_seeds(data, 0x4F000, 0x4F000 + len(data)))
                ents += sorted(disasm.jump_table_seeds(data, 0x4F000))
                ents += sorted(disasm.wave_definition_seeds(data))
                with open(f"{a.out}/lst/level{n}_4f000.lst", "w") as f:
                    f.write(disasm.listing(data, 0x4F000, ents))
        except ImportError:
            log.append("capstone not installed - listings skipped (pip install capstone)")
    with open(f"{a.out}/MANIFEST.txt", "w") as f:
        f.write("\n".join(log) + "\n")
    print("\n".join(log))


if __name__ == "__main__":
    main()
