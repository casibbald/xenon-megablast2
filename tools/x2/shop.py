"""The shop's pictures and tables (docs/REVERSE_ENGINEERING.md, "The shop").

Addresses are those of the main program loaded at $400.  The shop's screen is put
together here as the original puts it together at $10520; what moves on it is exported
as rectangles of pixels and, for what has to lie over other things, as sprite cells.
"""
import os
import random
import struct

from PIL import Image

from . import gfx
from .export import _array

BASE = gfx.MAIN_BASE
PALETTE = 0x1FB72
END_PALETTE = 0x10844
TILE_A, TILE_B = 0x171E0, 0x17510            # the two halves of a monitor, 41 x 41 apart ($1054C)
PIECES = 0x10966                             # the frame round the right-hand windows and the panel below
SLOTS = 0x120F2                              # 20 monitors: +2 x, +4 y
TV = 0x120C6                                 # nine frames of a monitor's cover going up
BLANK = 0x12D48                              # a monitor that is on
WINDOW = (215, 9, 96, 96)                    # the shopkeeper's window ($11F6E leaves 7 pixels left, 9 right of 112)
TEXT = (215, 114, 96, 68)                    # the window he talks in
HEAD, CHEST, MOUTH, MOUTHS = 0x1A862, 0x1B3C2, 0x1B5F2, 4      # 52 rows at line 9, 10 at 95, 34 at 61
DOOR_UP, DOOR_DOWN, DOOR_ROWS = 0x1D3B2, 0x1DC72, 40
SHUTTER, SHUTTER_ROWS = 0x1E532, 68
FONT, FONT_CHARS = 0x1F412, 59               # 4 x 8, from the space on
DIGITS = 0x2C3A2                             # 8 x 8, the status panel's
ROLLERS = (0x12BA0, 0x12C0A)
MARKS = (0x12C74, 0x12CDE)                   # under a monitor: not chosen, chosen
BUTTONS = (0x1663C, 0x15F7C, 0x1687C, 0x161BC, 0x16ABC, 0x163FC)    # exit, buy, sell: each off, on
EYES = (0x16CFC, 0x16DA2)                    # shut: left at (247, 41), right at (263, 41)
BROWS = (0x16E48, 0x16F84)                   # raised: left at (245, 35), right at (263, 35)
HANDS = (0x17C50, 0x179C0, 0x17EE0)
EDGES = (0x12640, 0x12740, 0x127F0, 0x128F0, 0x129F0, 0x12AA0)     # the doors' edges: upper three, lower three
LIGHTS = 0x124A4                             # seven things in his window that never stop: x, y, list of frames
NAMES, GFX, PRICES, ROOM = 0x10EAC, 0x10F10, 0x10F7C, 0x10E92
ITEMS = 25
OUT_OF_STOCK, MORE = 26, 27
# What the port's game can deliver.  The rest are weapons and extras it does not have
# yet: they are in the shop as "out of stock".
STOCK = (2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 21, 22, 23, 24)   # (the laser, 18, and the drone, 19, work in the game, but their pictures do not fit the shop's memory yet)
TEXTS = (("SELL", 0x1243C), ("BUY", 0x1245A), ("NO_ROOM", 0x10FAE), ("NO_STOCK", 0x1118C), ("CASH", 0x111B3),
         ("ELSE", 0x111C8), ("PAID", 0x11314), ("PAY", 0x114AE), ("COST", 0x114BC), ("POWER", 0x1163C),
         ("BASEMENT", 0x125C4), ("MUST_GO", 0x125E8), ("LAST", 0x125FB), ("END1", 0x10864), ("END2", 0x1087F),
         ("END3", 0x108A6), ("ENOUGH", 0x77F2))
ADVICE = (0x5097A, 0x513DA, 0x51280, 0x51542, 0x517E8)   # in each level: four moves of a text's address to $CF2...


def _w(d, a):
    return struct.unpack_from(">H", d, a - BASE)[0]


def _l(d, a):
    return struct.unpack_from(">I", d, a - BASE)[0]


def _str(d, a, base=BASE):
    return d[a - base:d.index(b"\0", a - base)].decode("ascii")


def _frames(d, a):
    """A list of frames as the original keeps them: longs, 0 followed by where to go on."""
    out, at = [], {}
    while a not in at:
        v = _l(d, a)
        if v == 0:
            a = _l(d, a + 4)
            continue
        at[a] = len(out)
        out.append(v)
        a += 4
    return out, at[a]


