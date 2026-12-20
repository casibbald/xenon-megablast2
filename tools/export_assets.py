#!/usr/bin/env python3
"""Turn the binaries in ./extracted/bin into ready-to-use assets in ./extracted/assets.

Run tools/extract.py first.  Output per level: tiles.bin / map_f256.bin / palette.clut /
level_sprites.bin for the Foenix F256K, and tiles.png / level_sprites.png / level.json /
level_sprites.json / waves.json for the Bevy version.  The shared sprites of the main program go to
assets/common.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from x2 import audio, enemies, export, gfx  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dir", default="extracted")
    ap.add_argument("--src", default="src", help="where the generated gen_levelN.h headers go")
    a = ap.parse_args()
    out = os.path.join(a.dir, "assets")
    common = os.path.join(out, "common")
    os.makedirs(common, exist_ok=True)
    with open(os.path.join(a.dir, "bin", "main_00400.bin"), "rb") as fh:
        main_img = fh.read()
    pal = gfx.palette_at(main_img, gfx.MAIN_PALETTE_ADDR - gfx.MAIN_BASE)
    frames = gfx.scan_sprites(main_img, gfx.MAIN_SPRITES_START - gfx.MAIN_BASE, audio.MUSIC_INIT - gfx.MAIN_BASE)
    frames += export.shot_frames(main_img)       # appended after the scanned frames
    size, oversize, main_index = export.export_sprites(frames, pal, common, "main")
    with open(os.path.join(common, "ship_mask.bin"), "wb") as fh:
        fh.write(export.ship_mask(main_img))
    with open(os.path.join(common, "palette.clut"), "wb") as fh:
        fh.write(export.clut(pal))
    export.write_common_header(os.path.join(a.src, "gen_common.h"), main_index,
                               export.ship_frames(main_img, main_index), export.shot_frame(main_img, main_index),
                               enemies.sine_table(main_img), *enemies.bullet_directions(main_img))
    report = [dict(common_sprite_frames=len(frames), sprite_bytes=size, oversize_sprites=oversize)]
    for n in range(1, 6):
        with open(os.path.join(a.dir, "bin", f"level{n}_4f000.bin"), "rb") as fh:
            data = fh.read()
        lv = export.export_level(data, os.path.join(out, f"level{n}"), n)
        en = enemies.convert(main_img, data, export.frame_ids(main_index, lv["frame_index"]))
        export.write_f256_header(os.path.join(a.src, f"gen_level{n}.h"), n, lv, size)
        export.write_data_header(os.path.join(a.src, f"gen_data{n}.h"), n, lv["frame_index"], en)
        with open(os.path.join(out, f"level{n}", "waves.json"), "w") as fh:
            json.dump(en, fh)
        del lv["frame_index"]
        lv.update(waves=len(en["waves"]), wave_types=en["types"], paths=len(en["path_start"]),
                  path_words=len(en["paths"]), energy=[en["energy_small"], en["energy_big"]],
                  unsupported_types=[t for t in range(en["types"]) if en["defs"][t]["flags"] & enemies.F_UNSUPPORTED],
                  missing_frames=["%x" % f for f in en["missing_frames"]], notes=en["notes"])
        report.append(lv)
    with open(os.path.join(out, "report.json"), "w") as fh:
        json.dump(report, fh, indent=1)
    for r in report:
        print(r)


if __name__ == "__main__":
    main()
