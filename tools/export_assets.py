#!/usr/bin/env python3
"""Turn the binaries in ./extracted/bin into ready-to-use assets in ./extracted/assets.

Run tools/extract.py first.  Output per level: tiles.bin / map_f256.bin / palette.clut /
level_sprites_f256.bin for the Foenix F256K (tools/make_sd.py packs them for the SD card), and tiles.png / level_sprites.png / level.json /
level_sprites.json / waves.json for the Bevy version.  The shared sprites of the main program go to
assets/common, the front end's logo and fonts to assets/title.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from x2 import audio, enemies, export, gfx, intro, layout, shop, sound, title  # noqa: E402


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
    ship = export.ship_frames(main_img, main_index)
    shots = [export.shot_frame_ids(main_img, main_index, first)
             for first in (export.SHOT_LEFT, export.SHOT_FORWARD, export.SHOT_RIGHT, export.SHOT_REAR)]
    launcher = export.launcher_frames(main_img, main_index)
    fittings = export.fitting_frames(main_img, main_index)
    weapons = export.weapon_frames(main_img, main_index)
    music = sound.export(main_img, common, os.path.join(a.src, "gen_sound.h"), layout)
    report = [dict(common_sprite_frames=len(frames), sprite_bytes=size, oversize_sprites=oversize, music=music),
              title.export(main_img, os.path.join(out, "title"), a.src)]
    with open(os.path.join(a.dir, "bin", "intro_40000.bin"), "rb") as fh:
        report.append(intro.export(fh.read(), os.path.join(out, "intro"), a.src))
    levels, modules = [], []
    for n in range(1, 6):
        with open(os.path.join(a.dir, "bin", f"level{n}_4f000.bin"), "rb") as fh:
            data = fh.read()
        modules.append(data)
        lv = export.export_level(data, os.path.join(out, f"level{n}"), n, enemies.fixed_tile_words(data, n),
                                 enemies.boss_tile_words(data, n) - enemies.map_tile_words(data, n))
        en = enemies.convert(main_img, data, export.frame_ids(main_index, lv["frame_index"]), n, lv.pop("tile_ids"))
        with open(os.path.join(out, f"level{n}", "waves.json"), "w") as fh:
            json.dump(en, fh)                    # frame ids here are positions in the sprite .json files
        levels.append((n, lv, en))
    # The C tables only list the sprite frames the game data names, renumbered without gaps:
    # the ones every level needs first (from the main program), then the level's own.
    used = [enemies.frames_used(en) for _, _, en in levels]
    main_used = sorted({0, *ship, *(f for part in shots for f in part), *(f for part in launcher for f in part),
                        fittings[0], *(f for part in fittings[1:] for f in part), *(f for part in weapons for f in part)}
                       | {f for u in used for f in u if f < len(main_index)})
    main_map = {f: i for i, f in enumerate(main_used)}
    # The F256 loads only the cells of those frames, so its offsets are into trimmed copies.
    with open(os.path.join(common, "main_sprites.bin"), "rb") as fh:
        main_cells, main_entries = export.trim_sprites(fh.read(), main_index, main_used)
    with open(os.path.join(common, "main_sprites_f256.bin"), "wb") as fh:
        fh.write(main_cells)
    report[0].update(frames_in_use=len(main_used), sprite_bytes_in_use=len(main_cells))
    report.append(shop.export(main_img, modules, os.path.join(out, "shop"), a.src, layout))
    layout.write_header(os.path.join(a.src, "gen_layout.h"))
    export.write_common_header(os.path.join(a.src, "gen_common.h"), main_entries,
                               [main_map[f] for f in ship], [[main_map[f] for f in part] for part in shots],
                               [[main_map[f] for f in part] for part in launcher],
                               [main_map[fittings[0]]] + [[main_map[f] for f in part] for part in fittings[1:]],
                               [[main_map[f] for f in part] for part in weapons],
                               enemies.sine_table(main_img), *enemies.bullet_directions(main_img))
    for (n, lv, en), u in zip(levels, used):
        own = sorted(f for f in u if f >= len(main_index))
        ids = dict(main_map)
        ids.update({f: len(main_used) + i for i, f in enumerate(own)})
        with open(os.path.join(out, f"level{n}", "level_sprites.bin"), "rb") as fh:
            cells, entries = export.trim_sprites(fh.read(), lv["frame_index"], [f - len(main_index) for f in own])
        with open(os.path.join(out, f"level{n}", "level_sprites_f256.bin"), "wb") as fh:
            fh.write(cells)
        lv["sprite_bytes_in_use"] = len(cells)
        export.write_data_header(os.path.join(a.src, f"gen_data{n}.h"), n, entries, enemies.renumber_frames(en, ids))
        del lv["frame_index"]
        lv.update(waves=len(en["waves"]), wave_types=en["types"], paths=len(en["path_start"]),
                  path_words=len(en["paths"]), energy=[en["energy_small"], en["energy_big"]],
                  fixed=len(en["fixed"]), fixed_kinds=[d["kind"] for d in en["fixed_defs"]],
                  frames_in_tables=len(main_used) + len(own),
                  unsupported_types=[t for t in range(en["types"]) if en["defs"][t]["flags"] & enemies.F_UNSUPPORTED],
                  missing_frames=["%x" % f for f in en["missing_frames"]], notes=en["notes"])
        report.append(lv)
    with open(os.path.join(out, "report.json"), "w") as fh:
        json.dump(report, fh, indent=1)
    for r in report:
        print(r)


if __name__ == "__main__":
    main()
