"""Asset export in two flavours:

* neutral  - RGBA PNG atlases plus JSON (for the Bevy version or any modern engine)
* F256K    - raw data for the Vicky chip: 8-bit-per-pixel tiles and sprites where pixel 0
             is transparent, CLUTs in B,G,R,A order, 16-bit little-endian tile-map entries

Colour mapping for the F256K: ST colour n becomes CLUT index n + 1, because Vicky always
treats pixel value 0 as transparent and the ST art uses colour 0 as solid black.
"""
import json
import os
import struct

from PIL import Image

from . import gfx

SPRITE_CELLS = (8, 16, 24, 32)       # Vicky sprite sizes
# Tile-map entry layout.  Low byte = tile number, tile set from bit 8 (as in f256lib's
# tilemap example); the CLUT position is unverified and unused (always CLUT 0).
ENTRY_SET_SHIFT, ENTRY_CLUT_SHIFT = 8, 11


def tile_pixels(d, hdr, word):
    """256 pixel values for one tile: 0 = transparent, n + 1 = ST colour n."""
    if word == 0:
        return bytes(256)
    out = bytearray(256)
    o = hdr["tile_base"] - gfx.LEVEL_BASE + (word & 0x7FFF) * 16
    for y in range(16):
        if word & 0x8000:
            m0, m1, p0, p1, p2, p3 = struct.unpack_from(">6H", d, o + y * 12)
            cols = gfx.chunky((p0, p1, p2, p3), 4)
            keep = gfx.chunky((m0 & m1,), 1)
            for x in range(16):
                out[y * 16 + x] = 0 if keep[x] and not cols[x] else cols[x] + 1
        else:
            for x, ci in enumerate(gfx.chunky(struct.unpack_from(">4H", d, o + y * 8), 4)):
                out[y * 16 + x] = ci + 1
    return bytes(out)


def tile_solidity(pixels):
    """16 big-endian words, one per tile row, bit 15 = left pixel, 1 = solid.  This is the
    game's own rule ($3582): empty cells are free, opaque tiles are solid everywhere and
    masked tiles are solid wherever they are not transparent."""
    out = bytearray()
    for y in range(16):
        w = 0
        for x in range(16):
            if pixels[y * 16 + x]:
                w |= 0x8000 >> x
        out += struct.pack(">H", w)
    return bytes(out)


SHIP_MASK_TABLE, SHIP_MASK_ROWS = 0x3515C, 25


def ship_mask(main_img):
    """The player's collision silhouette: 25 rows x 32 bits, taken from the first of the
    16 pre-shifted copies the game keeps at $3515C (the others are plain shifts of it)."""
    ptr = struct.unpack_from(">I", main_img, SHIP_MASK_TABLE - gfx.MAIN_BASE)[0] - gfx.MAIN_BASE
    return b"".join(main_img[ptr + r * 6: ptr + r * 6 + 4] for r in range(SHIP_MASK_ROWS))


def clut(pal):
    """Vicky CLUT: entry 0 transparent, entries 1..16 the ST palette, 4 bytes B,G,R,A."""
    out = bytearray(4)
    for r, g, b in pal:
        out += bytes((b, g, r, 255))
    return bytes(out)


def rgba_from_pixels(pixels, size, pal):
    img = Image.new("RGBA", size, (0, 0, 0, 0))
    img.putdata([(0, 0, 0, 0) if p == 0 else pal[p - 1] + (255,) for p in pixels])
    return img


def sprite_cell(frame):
    """Smallest Vicky sprite size holding the frame, or None if it needs splitting."""
    need = max(frame["width"], frame["height"])
    return next((c for c in SPRITE_CELLS if c >= need), None)


def sprite_pixels(frame, cell):
    out = bytearray(cell * cell)
    for y, row in enumerate(frame["rows"][:cell]):
        for x, p in enumerate(row[:min(cell, frame["width"])]):
            if p is not None:
                out[y * cell + x] = p + 1
    return bytes(out)