class Screen:
    def __init__(self):
        self.px = [[0] * 320 for _ in range(200)]

    def sprite(self, d, a, x, y):
        f = gfx.sprite_frame(d, a - BASE)
        if f is None:
            raise ValueError(f"no sprite frame at ${a:X}")
        x -= f["hot"][0]
        y -= f["hot"][1]
        for r, row in enumerate(f["rows"]):
            for c, p in enumerate(row):
                if p is not None and 0 <= x + c < 320 and 0 <= y + r < 200:
                    self.px[y + r][x + c] = p
        return f

    def raw(self, d, a, x, y, groups, rows, edges=False):
        """Rows of 16-pixel groups as the screen has them; `edges`: as $11F6E draws."""
        for r in range(rows):
            for g in range(groups):
                px = gfx.chunky(struct.unpack_from(">4H", d, a - BASE + (r * groups + g) * 8), 4)
                for i in range(16):
                    if not (edges and ((g == 0 and i < 7) or (g == groups - 1 and i >= 7))):
                        self.px[y + r][x + g * 16 + i] = px[i]

    def rect(self, x, y, w, h):
        return bytes(p for row in self.px[y:y + h] for p in row[x:x + w])

    def copy(self):
        s = Screen()
        s.px = [row[:] for row in self.px]
        return s

    def image(self, pal):
        img = Image.new("RGB", (320, 200))
        img.putdata([pal[p] for row in self.px for p in row])
        return img


def _opaque(d, a):
    """A sprite frame without holes, as a rectangle."""
    f = gfx.sprite_frame(d, a - BASE)
    w = f["width"]
    if any(p is None for row in f["rows"] for p in row[:w]):
        raise ValueError(f"the frame at ${a:X} has holes")
    return w, f["height"], bytes(p for row in f["rows"] for p in row[:w])


def _cell(f, size, left, top):
    """A sprite cell: 0 is see-through, a pixel of colour 0 is colour 16."""
    if left < 0 or top < 0 or left + f["width"] > size or top + f["height"] > size:
        raise ValueError("a frame does not fit its cell")
    out = bytearray(size * size)
    for y, row in enumerate(f["rows"]):
        for x, p in enumerate(row[:f["width"]]):
            if p is not None:
                out[(top + y) * size + left + x] = p or 16
    return bytes(out)


def _glyphs(d, a, n, width):
    """8 rows of four plane bytes: 8 pixels, of which the font uses the left `width`."""
    out = []
    for i in range(n):
        g = bytearray()
        for r in range(8):
            px = gfx.chunky([b << 8 for b in d[a - BASE + i * 32 + r * 4:a - BASE + i * 32 + r * 4 + 4]], 4)[:8]
            if any(px[width:]):
                raise ValueError("a glyph is wider than expected")
            g += bytes(px[:width])
        out.append(bytes(g))
    return out


class Blob:
    """Rectangles and cells, each at a place of its own in the shop's memory."""

    def __init__(self, ranges):
        self.free = [list(r) for r in ranges]
        self.pieces = []

    def add(self, data, align=1):
        for r in self.free:
            at = (r[0] + align - 1) // align * align
            if at + len(data) <= r[1]:
                r[0] = at + len(data)
                self.pieces.append((at, bytes(data)))
                return at
        raise ValueError("the shop's pictures do not fit its memory (tools/x2/layout.py)")

    def room(self):
        return sum(r[1] - r[0] for r in self.free)


