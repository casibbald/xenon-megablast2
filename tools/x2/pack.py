"""Files for the SD card: each is a list of pieces of memory, which the program reads
straight to where they belong (plat_load_pack in src/f256k_main.c).

    4 bytes   "X2P1"
    then, for every piece:  address (3 bytes, low first), length (3 bytes), the bytes
    6 zero bytes at the end

A level's tables are compiled by oscar64 (src/f256k_level.c) to a PGZ; the pieces of it
that are tables are taken over, moved from the addresses they were compiled for to the
blocks they are kept in.
"""
import os

from . import layout as L


def pack(pieces):
    out = bytearray(L.PACK_MAGIC)
    for addr, data in pieces:
        if not data:
            continue
        if addr < 0x10000 and addr + len(data) > L.FRONT_CODE_ADDR:      # never over the program or the front end's code
            raise ValueError(f"piece at 0x{addr:x} is in the program's memory")
        if addr + len(data) > L.RAM_END:
            raise ValueError(f"piece at 0x{addr:x} ends beyond 512 KB")
        out += addr.to_bytes(3, "little") + len(data).to_bytes(3, "little") + data
    return bytes(out) + bytes(6)


def pieces_of(data):
    """The pieces of a pack, for checking."""
    if data[:4] != L.PACK_MAGIC:
        raise ValueError("not a pack")
    p, out = 4, []
    while True:
        addr, size = int.from_bytes(data[p:p + 3], "little"), int.from_bytes(data[p + 3:p + 6], "little")
        p += 6
        if not size:
            if p != len(data):
                raise ValueError("bytes after the end of the pack")
            return out
        out.append((addr, data[p:p + size]))
        p += size


def pgz_segments(data):
    if data[:1] != b"Z":
        raise ValueError("not a PGZ file (24-bit variant)")
    p, out = 1, []
    while p < len(data):
        addr, size = int.from_bytes(data[p:p + 3], "little"), int.from_bytes(data[p + 3:p + 6], "little")
        if size:
            out.append((addr, data[p + 6:p + 6 + size]))
        p += 6 + size
    return out


def _read(*path):
    with open(os.path.join(*path), "rb") as fh:
        return fh.read()


def _fit(name, data, room):
    if len(data) > room:
        raise ValueError(f"{name}: {len(data)} bytes do not fit the {room} set aside (tools/x2/layout.py)")
    return data


def stage_code(pgz, addr, name, linker_map=None, section=None):
    """The code oscar64 compiled for a stage's block, out of the program's PGZ.

    `linker_map` is oscar64's .map of the program: every object of `section` has to be
    in the block (see the note on the section in src/f256k_main.c)."""
    found = [(a, d) for a, d in pgz_segments(pgz) if addr <= a < addr + L.BLOCK]
    if not found:
        raise ValueError(f"the program has no {name} code at 0x{addr:x}")
    for line in (linker_map or "").splitlines():
        if line.rstrip().endswith(":" + section) and " - " in line:
            at = int(line.split(" - ")[0], 16)
            if not addr <= at < addr + L.BLOCK:
                raise ValueError(f"{name}: the linker put {line.split(':')[1].split(',')[0].strip()} at 0x{at:x}, outside its block")
    for a, d in found:
        if a + len(d) > addr + L.BLOCK:
            raise ValueError(f"the {name} code runs out of its block")
    return found


def intro(assets, pgz, linker_map=None):
    t = os.path.join(assets, "intro")
    small = b"".join(_read(t, f"logo{i}_small.bin") for i in range(len(L.INTRO_LOGO_SIZES)))
    full = b"".join(_read(t, f"logo{i}_full.bin") for i in range(len(L.INTRO_LOGO_SIZES)))
    if len(small) != sum(w * h for w, h in L.INTRO_LOGO_SIZES) or len(full) != len(small):
        raise ValueError("the intro's logos are not the sizes the layout expects")
    return pack([(L.INTRO_FONT_ADDR, _fit("intro font", _read(t, "font.bin"), L.INTRO_SMALL_ADDR - L.INTRO_FONT_ADDR)),
                 (L.INTRO_SMALL_ADDR, small), (L.INTRO_FULL_ADDR, full),
                 (L.INTRO_PICTURE_ADDR, _fit("intro picture", _read(t, "picture.bin"), 320 * 94))]
                + stage_code(pgz, L.INTRO_CODE_ADDR, "intro", linker_map, "x2intro"))


