"""Graphics decoders: ST bitplanes, intro images/font, level tiles and maps, sprite frames."""
import struct

from PIL import Image

LEVEL_BASE = 0x4F000
MAIN_BASE = 0x400
INTRO_BASE = 0x40000
MAIN_PALETTE_ADDR = 0x86FA
MAIN_SPRITES_START = 0xA000   # first address scanned for sprite frames in the main program
TRANSPARENT = (255, 0, 255)
MAP_ROWS = 300


def st_rgb(word):
    """ST colour word 0x0RGB (3 bits per gun) -> (r, g, b)."""
    return tuple(((word >> s) & 7) * 255 // 7 for s in (8, 4, 0))


def palette_at(d, off):
    return [st_rgb(w) for w in struct.unpack_from(">16H", d, off)]


def chunky(words, planes):
    """One 16-pixel group of interleaved plane words -> 16 colour indices."""
    return [sum(((words[p] >> b) & 1) << p for p in range(planes)) for b in range(15, -1, -1)]


def planar_image(d, off, width, height, planes, pal):
    """Rows of (width/16) groups of `planes` words - the standard ST screen layout."""
    img = Image.new("RGB", (width, height))
    px = img.load()
    cols = (width + 15) // 16
    for y in range(height):
        for c in range(cols):
            ws = struct.unpack_from(f">{planes}H", d, off + (y * cols + c) * planes * 2)
            for b, ci in enumerate(chunky(ws, planes)):
                if c * 16 + b < width:
                    px[c * 16 + b, y] = pal[ci]
    return img


# ---------------------------------------------------------------- level modules
def level_header(d):
    """Level module header at $4F000: object data, map, tile base, 16-colour palette."""
    objects, map_ptr, tile_base = struct.unpack_from(">3I", d, 0)
    pal_ptr = struct.unpack_from(">I", d, 0x1C)[0]
    return dict(objects=objects, map=map_ptr, tile_base=tile_base, palette=pal_ptr)


def tile(d, hdr, word, pal, backdrop=(0, 0, 0)):
    """Decode one 16x16 background tile from its map word.

    word > 0  : opaque, 16 rows x 4 plane words at tile_base + word*16
    bit 15 set: masked over the star layer, 16 rows x (mask long, planes 0/1 long, planes 2/3 long)
    """
    img = Image.new("RGB", (16, 16), backdrop)
    if word == 0:
        return img
    px = img.load()
    o = hdr["tile_base"] - LEVEL_BASE + (word & 0x7FFF) * 16
    for y in range(16):
        if word & 0x8000:
            m0, m1, p0, p1, p2, p3 = struct.unpack_from(">6H", d, o + y * 12)
            cols = chunky((p0, p1, p2, p3), 4)
            keep = chunky((m0 & m1,), 1)
            for x in range(16):
                if not keep[x] or cols[x]:
                    px[x, y] = pal[cols[x]]
        else:
            for x, ci in enumerate(chunky(struct.unpack_from(">4H", d, o + y * 8), 4)):
                px[x, y] = pal[ci]
    return img


def level_map(d, hdr):
    """Map words: MAP_ROWS rows of 20, stored top of level first (the game scrolls upwards
    through it, so the last row is where the level starts)."""
    o = hdr["map"] - LEVEL_BASE
    words = struct.unpack_from(f">{MAP_ROWS * 20}H", d, o)
    return [list(words[i:i + 20]) for i in range(0, len(words), 20)]


def render_level(d):
    """Full background map and tile sheet for one level module."""
    hdr = level_header(d)
    pal = palette_at(d, hdr["palette"] - LEVEL_BASE)
    limit = (len(d) - (hdr["tile_base"] - LEVEL_BASE)) // 16
    rows = level_map(d, hdr)
    cache = {}

    def get(w):
        if w not in cache:
            ok = (w & 0x7FFF) < limit - 12
            cache[w] = tile(d, hdr, w if ok else 0, pal)
        return cache[w]

    full = Image.new("RGB", (320, len(rows) * 16))
    for y, row in enumerate(rows):
        for x, w in enumerate(row):
            full.paste(get(w), (x * 16, y * 16))
    used = sorted(w for w in cache if w)
    sheet = Image.new("RGB", (16 * 17, ((len(used) + 15) // 16) * 17), TRANSPARENT)
    for i, w in enumerate(used):
        sheet.paste(cache[w], ((i % 16) * 17, (i // 16) * 17))
    return dict(header=hdr, palette=pal, rows=rows, map_image=full, tile_sheet=sheet, tile_words=used)


# ---------------------------------------------------------------- sprites
def sprite_frame(d, o):
    """Sprite frame: words x-hotspot, y-hotspot, width, height-1, then per row five groups
    of `cols` words (cols = 16-pixel columns): plane 0, plane 1, plane 2, plane 3, mask.
    A mask bit set means the background shows through."""
    if o + 8 > len(d):
        return None
    xo, yo, w, hm1 = struct.unpack_from(">4h", d, o)
    if not (1 <= w <= 320 and 0 <= hm1 < 200 and -160 <= xo <= 160 and -160 <= yo <= 160):
        return None
    cols, h = ((w - 1) >> 4) + 1, hm1 + 1
    size = 8 + cols * 10 * h
    if o + size > len(d):
        return None
    rows = []
    for y in range(h):
        ws = struct.unpack_from(f">{cols * 5}H", d, o + 8 + y * cols * 10)
        row = []
        for c in range(cols):
            p0, p1, p2, p3, m = (ws[k * cols + c] for k in range(5))
            if (p0 | p1 | p2 | p3) & m:
                return None  # real frames never have data under the mask
            ci = chunky((p0, p1, p2, p3), 4)
            keep = chunky((m,), 1)
            row += [None if keep[x] else ci[x] for x in range(16)]
        rows.append(row)
    return dict(offset=o, hot=(xo, yo), width=w, height=h, size=size, rows=rows, box=frame_box(d, o))


def frame_box(d, o):
    """The four words in front of a sprite frame: x, y, width, height of its collision
    box relative to the frame's top-left corner ($3D58).  Zeros if they are not a box."""
    if o < 8:
        return (0, 0, 0, 0)
    bx, by, bw, bh = struct.unpack_from(">4h", d, o - 8)
    return (bx, by, bw, bh) if 0 <= bx < 128 and 0 <= by < 128 and 0 < bw < 256 and 0 < bh < 256 else (0, 0, 0, 0)


def shot_frame(d, o):
    """Pre-shifted two-plane sprite used for shots (draw routine $1CD6): words x-hotspot,
    y-hotspot, rows-1, then 16 offsets, one per horizontal shift.  The shift-0 copy is
    rows x (plane 0 word, plane 1 word); drawn pixels use colours 4..7 (plane 2 forced on)."""
    xo, yo, rm1 = struct.unpack_from(">3h", d, o)
    off = struct.unpack_from(">h", d, o + 6)[0]
    if not (0 <= rm1 < 32 and 0 < off < 0x400):
        return None
    rows = []
    for y in range(rm1 + 1):
        p0, p1 = struct.unpack_from(">2H", d, o + off + y * 4)
        ci = chunky((p0, p1), 2)
        rows.append([None if c == 0 else 4 + c for c in ci])
    return dict(offset=o, hot=(xo, yo), width=16, height=rm1 + 1, size=0, rows=rows, box=(0, 0, 0, 0))


def scan_sprites(d, start=0, end=None):
    """Heuristic scan for sprite frames (the game addresses them through per-object tables)."""
    out, o, end = [], start, len(d) if end is None else end
    while o < end:
        f = sprite_frame(d, o)
        if f and f["width"] >= 4 and f["height"] >= 2 and sum(p is not None for r in f["rows"] for p in r) >= 6:
            out.append(f)
            o += f["size"]
        else:
            o += 2
    return out


def sprite_image(f, pal):
    img = Image.new("RGBA", (len(f["rows"][0]), f["height"]), (0, 0, 0, 0))
    px = img.load()
    for y, row in enumerate(f["rows"]):
        for x, p in enumerate(row):
            if p is not None:
                px[x, y] = pal[p] + (255,)
    return img


def sprite_sheet(frames, pal, per_row=16):
    cw = max(len(f["rows"][0]) for f in frames) + 2
    ch = max(f["height"] for f in frames) + 2
    sheet = Image.new("RGBA", (per_row * cw, ((len(frames) + per_row - 1) // per_row) * ch), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        sheet.paste(sprite_image(f, pal), ((i % per_row) * cw + 1, (i // per_row) * ch + 1))
    return sheet


# ---------------------------------------------------------------- intro
INTRO_PALETTE_ADDR = 0x40A5C
INTRO_FONT_ADDR, INTRO_FONT_CHARS_ADDR = 0x42022, 0x416C9
# 2-plane logos used by the zoom routine: (address, width, height)
INTRO_LOGOS_2BPP = {"logo_43c8a": (0x43C8A, 64, 133), "logo_4347e": (0x4347E, 80, 103),
                    "logo_42e2a": (0x42E2A, 80, 81), "logo_42722": (0x42722, 96, 75)}
INTRO_PICTURE_4BPP = (0x4804A, 320, 94)


def intro_images(intro):
    pal = palette_at(intro, INTRO_PALETTE_ADDR - INTRO_BASE)
    out = {}
    for name, (addr, w, h) in INTRO_LOGOS_2BPP.items():
        out[name] = planar_image(intro, addr - INTRO_BASE, w, h, 2, pal)
    addr, w, h = INTRO_PICTURE_4BPP
    out["picture_4804a"] = planar_image(intro, addr - INTRO_BASE, w, h, 4, pal)
    chars = intro[INTRO_FONT_CHARS_ADDR - INTRO_BASE:].split(b"\0")[0]
    font = Image.new("RGB", (len(chars) * 17, 16))
    for i in range(len(chars)):
        font.paste(planar_image(intro, INTRO_FONT_ADDR - INTRO_BASE + i * 64, 16, 16, 2, pal), (i * 17, 0))
    out["font_16x16_2bpp"] = font
    return out