def export(main_img, levels, outdir, src, layout):
    """levels: the five level modules.  Returns a report."""
    os.makedirs(outdir, exist_ok=True)
    d = main_img
    pal = gfx.palette_at(d, PALETTE - BASE)
    slots = [(_w(d, SLOTS + 16 * i + 2), _w(d, SLOTS + 16 * i + 4)) for i in range(20)]

    # ---- the screen as $10520 builds it, with every monitor's cover down
    s = Screen()
    for y in range(0, 0xA4, 0x29):
        for x in range(0, 0xCD, 0x29):
            s.sprite(d, TILE_A, x, y)
            s.sprite(d, TILE_B, x, y)
    a = PIECES
    while _l(d, a):
        off, w, h = struct.unpack_from(">3H", d, a - BASE + 4)
        s.raw(d, _l(d, a), off % 160 // 8 * 16, off // 160, w + 1, h + 1)
        a += 10
    for x, y in slots:
        s.sprite(d, _l(d, TV), x, y)
    wx, wy, ww, wh = WINDOW
    s.raw(d, HEAD, 208, 9, 7, 52, True)
    s.raw(d, MOUTH, 208, 61, 7, 34, True)
    s.raw(d, CHEST, 208, 95, 7, 10, True)
    for row in s.px[TEXT[1]:TEXT[1] + TEXT[3]]:                     # $10A9A
        row[TEXT[0]:TEXT[0] + TEXT[2]] = [0] * TEXT[2]

    blob = Blob(layout.SHOP_DATA)
    defs, tables = [], []

    def rect(name, data, comment=""):
        at = blob.add(data)
        defs.append((name, at, comment))
        return at

    # ---- monitors
    tv = [_opaque(d, _l(d, TV + 4 * i)) for i in range(9)]
    if any(w != 32 for w, _h, _p in tv) or [h for _w, h, _p in tv] != [28 - 3 * i for i in range(9)]:
        raise ValueError("the monitors' covers are not 32 wide and 28, 25 .. 4 high")
    tv_at = [blob.add(p) for _w, _h, p in tv]
    bw, bh, blank = _opaque(d, BLANK)
    if (bw, bh) != (32, 28):
        raise ValueError("a monitor that is on is not 32 x 28")
    rect("X2_SHOP_BLANK", blank, "a monitor that is on, 32 x 28")
    rnd = random.Random(2)
    noise = bytearray()
    for _ in range(layout.SHOP_NOISE_ROWS):   # $12232: a random word a row, in colour 7, the same in every 16 pixels
        word = rnd.getrandbits(16)
        noise += bytes(7 if word >> (15 - i % 16) & 1 else 0 for i in range(48))
    rect("X2_SHOP_NOISE", noise, f"48 x {layout.SHOP_NOISE_ROWS}: rows of interference")

    # the mark under a monitor: the same picture under every one, and "not chosen" is what the screen starts with
    marks = []
    for which in (0, 1, 2):
        t = s.copy()
        if which:
            t.sprite(d, MARKS[1], slots[0][0] + 10, slots[0][1] + 31)
        if which != 1:
            t.sprite(d, MARKS[0], slots[0][0] + 10, slots[0][1] + 31)
        marks.append(t.rect(slots[0][0] + 8, slots[0][1] + 28, 17, 9))
    if marks[0] != marks[2]:
        raise ValueError("taking the mark away leaves something of it")
    for x, y in slots:
        t = s.copy()
        t.sprite(d, MARKS[0], x + 10, y + 31)
        if t.rect(x + 8, y + 28, 17, 9) != marks[0]:
            raise ValueError("the marks under the monitors differ")
    rect("X2_SHOP_MARK_OFF", marks[0], "17 x 9 at a monitor's (8, 28)")
    rect("X2_SHOP_MARK_ON", marks[1])
    buttons = [_opaque(d, a) for a in BUTTONS]
    if any((w, h) != (32, 28) for w, h, _p in buttons):
        raise ValueError("a button is not 32 x 28")
    button_at = [blob.add(p) for _w, _h, p in buttons]

    # ---- the shopkeeper
    mouths = []
    for i in range(MOUTHS):
        t = s.copy()
        t.raw(d, MOUTH + i * 34 * 56, 208, 61, 7, 34, True)
        mouths.append(t.rect(wx, 61, ww, 34))
    cols = [c for c in range(ww) if any(m[r * ww + c] != mouths[0][r * ww + c] for m in mouths for r in range(34))]
    rows = [r for r in range(34) if any(m[r * ww + c] != mouths[0][r * ww + c] for m in mouths for c in range(ww))]
    mx, my, mw, mh = wx + cols[0], 61 + rows[0], cols[-1] - cols[0] + 1, rows[-1] - rows[0] + 1
    mouth_at = [blob.add(bytes(m[(my - 61 + r) * ww + mx - wx + c] for r in range(mh) for c in range(mw))) for m in mouths]
    eyes = [_opaque(d, a) for a in EYES]
    brows = [_opaque(d, a) for a in BROWS]
    if [e[:2] for e in eyes] != [(16, 15)] * 2 or [b[:2] for b in brows] != [(18, 15)] * 2:
        raise ValueError("his eyelids or eyebrows are not the size expected")
    eye_at = [blob.add(e[2]) for e in eyes]
    brow_at = [blob.add(b[2]) for b in brows]
    lights = []
    a = LIGHTS
    for i in range(7):
        x, y, frames = _w(d, a), _w(d, a + 2), _frames(d, _l(d, a + 4))
        a += 8
        f0 = gfx.sprite_frame(d, frames[0][0] - BASE)
        w, h = f0["width"], f0["height"]
        pictures = b""
        for fa in frames[0]:
            f = gfx.sprite_frame(d, fa - BASE)
            if (f["width"], f["height"], f["hot"]) != (w, h, f0["hot"]):
                raise ValueError("a light's frames differ in size")
            t = s.copy()
            t.sprite(d, fa, x, y)
            pictures += t.rect(x - f0["hot"][0], y - f0["hot"][1], w, h)
        x, y = x - f0["hot"][0], y - f0["hot"][1]
        if w * h * len(frames[0]) > 0xFFFF or not (wx <= x and x + w <= wx + ww and wy <= y and y + h <= wy + wh):
            raise ValueError("a light is not inside his window")
        if x < mx + mw and mx < x + w and y < my + mh and my < y + h:
            raise ValueError("a light is where his mouth moves")
        if x < 281 and 245 < x + w and y < 56 and 35 < y + h:
            raise ValueError("a light is where his eyes are")
        lights.append((blob.add(pictures), x, y, w, h, len(frames[0]), frames[1]))

    def window(a, rows):
        t = Screen()
        t.raw(d, a, 208, 0, 7, rows)
        return t.rect(wx, 0, ww, rows)

    rect("X2_SHOP_DOOR_UP", window(DOOR_UP, DOOR_ROWS), f"96 x {DOOR_ROWS}: the upper door of his window")
    rect("X2_SHOP_DOOR_DOWN", window(DOOR_DOWN, DOOR_ROWS))
    rect("X2_SHOP_SHUTTER", window(SHUTTER, SHUTTER_ROWS), f"96 x {SHUTTER_ROWS}: the shutter of the window he talks in")
    rollers = [_opaque(d, a) for a in ROLLERS]
    if any((w, h) != (16, 9) for w, h, _p in rollers):
        raise ValueError("a roller is not 16 x 9")
    roller_at = [blob.add(p) for _w, _h, p in rollers]
    roller_hot = gfx.sprite_frame(d, ROLLERS[0] - BASE)["hot"]

    # ---- text
    font = _glyphs(d, FONT, FONT_CHARS, 4)
    if any(any(g[28:]) for g in font):
        raise ValueError("a letter uses its eighth row, which the next line would cover")
    rect("X2_SHOP_FONT", b"".join(g[:28] for g in font), "4 x 7 a character, from the space on")
    rect("X2_SHOP_DIGITS", b"".join(_glyphs(d, DIGITS, 10, 8)), "8 x 8 a digit")

    # ---- sprite cells
    cells16, cells32 = [], []

    def cell16(f, left, top):
        cells16.append(_cell(f, 16, left, top))
        return len(cells16) - 1

    frame_ids, frames, anims, anim_start, anim_loop = {}, [], [], [], []
    for item in range(1, MORE + 1):
        if item <= ITEMS and item not in STOCK:
            anim_start.append(0)
            anim_loop.append(0)
            continue
        lst, loop = _frames(d, _l(d, GFX + 4 * (item - 1)))
        anim_start.append(len(anims))
        anim_loop.append(loop)
        for fa in lst:
            if fa not in frame_ids:
                f = gfx.sprite_frame(d, fa - BASE)
                w, h = f["width"], f["height"]
                if w <= 16 and h <= 16:
                    frame_ids[fa] = cell16(f, 8 - w // 2, 8 - (h + 1) // 2)
                else:
                    cells32.append(_cell(f, 32, 16 - w // 2, 16 - (h + 1) // 2))
                    frame_ids[fa] = 0x80 | (len(cells32) - 1)
            anims.append(frame_ids[fa])
        anims.append(0xFF)
    edge_cells = []
    for a in EDGES:
        f = gfx.sprite_frame(d, a - BASE)
        if (f["width"], f["height"]) not in ((32, 12), (32, 8)) or f["hot"][0]:
            raise ValueError("an edge of a door is not 32 wide and 12 or 8 high")
        for half in (0, 1):
            part = dict(f, width=16, rows=[row[half * 16:half * 16 + 16] for row in f["rows"]])
            edge_cells.append(cell16(part, 0, 0))
    edge_hot = [gfx.sprite_frame(d, a - BASE)["hot"][1] for a in EDGES]
    # for the one step at which the edges are half under the bars: the upper ones without
    # their top 4 rows, the lower ones without their last 4 (they are 12 and 8 high, the
    # lower ones drawn 11 and 7 above the line they are given)
    for i, a in enumerate(EDGES):
        f = gfx.sprite_frame(d, a - BASE)
        h = f["height"]
        keep = range(4, h) if i < 3 else range(0, 8 - (11 - f["hot"][1]))
        for half in (0, 1):
            part = dict(f, width=16, rows=[[p if r in keep else None for p in row[half * 16:half * 16 + 16]]
                                           for r, row in enumerate(f["rows"])])
            edge_cells.append(cell16(part, 0, 0))
    hand_cells = []
    for a in HANDS:
        f = gfx.sprite_frame(d, a - BASE)
        if (f["width"], f["height"], f["hot"]) != (29, 32, (0, 31)):
            raise ValueError("his hand is not 29 x 32 with its mark at its lower left")
        cells32.append(_cell(f, 32, 0, 0))
        hand_cells.append(len(cells32) - 1)
    cells32.append(bytes(1024))               # where the part of the hand that shows is put
    cells16_at = blob.add(b"".join(cells16), 256)
    cells32_at = blob.add(b"".join(cells32), 1024)

    # ---- tables
    names = [_str(d, _l(d, NAMES + 4 * i)) for i in range(ITEMS)]
    prices = [_w(d, PRICES + 2 * i) for i in range(ITEMS)]
    texts = [(name, _str(d, a)) for name, a in TEXTS]
    advice = []
    for n, a in enumerate(ADVICE):
        lv = levels[n]
        for i in range(4):
            op, text, to = struct.unpack_from(">HIH", lv, a - 0x4F000 + 8 * i)
            if op != 0x21FC or to != (0xCF2, 0xCF6, 0xCFE, 0xD02)[i]:
                raise ValueError(f"level {n + 1} does not set its advice where expected")
            advice.append(_str(lv, text, 0x4F000))

    # what he says is kept with the pictures: the code reads it from there a text at a time
    strings, where = bytearray(), {}

    def text_at(t):
        if t not in where:
            where[t] = len(strings)
            strings.extend(t.encode("ascii") + b"\0")
        return where[t]

    name_at = [text_at(t) for t in names]
    said_at = [text_at(t) for _n, t in texts]
    advice_at = [text_at(t) for t in advice]
    longest = max(len(t) for t in where)
    strings_at = blob.add(bytes(strings))
    if any(anim_loop):
        raise ValueError("a monitor's list of frames does not go on from its start")

    with open(os.path.join(outdir, "picture.bin"), "wb") as fh:
        fh.write(s.rect(0, 0, 320, 200))
    with open(os.path.join(outdir, "pieces.bin"), "wb") as fh:
        for at, data in sorted(blob.pieces):
            fh.write(struct.pack("<II", at, len(data)) + data)
    sheet = Image.new("RGB", (320, 200 + 40), (64, 0, 64))
    sheet.paste(s.image(pal), (0, 0))
    for i, c in enumerate(cells16[:20]):
        img = Image.new("RGB", (16, 16))
        img.putdata([pal[p & 15] if p else (64, 0, 64) for p in c])
        sheet.paste(img, (i * 16, 204))
    sheet.save(os.path.join(outdir, "preview.png"))

    L = ["/* Generated by tools/export_assets.py - do not edit, do not commit. */",
         "#ifndef X2_GEN_SHOP_H", "#define X2_GEN_SHOP_H", "",
         f"#define X2_SHOP_ITEMS        {ITEMS}",
         f"#define X2_SHOP_OUT_OF_STOCK {OUT_OF_STOCK}      /* what a monitor shows for an item that cannot be had */",
         f"#define X2_SHOP_MORE         {MORE}      /* and for the rest of the list */",
         f"#define X2_SHOP_NOISE_ROWS   {layout.SHOP_NOISE_ROWS}",
         f"#define X2_SHOP_MOUTH_X      {mx}",
         f"#define X2_SHOP_MOUTH_Y      {my}",
         f"#define X2_SHOP_MOUTH_W      {mw}",
         f"#define X2_SHOP_MOUTH_H      {mh}",
         f"#define X2_SHOP_ROLLER_DX    {-roller_hot[0]}      /* a roller's corner from where it is put ($10A78) */",
         f"#define X2_SHOP_ROLLER_DY    {-roller_hot[1]}",
         f"#define X2_SHOP_CELLS16      0x{cells16_at:05x}ul      /* sprite cells of 16 x 16, 256 bytes each */",
         f"#define X2_SHOP_CELLS32      0x{cells32_at:05x}ul      /* and of 32 x 32, 1024 bytes each */",
         f"#define X2_SHOP_HAND_CELL    {hand_cells[0]}      /* three frames of his hand, then the one made up for showing */",
         f"#define X2_SHOP_EDGE_CELL    {edge_cells[0]}      /* 12 halves of the doors' edges, then the same 12 for the step under the bars */",
         f"#define X2_SHOP_STRINGS      0x{strings_at:05x}ul      /* what he says: texts that end with a 0 */",
         f"#define X2_SHOP_LONGEST      {longest}      /* characters in the longest of them */", ""]
    L += [f"#define {name:<20} 0x{at:05x}ul" + (f"      /* {c} */" if c else "") for name, at, c in defs]
    L += [""] + [f"#define X2_SHOP_TEXT_{name:<9} {i}" for i, (name, _t) in enumerate(texts)]
    L += ["", "/* by item, from 1 */"]
    L += _array("uint16_t", "x2_shop_prices", prices, 13)
    L += ["/* where in X2_SHOP_STRINGS: an item's name */"]
    L += _array("uint16_t", "x2_shop_names", name_at, 13)
    L += ["/* what the port's game can deliver: the others are out of stock */"]
    L += _array("uint8_t", "x2_shop_stock", [1 if i + 1 in STOCK else 0 for i in range(ITEMS)], 25)
    L += ["/* the frames a monitor shows for an item, the out-of-stock sign and the more sign:",
          " * where each list starts in x2_shop_anims; from its end (0xff) it goes on from its start */"]
    L += _array("uint8_t", "x2_shop_anim_start", anim_start, 14)
    L += ["/* a frame is a 16 x 16 cell, or with 0x80 a 32 x 32 one */"]
    L += _array("uint8_t", "x2_shop_anims", anims, 24)
    L += ["/* X2_SHOP_TEXT_* */"]
    L += _array("uint16_t", "x2_shop_texts", said_at, 17)
    L += ["/* advice, by level: two for the shop half-way, two for the one at the end ($CF2, $CFE) */"]
    L += _array("uint16_t", "x2_shop_advice", advice_at, 4)
    L += ["/* the things in his window that never stop: their frames one after another, each w x h */",
          "struct x2_shop_light { uint32_t at; uint16_t x; uint8_t y, w, h, frames, loop; };",
          "static const struct x2_shop_light x2_shop_lights[7] = {"]
    L += ["\t{0x%05xul, %d, %d, %d, %d, %d, %d}," % l for l in lights] + ["};"]
    L += _array("uint32_t", "x2_shop_tv", [f"0x{a:05x}ul" for a in tv_at], 9)
    L += ["/* exit, buy, sell: each not chosen, chosen; 32 x 28 */"]
    L += _array("uint32_t", "x2_shop_buttons", [f"0x{a:05x}ul" for a in button_at], 6)
    L += _array("uint32_t", "x2_shop_mouths", [f"0x{a:05x}ul" for a in mouth_at], 4)
    L += ["/* shut eyes, 16 x 15, and raised brows, 18 x 15: left, right */"]
    L += _array("uint32_t", "x2_shop_eyes", [f"0x{a:05x}ul" for a in eye_at], 2)
    L += _array("uint32_t", "x2_shop_brows", [f"0x{a:05x}ul" for a in brow_at], 2)
    L += _array("uint32_t", "x2_shop_rollers", [f"0x{a:05x}ul" for a in roller_at], 2)
    L += ["/* how far above the line it is given each edge of a door is drawn */"]
    L += _array("uint8_t", "x2_shop_edge_up", edge_hot, 6)
    L += ["/* red, green, blue of the 16 colours, 0..7 each; and of the screen after the last shop ($10844) */"]
    L += _array("uint8_t", "x2_shop_palette", [(w >> sh) & 7 for w in struct.unpack_from(">16H", d, PALETTE - BASE) for sh in (8, 4, 0)], 12)
    L += _array("uint8_t", "x2_shop_end_palette", [(w >> sh) & 7 for w in struct.unpack_from(">16H", d, END_PALETTE - BASE) for sh in (8, 4, 0)], 12)
    L += ["", "#endif"]
    with open(os.path.join(src, "gen_shop.h"), "w") as fh:
        fh.write("\n".join(L) + "\n")
    return dict(shop_bytes=sum(len(p) for _a, p in blob.pieces), shop_room_left=blob.room(), shop_cells=(len(cells16), len(cells32)),
                shop_mouth=(mx, my, mw, mh))