def shop(assets, pgz, linker_map=None):
    """The shop: its screen straight into the picture, its pieces where the exporter put
    them (tools/x2/shop.py), its code moved from where it was linked to its block."""
    t = os.path.join(assets, "shop")
    pieces = [(L.FRONT_BITMAP_ADDR + L.FRONT_TOP * 320, _fit("shop screen", _read(t, "picture.bin"), 320 * 200))]
    blob, p = _read(t, "pieces.bin"), 0
    while p < len(blob):
        addr, size = int.from_bytes(blob[p:p + 4], "little"), int.from_bytes(blob[p + 4:p + 8], "little")
        if not any(lo <= addr and addr + size <= hi for lo, hi in L.SHOP_DATA):
            raise ValueError("a piece of the shop is outside the shop's memory")
        pieces.append((addr, blob[p + 8:p + 8 + size]))
        p += 8 + size
    code = stage_code(pgz, L.SHOP_LINK_ADDR, "shop", linker_map, "x2shop")
    return pack(pieces + [(a - L.SHOP_LINK_ADDR + L.SHOP_CODE_ADDR, d) for a, d in code])


def front(assets):
    t = os.path.join(assets, "title")
    font, small, logo = _read(t, "font.bin"), _read(t, "small.bin"), _read(t, "logo.bin")
    _fit("font", font, L.FRONT_SMALL_ADDR - L.FRONT_FONT_ADDR)
    _fit("small font", small, L.FRONT_LOGO_ADDR - L.FRONT_SMALL_ADDR)
    _fit("logo", logo, L.FRONT_STRIP_ADDR - L.FRONT_LOGO_ADDR)
    music = _fit("music", _read(assets, "common", "music.bin"), L.MUSIC_SIZE)
    return pack([(L.FRONT_FONT_ADDR, font), (L.FRONT_SMALL_ADDR, small), (L.FRONT_LOGO_ADDR, logo), (L.MUSIC_ADDR, music)])


def game(assets, pgz, linker_map=None):
    """The sprites every level uses, and the weapons' code (src/arms.c)."""
    return pack([(L.MAIN_SPRITES_ADDR, _fit("main sprites", _read(assets, "common", "main_sprites_f256.bin"), L.MAIN_SPRITES_SIZE))]
                + stage_code(pgz, L.ARMS_CODE_ADDR, "weapons", linker_map, "x2arms"))


def tables(pgz):
    """The table pieces of a compiled level, at the addresses they are kept at."""
    out, seen = [], set()
    for addr, data in pgz_segments(pgz):
        if L.SLOT_ADDR <= addr < L.SLOT_ADDR + L.BLOCK:
            base, link, what = L.TABLES_MAIN_ADDR, L.SLOT_ADDR, "main"
            seen.add(addr)
        elif L.PATHS_LINK <= addr < L.PATHS_LINK + L.BLOCK:
            base, link, what = L.TABLES_PATHS_ADDR, L.PATHS_LINK, "paths"
            seen.add(addr)
        else:
            continue                                   # the stub program round the tables
        if addr + len(data) > link + L.BLOCK:
            raise ValueError(f"the {what} tables run out of their block")
        out.append((base + addr - link, data))
    for want, name in ((L.MAIN_HEAD, "level's struct"), (L.MAIN_FRAMES, "main program's frames"), (L.PATHS_LINK, "waves and paths")):
        if want not in seen:
            raise ValueError(f"the compiled tables have no {name} at 0x{want:x}")
    return out


def solid(assets, n):
    """The solid block: ship mask, palette, mask index, masks."""
    lv = os.path.join(assets, f"level{n}")
    block = bytearray(L.SOLID_MASKS - L.SLOT_ADDR)
    for at, data, room in ((L.SOLID_SHIP_MASK, _read(assets, "common", "ship_mask.bin"), L.SOLID_PALETTE - L.SOLID_SHIP_MASK),
                           (L.SOLID_PALETTE, _read(lv, "palette.clut"), L.SOLID_INDEX - L.SOLID_PALETTE),
                           (L.SOLID_INDEX, _read(lv, "solid_index.bin"), L.SOLID_INDEX_SIZE)):
        _fit(f"level {n} solid block", data, room)
        block[at - L.SLOT_ADDR:at - L.SLOT_ADDR + len(data)] = data
    masks = _fit(f"level {n} solid masks", _read(lv, "solid_masks.bin"), L.SLOT_ADDR + L.BLOCK - L.SOLID_MASKS)
    return (L.TABLES_SOLID_ADDR, bytes(block) + masks)


def level(assets, n, pgz):
    lv = os.path.join(assets, f"level{n}")
    return pack([(L.TILES_ADDR, _fit(f"level {n} tiles", _read(lv, "tiles.bin"), L.TILES_SIZE)),
                 (L.MAP_COPY_ADDR, _fit(f"level {n} map", _read(lv, "map_f256.bin"), L.MAP_SIZE)),
                 (L.LEVEL_SPRITES_ADDR, _fit(f"level {n} sprites", _read(lv, "level_sprites_f256.bin"), L.LEVEL_SPRITES_SIZE)),
                 solid(assets, n)] + tables(pgz))