def export_sprites(frames, pal, outdir, name):
    """Write <name>_sprites.bin (cells back to back), an RGBA atlas and a JSON index."""
    index, blob = [], bytearray()
    per_row, cw = 16, 34
    atlas = Image.new("RGBA", (per_row * cw, ((len(frames) + per_row - 1) // per_row) * cw), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        cell = sprite_cell(f)
        ax, ay = (i % per_row) * cw + 1, (i // per_row) * cw + 1
        entry = dict(id=i, source_offset=f["offset"], hot_x=f["hot"][0], hot_y=f["hot"][1],
                     width=f["width"], height=f["height"], box=list(f["box"]), atlas_x=ax, atlas_y=ay)
        if cell is None:
            entry["f256"] = None   # larger than 32x32: must be split into several sprites
        else:
            entry["f256"] = dict(cell=cell, offset=len(blob))
            blob += sprite_pixels(f, cell)
        atlas.paste(gfx.sprite_image(f, pal).crop((0, 0, min(32, f["width"]), min(32, f["height"]))), (ax, ay))
        index.append(entry)
    with open(os.path.join(outdir, f"{name}_sprites.bin"), "wb") as fh:
        fh.write(blob)
    atlas.save(os.path.join(outdir, f"{name}_sprites.png"))
    with open(os.path.join(outdir, f"{name}_sprites.json"), "w") as fh:
        json.dump(dict(cell_pitch=cw, frames=index), fh, indent=1)
    return len(blob), sum(1 for e in index if e["f256"] is None), index


def export_level(data, outdir, n, extra_words=(), overlay_words=()):
    """Tiles, map, palette and sprites of one level module in both flavours.  `extra_words`
    are map words the game writes into the map later (fixed creatures), so their tiles
    are exported too.  `overlay_words` are tiles that are only ever drawn over the map
    (the end creature's block): they get no solidity mask of their own."""
    os.makedirs(outdir, exist_ok=True)
    hdr = gfx.level_header(data)
    pal = gfx.palette_at(data, hdr["palette"] - gfx.LEVEL_BASE)
    rows = gfx.level_map(data, hdr)
    limit = (len(data) - (hdr["tile_base"] - gfx.LEVEL_BASE)) // 16 - 12
    words = sorted({w for row in rows for w in row if w and (w & 0x7FFF) < limit})
    map_words = set(words)
    words += sorted({w for w in extra_words if w and (w & 0x7FFF) < limit} - set(words))   # after the map's own
    ids = {0: 0}
    ids.update({w: i + 1 for i, w in enumerate(words)})   # tile id 0 = empty
    tiles = [bytes(256)] + [tile_pixels(data, hdr, w) for w in words]

    with open(os.path.join(outdir, "tiles.bin"), "wb") as fh:      # 256 bytes per tile, 256 tiles per set
        fh.write(b"".join(tiles))
    solid = [tile_solidity(t) for t in tiles]
    for w in set(overlay_words) - map_words:
        if w in ids:
            solid[ids[w]] = solid[0]
    with open(os.path.join(outdir, "solid.bin"), "wb") as fh:      # 32 bytes per tile, see tile_solidity
        fh.write(b"".join(solid))
    # the same without repeats, for machines short of memory: one byte per tile naming its mask
    masks = sorted(set(solid))
    if len(masks) > 256:
        raise ValueError(f"level {n}: {len(masks)} different tile masks do not fit a byte index")
    with open(os.path.join(outdir, "solid_masks.bin"), "wb") as fh:
        fh.write(b"".join(masks))
    with open(os.path.join(outdir, "solid_index.bin"), "wb") as fh:
        fh.write(bytes(masks.index(m) for m in solid))
    with open(os.path.join(outdir, "palette.clut"), "wb") as fh:
        fh.write(clut(pal))
    with open(os.path.join(outdir, "map_f256.bin"), "wb") as fh:   # 300 x 20 entries, row 0 first
        for row in rows:
            for w in row:
                t = ids.get(w, 0)
                fh.write(struct.pack("<H", (t & 0xFF) | ((t >> 8) << ENTRY_SET_SHIFT)))
    atlas = Image.new("RGBA", (16 * 16, ((len(tiles) + 15) // 16) * 16), (0, 0, 0, 0))
    for i, t in enumerate(tiles):
        atlas.paste(rgba_from_pixels(t, (16, 16), pal), ((i % 16) * 16, (i // 16) * 16))
    atlas.save(os.path.join(outdir, "tiles.png"))
    frames = gfx.scan_sprites(data, 0x40)
    sprite_bytes, oversize, index = export_sprites(frames, pal, outdir, "level")
    meta = dict(level=n, columns=20, rows=len(rows), tile_size=16, tile_count=len(tiles),
                start_row=len(rows) - 1, palette=["#%02x%02x%02x" % c for c in pal],
                masked_tile_ids=[ids[w] for w in words if w & 0x8000],
                map=[[ids.get(w, 0) for w in row] for row in rows])
    with open(os.path.join(outdir, "level.json"), "w") as fh:
        json.dump(meta, fh)
    return dict(level=n, tiles=len(tiles), tile_sets=(len(tiles) + 255) // 256, tile_bytes=len(tiles) * 256,
                sprite_frames=len(frames), sprite_bytes=sprite_bytes, oversize_sprites=oversize, frame_index=index, tile_ids=ids)


# F256K memory layout used by src/f256k_main.c (512 KB machine, program in the low 64 KB)
F256_TILES_ADDR, F256_MAP_ADDR, F256_LEVEL_SPRITES_ADDR, F256_MAIN_SPRITES_ADDR = 0x10000, 0x28000, 0x2C000, 0x4C000
F256_BLOCK_MAP_ADDR = 0x2B000   # the level map is 300 x 20 words and ends at 0x2AEE0
# The two sets of read-only tables (platform.h) are 8 KB blocks that the program maps, one
# at a time, into MMU slot 5 ($A000-$BFFF).  oscar64 links a table at its load address and
# keeps the low 16 bits for pointers, so each block is loaded at an address that ends in
# $A000: the two such blocks the video data leaves free.  The contents only depend on the
# slot, so a later image builder (a cartridge) can put the blocks anywhere and only has to
# change the block numbers.
F256_TABLES_SLOT = 5
F256_TABLES_MAIN_ADDR, F256_TABLES_PATHS_ADDR = 0x7A000, 0x4A000
TABLES_MAIN, TABLES_PATHS = "x2tab_main", "x2tab_paths"
BLOCK = 0x2000
CHUNK = 0x10000
SHIP_FRAME_TABLE = 0x6906   # 13 frame pointers indexed by the ship's tilt (-6..6)


SHOT_FRAME_TABLE = 0x2FBE   # frame pointers of the standard forward shot, one per power level


SHOT_LEVELS = 3             # power levels of a weapon; the table holds three frames per weapon
SHOT_FORWARD, SHOT_REAR = 0, 6   # positions in the table: standard gun ($2FBE), rear shot ($2FD6)


def shot_frames(main_img):
    """The shot sprites named by the table at $2FBE (a different, pre-shifted format):
    three power levels each for the forward gun, the side shot and the rear shot."""
    out = []
    for i in range(9):
        ptr = struct.unpack_from(">I", main_img, SHOT_FRAME_TABLE - gfx.MAIN_BASE + 4 * i)[0]
        f = gfx.shot_frame(main_img, ptr - gfx.MAIN_BASE) if gfx.MAIN_BASE < ptr < len(main_img) else None
        if f is None:
            raise ValueError(f"shot frame {i} at ${ptr:x} is not in the shot format")
        out.append(f)
    return out


def shot_frame_ids(main_img, main_index, first):
    """Frame ids of the three power levels of the weapon at table position `first`."""
    ids = {e["source_offset"] + gfx.MAIN_BASE: e["id"] for e in main_index}
    return [ids[p] for p in struct.unpack_from(f">{SHOT_LEVELS}I", main_img, SHOT_FRAME_TABLE - gfx.MAIN_BASE + 4 * first)]


LAUNCH_ANIM, POD_FLAME_ANIM, MISSILE_ANIM = 0x2FE2, 0x30DE, 0x307E   # side launcher ($4902), its flame ($44E8), its missile ($4E50)


def launcher_frames(main_img, main_index):
    """Frame ids of the side launcher: (pod at rest + its four launch frames, flame, missile)."""
    ids = {e["source_offset"] + gfx.MAIN_BASE: e["id"] for e in main_index}

    def anim(addr, n):
        return [ids[struct.unpack_from(">I", main_img, addr - gfx.MAIN_BASE + 6 * i)[0]] for i in range(n)]

    launch = anim(LAUNCH_ANIM, 5)                # four frames, then the frame at rest (held)
    return launch[4:] + launch[:4], anim(POD_FLAME_ANIM, 4), anim(MISSILE_ANIM, 4)


def ship_frames(main_img, main_index):
    """Frame ids (positions in main_sprites) for the 13 tilt values."""
    ids = {e["source_offset"] + gfx.MAIN_BASE: e["id"] for e in main_index}
    return [ids[a] for a in struct.unpack_from(">13I", main_img, SHIP_FRAME_TABLE - gfx.MAIN_BASE)]


def _embed_chunks(tag, addr, length, path):
    """oscar64 #pragma/#embed blocks placing a file at a 24-bit address, 64 KB per region."""
    out = []
    for i, off in enumerate(range(0, length, CHUNK)):
        n = min(CHUNK, length - off)
        name = f"{tag}{i}"
        out += [f"#pragma section({name}, 0)",
                f"#pragma region({name}, 0x{addr + off:x}, 0x{addr + off + ((n + 0xFF) & ~0xFF):x}, , , {{{name}}})",
                f"#pragma data({name})",
                f"__export const char x2_{name}[] = {{",
                f"\t#embed {n} {off} \"{path}\"",
                "};"]
    return out


def _frame_table(name, index):
    rows = []
    for e in index:
        f = e["f256"]
        rows.append("\t{%d, %d, %d, %d, %d, %d, %d, %d, %d, %d}," % (
            f["offset"] if f else 0, f["cell"] if f else 0, e["hot_x"], e["hot_y"], e["width"], e["height"], *e["box"]))
    return [f"static const struct x2_frame {name}[] = {{"] + rows + ["};"]


def _array(ctype, name, values, per_line=16):
    lines = [f"static const {ctype} {name}[] = {{"]
    for i in range(0, len(values), per_line):
        lines.append("\t" + ", ".join(str(v) for v in values[i:i + per_line]) + ",")
    return lines + ["};"]


def _in_set(section, lines):
    """Tables that a machine short of address space keeps in a set of their own (see
    platform.h): the front end that wants that names the sections and defines
    X2_BANKED_TABLES before it includes the generated headers."""
    return (["#ifdef X2_BANKED_TABLES", f"#pragma data({section})", "#endif"] + lines
            + ["#ifdef X2_BANKED_TABLES", "#pragma data(data)", "#endif"])


def frame_ids(main_index, level_index):
    """68000 address of a sprite frame -> frame id (main frames first, then the level's)."""
    ids = {e["source_offset"] + gfx.MAIN_BASE: e["id"] for e in main_index}
    ids.update({e["source_offset"] + gfx.LEVEL_BASE: e["id"] + len(main_index) for e in level_index})
    return ids


def write_common_header(path, main_index, ship_frames, gun, rear, launcher, sine, bullet_dx, bullet_dy):
    """Data of the main program shared by every level and every target."""
    lines = ["/* Generated by tools/export_assets.py - do not edit, do not commit. */",
             "#ifndef X2_GEN_COMMON_H", "#define X2_GEN_COMMON_H", "",
             f"#define X2_MAIN_FRAMES  {len(main_index)}",
             "", "/* shot frames by power level: forward gun ($2FBE), rear shot ($2FD6) */",
             "static const uint16_t x2_gun_frames[3] = {" + ", ".join(str(i) for i in gun) + "};",
             "static const uint16_t x2_rear_frames[3] = {" + ", ".join(str(i) for i in rear) + "};", "",
             "/* side launcher: the pod at rest and launching ($2FE2), its flame ($30DE), its missile ($307E) */",
             "static const uint16_t x2_launcher_frames[5] = {" + ", ".join(str(i) for i in launcher[0]) + "};",
             "static const uint16_t x2_pod_flame_frames[4] = {" + ", ".join(str(i) for i in launcher[1]) + "};",
             "static const uint16_t x2_missile_frames[4] = {" + ", ".join(str(i) for i in launcher[2]) + "};", "",
             "/* ship frame for each tilt -6..6 (table at $6906 in the original) */",
             "static const uint16_t x2_ship_frames[13] = {" + ", ".join(str(i) for i in ship_frames) + "};", "",
             "/* sine, amplitude 64, 256 steps per turn; +64 gives the cosine ($9C80) */"]
    lines += _array("int8_t", "x2_sine", sine) + ["", "/* bullet directions x 16384, 0 = up, clockwise ($4140, $4160) */"]
    lines += _array("int16_t", "x2_bullet_dx", bullet_dx) + _array("int16_t", "x2_bullet_dy", bullet_dy) + [""]
    lines += _in_set(TABLES_MAIN, _frame_table("x2_main_frames", main_index)) + ["", "#endif"]
    with open(path, "w") as fh:
        fh.write("\n".join(lines) + "\n")


def write_data_header(path, n, level_index, enemies):
    """Portable tables of one level: sprite frames, waves, definitions, animations, paths."""
    p = f"x2_l{n}_"
    e = enemies
    for w in e["waves"]:
        if max(w["type"], w["count"], w["path"], w["spacing"], w["fire"], w["speed"]) > 255:
            raise ValueError(f"level {n}: wave entry does not fit struct x2_wave: {w}")
    lines = [f"/* Generated by tools/export_assets.py for level {n} - do not edit, do not commit. */",
             f"#ifndef X2_GEN_DATA{n}_H", f"#define X2_GEN_DATA{n}_H", ""]
    lines += _frame_table(p + "frames", level_index) + [""]
    lines += _in_set(TABLES_PATHS, [f"static const struct x2_wave {p}waves[] = {{"]
                     + ["\t{%d, %d, %d, %d, %d, %d, %d}," % (w["scroll"], w["type"], w["count"], w["path"], w["spacing"],
                                                             w["fire"], w["speed"]) for w in e["waves"]] + ["};"])
    lines += [f"static const struct x2_wave_def {p}defs[] = {{"]
    lines += ["\t{%d, %d, %d, %d}," % (d["score"], d["anim"], d["flags"], d["next"]) for d in e["defs"]] + ["};"]
    lines += _array("uint16_t", p + "anims", e["anims"], 12)
    lines += _in_set(TABLES_PATHS, _array("int16_t", p + "paths", e["paths"])
                     + _array("uint16_t", p + "path_start", e["path_start"]))
    lines += [f"static const struct x2_fixed {p}fixed[] = {{"]
    lines += ["\t{%d, %d, %d, %d, %d, %d}," % (f["scroll"], f["type"], f["param"], f["x"], f["y"], f["side"])
              for f in e["fixed"]] + ["};"]
    lines += [f"static const struct x2_fixed_def {p}fixed_defs[] = {{"]
    for d in e["fixed_defs"]:
        lines.append("\t{%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, {%d, %d}, {%d, %d}, {%d, %d}, {%d, %d}}," % (
            d["kind"], *d["box"], d["frames"], d["shift"], d["rows"], d["fire_at"], d["rate"], *d["bullet"],
            d["bullet_speed"], d["energy"], d["bullet_frame"], d["score"], *d["cell_dx"], *d["a"], *d["b"], *d["c"]))
    lines += ["};"] + _array("uint16_t", p + "fixed_tiles", e["fixed_tiles"] or [0])
    lines += _array("uint16_t", p + "pickups", e["pickups"], 19)
    sn = e.get("snake")
    if sn:
        lines += [f"static const struct x2_hole {p}holes[] = {{"]
        lines += ["\t{%d, %d, %d, %d, %d}," % (h["x"], h["y"], h["cell"], h["wake"], h["path"]) for h in sn["holes"]] + ["};"]
        lines += [f"static const struct x2_cell {p}cells[] = {{"]
        lines += ["\t{%d, %d, {%d, %d, %d, %d}}," % (c["col"], c["row"], *c["tiles"]) for c in sn["cells"]] + ["};"]
        lines += [f"static const struct x2_snake_def {p}snake = {{",
                  f"\t{p}holes, {p}cells, {len(sn['holes'])}, {sn['slots']}, {sn['parts']}, {sn['speed']}, "
                  f"{sn['score_head']}, {sn['score_body']},",
                  "\t{" + ", ".join(map(str, sn["head_frames"])) + "}, {" + ", ".join(map(str, sn["body_frames"])) + "},", "};"]
    bs = e.get("boss")
    if bs:
        join = lambda values: ", ".join(map(str, values))
        lines += _array("uint16_t", p + "boss_tiles", bs["tiles"], bs["cols"])
        lines += [f"static const struct x2_boss_def {p}boss = {{",
                  f"	{bs['wake']}, {bs['fight']}, {bs['show']}, {bs['energy']}, {bs['cols']}, {bs['rows']}, {p}boss_tiles,",
                  "	{" + ", ".join("{" + join(m) + "}" for m in bs["mouth"]) + "}, {" + join(bs["mouth_cells"]) + "},",
                  "	{" + join(bs["spot_frames"]) + "}, " + str(bs["part_frame"]) + ", {" + join(bs["head_frames"]) + "}, {"
                  + join(bs["bullet_frames"]) + "},", "};"]
    lines += ["", f"static const struct x2_level_data x2_level{n}_data = {{",
              f"\t{p}frames, {len(level_index)},", f"\t{p}waves, {len(e['waves'])},",
              f"\t{p}defs, {e['types']},", f"\t{p}anims,", f"\t{p}paths, {p}path_start, {len(e['path_start'])},",
              f"\t{e['explosion_small']}, {e['explosion_big']}, {e['bullet_frame']},",
              f"\t{e['energy_small']}, {e['energy_big']},",
              f"\t{p}fixed, {len(e['fixed'])}, {p}fixed_defs, {len(e['fixed_defs'])}, {p}fixed_tiles,",
              f"\t{e['ship_explosion']}, {p}pickups, {e['bubble_small']}, {e['bubble_big']},",
              f"\t{e['midway_y']}, {e['midway_scroll']}, {e['arena_top']}, {e['arena_bottom']}, {e['cash_mid']}, {e['cash_end']},",
              f"\t{'&' + p + 'snake' if sn else '0'}, {'&' + p + 'boss' if bs else '0'},",
              "};", "", "#endif"]
    with open(path, "w") as fh:
        fh.write("\n".join(lines) + "\n")


def write_f256_header(path, n, level, main_bytes, assets_dir, assets_rel="../extracted/assets"):
    """Generated C header for one level on the F256K: addresses and embedded assets."""
    def table(name, file):
        # The sections of the table blocks are "packed": otherwise oscar64 moves an array
        # of up to 256 bytes that would cross a page to the next page with 16-bit
        # arithmetic, which throws it and everything after it out of a region above 64 KB.
        with open(os.path.join(assets_dir, file), "rb") as fh:
            return _array("unsigned char", name, list(fh.read()), 32)

    lv = f"{assets_rel}/level{n}"
    lines = [f"/* Generated by tools/export_assets.py for level {n} - do not edit, do not commit. */",
             f"#define X2_TILES_ADDR          0x{F256_TILES_ADDR:x}ul",
             f"#define X2_TILE_SETS           {level['tile_sets']}",
             f"#define X2_MAP_ADDR            0x{F256_MAP_ADDR:x}ul",
             f"#define X2_BLOCK_MAP_ADDR      0x{F256_BLOCK_MAP_ADDR:x}ul   /* a small second tile map, after the level's */",
             f"#define X2_LEVEL_SPRITES_ADDR  0x{F256_LEVEL_SPRITES_ADDR:x}ul",
             f"#define X2_MAIN_SPRITES_ADDR   0x{F256_MAIN_SPRITES_ADDR:x}ul",
             "", "/* read-only tables kept in two 8 KB blocks, one at a time in an MMU slot (platform.h) */",
             "#define X2_BANKED_TABLES",
             f"#define X2_TABLES_SLOT         {F256_TABLES_SLOT}",
             f"#define X2_TABLES_MAIN_BLOCK   0x{F256_TABLES_MAIN_ADDR // BLOCK:x}",
             f"#define X2_TABLES_PATHS_BLOCK  0x{F256_TABLES_PATHS_ADDR // BLOCK:x}"]
    for section, addr in ((TABLES_MAIN, F256_TABLES_MAIN_ADDR), (TABLES_PATHS, F256_TABLES_PATHS_ADDR)):
        if (addr & 0xFFFF) != F256_TABLES_SLOT * BLOCK:
            raise ValueError(f"table block at 0x{addr:x} would not be linked for slot {F256_TABLES_SLOT}")
        lines += [f"#pragma section({section}, 0, , , packed)",   # packed: see table() below
                  f"#pragma region({section}, 0x{addr:x}, 0x{addr + BLOCK:x}, , , {{{section}}})"]
    if F256_LEVEL_SPRITES_ADDR + level["sprite_bytes"] > F256_TABLES_PATHS_ADDR \
            or not F256_MAIN_SPRITES_ADDR + main_bytes <= F256_TABLES_MAIN_ADDR:
        raise ValueError(f"level {n}: the sprite data runs into a table block")
    lines.append("")
    lines += _embed_chunks("tiles", F256_TILES_ADDR, level["tile_bytes"], f"{lv}/tiles.bin")
    lines += _embed_chunks("map", F256_MAP_ADDR, 300 * 20 * 2, f"{lv}/map_f256.bin")
    lines += _embed_chunks("lspr", F256_LEVEL_SPRITES_ADDR, level["sprite_bytes"], f"{lv}/level_sprites.bin")
    lines += _embed_chunks("mspr", F256_MAIN_SPRITES_ADDR, main_bytes, f"{assets_rel}/common/main_sprites.bin")
    lines += ["#pragma data(data)", "", "static const char x2_clut[] = {", f"\t#embed \"{lv}/palette.clut\"", "};",
              f"#pragma data({TABLES_MAIN})"]
    lines += table("x2_tile_solid", f"level{n}/solid_masks.bin") + table("x2_tile_mask", f"level{n}/solid_index.bin")
    lines += table("x2_ship_mask", "common/ship_mask.bin") + ["#pragma data(data)"]
    with open(path, "w") as fh:
        fh.write("\n".join(lines) + "\n")
