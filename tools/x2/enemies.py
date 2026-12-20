"""Attack waves: trigger tables, wave definitions, animation tables and flight paths.

Enemies in the original are data driven (see docs/REVERSE_ENGINEERING.md, "Enemies"):
a level module carries a trigger table, one definition per wave type and a block of
flight-path scripts; the main program supplies the spawner ($3B18), the standard enemy
routines and the capsule wave (type 0).  Everything here is converted to flat tables
with indexes instead of 68000 pointers.
"""
import re
import struct

from . import gfx

MAIN, LEVEL = gfx.MAIN_BASE, gfx.LEVEL_BASE

# routines a definition may name (either the main program's address or its $E.. vector)
UPDATE_PATH = {0xE1E, 0x9A40}        # animate, follow the flight path, maybe shoot
UPDATE_FOLLOW = {0xE36, 0x613E}      # animate and stay on the first part of the object
HIT_SINGLE = {0xE2A, 0x6240}
HIT_PARTS = {0xE30, 0x6160}
HIT_CAPSULE = {0x3EEC}
ANIM_LOOP = {0xE3C, 0x34EA}
ANIM_END = {0xE42, 0x34FA}

A_LOOP, A_END, A_HOLD = 0xFFFF, 0xFFFE, 0xFFFD      # animation terminators in the flat table
F_BIG, F_PARTS, F_FOLLOW, F_CAPSULE, F_UNSUPPORTED = 1, 2, 4, 8, 0x80
NO_DEF = 0xFF

PICKUP_TABLE, PICKUPS = 0x3F96, 19   # what a capsule releases: object type, animation ($3EEC)
BUBBLE_SMALL, BUBBLE_BIG = 0x2E9E, 0x2E3E   # animations of the 50 and 100 credit bubbles ($62CE)
SHIP_EXPLOSION = 0x2F50              # animation the ship plays when it is destroyed ($6536)
CAPSULE_DEF = 0x3ADA                 # main program: definition used by wave type 0
EXPLOSION_SMALL, EXPLOSION_BIG = 0x2EFE, 0x2F2A
SINE_TABLE, SINE_LEN = 0x9C80, 320   # sine, amplitude 64, 256 steps per turn (+64 for cosine)
BULLET_DX, BULLET_DY = 0x4140, 0x4160


class Converter:
    def __init__(self, main_img, level_img, frame_ids):
        self.main, self.level, self.frame_ids = main_img, level_img, frame_ids
        self.anims, self.anim_at, self.missing_frames, self.notes = [], {}, set(), []

    def _img(self, addr):
        return (self.level, LEVEL) if addr >= LEVEL else (self.main, MAIN)

    def _u32(self, addr):
        img, base = self._img(addr)
        return struct.unpack_from(">I", img, addr - base)[0]

    def _u16(self, addr):
        img, base = self._img(addr)
        return struct.unpack_from(">H", img, addr - base)[0]

    def frame(self, ptr):
        if ptr not in self.frame_ids:
            self.missing_frames.add(ptr)
            return 0
        return self.frame_ids[ptr]

    def anim(self, addr):
        """Index of the animation table at `addr` in the flat table (pairs of words:
        frame, ticks; closed by A_LOOP + target index, A_END or A_HOLD)."""
        if addr in self.anim_at:
            return self.anim_at[addr]
        p = addr
        while self._u32(p):
            self.anim_at[p] = len(self.anims) // 2
            self.anims += [self.frame(self._u32(p)), self._u16(p + 4)]
            p += 6
            if self.anims[-1] == 0:            # zero ticks: the frame stays for ever ($34C2)
                self.anims += [A_HOLD, 0]
                return self.anim_at[addr]
        handler = self._u32(p + 4)
        slot = len(self.anims)
        self.anims += [A_HOLD, 0]
        if handler in ANIM_LOOP:
            self.anims[slot:slot + 2] = [A_LOOP, self.anim(self._u32(p + 8))]
        elif handler in ANIM_END:
            self.anims[slot] = A_END
        else:
            self.notes.append(f"animation ${addr:x}: unknown end routine ${handler:x}, last frame held")
        return self.anim_at[addr]

    def definition(self, addr, defs):
        """Append the definition at `addr` (and the further parts chained behind it)."""
        first = len(defs)
        while True:
            typ, score, update, draw, hit, anim = struct.unpack_from(">HHIIII", *self._at(addr))
            big, parts = (b != 0 for b in struct.unpack_from(">BB", *self._at(addr + 0x16)))
            flags = (F_BIG if big else 0) | (F_PARTS if parts else 0)
            if update in UPDATE_FOLLOW:
                flags |= F_FOLLOW
            elif update not in UPDATE_PATH:
                flags |= F_UNSUPPORTED
                self.notes.append(f"definition ${addr:x}: update routine ${update:x} not ported")
            if hit in HIT_CAPSULE:
                flags |= F_CAPSULE
            elif hit not in HIT_SINGLE | HIT_PARTS:
                flags |= F_UNSUPPORTED
                self.notes.append(f"definition ${addr:x}: hit routine ${hit:x} not ported")
            defs.append(dict(type=typ, score=score, anim=self.anim(anim), flags=flags, next=NO_DEF))
            addr += 0x18
            if self._u16(addr) == 0:
                return first
            defs[-1]["next"] = len(defs)

    def _at(self, addr):
        img, base = self._img(addr)
        return img, addr - base


def wave_table(level_img):
    """Trigger entries: a wave starts when the scroll position first passes `scroll`."""
    out, p = [], struct.unpack_from(">I", level_img, 0x38)[0] - LEVEL
    while struct.unpack_from(">h", level_img, p)[0] >= 0:
        scroll, typ, count, path, spacing, fire, speed = struct.unpack_from(">7H", level_img, p)
        out.append(dict(scroll=scroll, type=typ, count=count, path=path, spacing=spacing, fire=fire, speed=speed))
        p += 14
    return out


def wave_stubs(level_img, types):
    """Definition address for each wave type: hook $10 indexes a table of pointers to
    stubs `lea <definition>,a2 / jmp $E72.w`; type 0 points into the main program.
    A type whose stub does more than that maps to None."""
    hook = 0x12 + struct.unpack_from(">h", level_img, 0x12)[0]
    if level_img[hook:hook + 10] != bytes.fromhex("d040d040247b00044ed2"):
        return None
    out = {}
    for t in range(1, types):
        stub = struct.unpack_from(">I", level_img, hook + 10 + 4 * t)[0] - LEVEL
        op, addr, jmp, target = struct.unpack_from(">HIHH", level_img, stub)
        out[t] = addr if (op, jmp, target) == (0x45F9, 0x4EF8, 0x0E72) else None   # None: a routine of its own
    return out


def paths(level_img):
    """The flight-path block as 16-bit words, jump targets rewritten as word indexes
    into the block; plus the start index of each numbered path.
    Commands: 0 end; 2 angle, turn (1/256 per step), turn change, steps; 4 wait steps;
    6 jump to one of eight targets at random; 8 jump; 10 start x, y."""
    table, lo, hi = struct.unpack_from(">3I", level_img, 0x30)
    starts = struct.unpack_from(f">{(lo - table) // 4}I", level_img, table - LEVEL)
    words = list(struct.unpack_from(f">{(hi - lo) // 2}h", level_img, lo - LEVEL))
    patched = {}

    def patch(index, base):
        target = (base + words[index] - lo) // 2
        if patched.setdefault(index, target) != target:
            raise ValueError("flight paths share a jump with different bases")

    for base in starts:
        todo, seen = [(base - lo) // 2], set()
        while todo:
            i = todo.pop()
            while i not in seen and 0 <= i < len(words):
                seen.add(i)
                cmd = words[i]
                if cmd == 2:
                    i += 5
                elif cmd == 4:
                    i += 2
                elif cmd == 10:
                    i += 3
                elif cmd == 8:
                    patch(i + 1, base)
                    i = patched[i + 1]
                elif cmd == 6:
                    for k in range(1, 9):
                        if words[i + k] >= 0:
                            patch(i + k, base)
                            todo.append(patched[i + k])
                    break
                else:
                    break                      # 0 = end (anything else is not a command)
    for i, target in patched.items():
        words[i] = target
    return words, [(s - lo) // 2 for s in starts]


def script_words(level_img, addr):
    """One flight-path script that lives outside the path block (straight-line scripts
    only: curves, waits and the end)."""
    out, p = [], addr - LEVEL
    while True:
        cmd = struct.unpack_from(">h", level_img, p)[0]
        size = {0: 1, 2: 5, 4: 2, 10: 3}.get(cmd)
        if size is None:
            raise ValueError(f"script at ${addr:x}: command {cmd} is not handled outside the path block")
        out += struct.unpack_from(f">{size}h", level_img, p)
        p += size * 2
        if cmd == 0:
            return out


def snake_cell_words(level_img, n):
    spec = fixed_spec(level_img, n)
    if not spec or "snake" not in spec:
        return set()
    sn = spec["snake"]
    return {w for i in range(sn["count"]) for w in struct.unpack_from(">4H", level_img, sn["cells"] + 10 * i + 2 - LEVEL)}


def _boss_words(level_img, bs):
    """(the block's tile words, the three pictures of its animated cells)."""
    block = list(struct.unpack_from(f">{bs['cols'] * bs['rows']}H", level_img, bs["tiles"] - LEVEL))
    return block, [list(struct.unpack_from(">8H", level_img, a - LEVEL)) for a in bs["mouth"]]


def boss_tile_words(level_img, n):
    spec = fixed_spec(level_img, n)
    if not spec or "boss" not in spec:
        return set()
    block, mouth = _boss_words(level_img, spec["boss"])
    return {w for w in block if w} | {w for m in mouth for w in m if w}


def convert_boss(conv, level_img, n, tile_ids):
    """The creature at the end of the level as plain data."""
    spec = fixed_spec(level_img, n)
    if not spec or "boss" not in spec:
        return None
    bs = spec["boss"]
    u16 = lambda addr: struct.unpack_from(">H", level_img, addr - LEVEL)[0]
    longs = lambda addr, count: struct.unpack_from(f">{count}I", level_img, addr - LEVEL)
    block, mouth = _boss_words(level_img, bs)
    missing = [w for w in block + [w for m in mouth for w in m] if w and w not in tile_ids]
    if missing and tile_ids:
        raise ValueError(f"level {n}: end creature tiles not exported: {missing}")
    return dict(cols=bs["cols"], rows=bs["rows"], tiles=[tile_ids.get(w, 0) for w in block],
                mouth=[[tile_ids.get(w, 0) for w in m] for m in mouth], mouth_cells=list(bs["mouth_cells"]),
                spot_frames=[conv.frame(a) for a in longs(bs["spot_frames"], 4)], part_frame=conv.frame(bs["part_frame"]),
                head_frames=[conv.frame(a) for a in longs(bs["head_frames"], 8)],
                bullet_frames=[conv.frame(longs(bs["bullet_anim"] + 6 * i, 1)[0]) for i in range(3)],
                energy=u16(bs["energy"]), wake=u16(bs["wake"]), fight=u16(bs["fight"]), show=u16(bs["show"]))


def _boss_frames(b):
    return b["spot_frames"] + [b["part_frame"]] + b["head_frames"] + b["bullet_frames"]


def convert_snakes(conv, level_img, n, tile_ids, path_words):
    """The arena's worms as plain data; their path scripts are appended to `path_words`."""
    spec = fixed_spec(level_img, n)
    if not spec or "snake" not in spec:
        return None
    sn = spec["snake"]
    u16 = lambda addr: struct.unpack_from(">H", level_img, addr - LEVEL)[0]
    holes, cells = [], []
    for i in range(sn["count"]):
        x, y, cell, wake, script = struct.unpack_from(">4HI", level_img, sn["holes"] + 12 * i - LEVEL)
        holes.append(dict(x=x, y=y, cell=cell, wake=wake, path=len(path_words)))
        path_words += script_words(level_img, script)
        offset, *words = struct.unpack_from(">5H", level_img, sn["cells"] + 10 * i - LEVEL)
        cells.append(dict(col=offset % 40 // 2, row=offset // 40, tiles=[tile_ids.get(w, 0) for w in words]))
    parts = u16(sn["parts"]) + 1
    scores = [u16(sn["parts"] + 2 + 12 * i + 10) for i in range(parts)]
    frames = lambda addr: [conv.frame(v) for v in struct.unpack_from(">8I", level_img, addr - LEVEL)]
    return dict(holes=holes, cells=cells, parts=parts, score_head=scores[0], score_body=scores[1], speed=u16(sn["speed"]),
                slots=sn["slots"], head_frames=frames(sn["head_frames"]), body_frames=frames(sn["body_frames"]))


def energies(level_img):
    """Hit points of small and big enemies: the level's init code multiplies the game's
    round counter ($E18, 1 in the first round) by two constants into $424 and $426."""
    out = []
    for dest in (0x424, 0x426):
        m = re.search(b"\x30\x38\x0e\x18\xc0\xfc(..)\x31\xc0" + struct.pack(">H", dest), level_img, re.S)
        out.append(struct.unpack(">H", m.group(1))[0] if m else 1)
    return out


# ---------------------------------------------------------------- fixed creatures
# The second trigger table (header $14) places things at a spot in the level.  Type 0 is
# the main program's restart point ($3D86).  Every other type is a routine of the level
# module, so each level needs its own description here; only level 1's is decoded.
# Addresses are where the level's code reads its tables and constants from.
K_NONE, K_CHECKPOINT, K_TILES, K_SLIDER = 0, 1, 2, 3

LEVEL1_FIXED = dict(
    dispatch=(0xEB4, 0x4FBEC, 0x4FB60, 0x4FC64, 0x4FCE4), bullet_table=0x67BD2,
    # per-tick hook $4FA06: where its constants sit (ship passes `midway_y` in the level ->
    # shop, scroll continues from `midway_scroll`; inside the arena the back limit is opened up)
    midway_y=0x4FA18, midway_scroll=0x4FA26, arena_top=0x4FA3C, arena_bottom=0x4FA44,
    # the worms of that arena ($5002C, $50050): 16 holes of 12 bytes (x, y in the level, its
    # map cell, the cell that opens when the worm goes, path script), 16 animated map
    # cells of 10 bytes (offset into the map, four tile words), the part list (count - 1,
    # then per part: type, hit routine, frame, score), eight frames by direction for the
    # first part and for the others, the word holding its speed
    snake=dict(holes=0x4FF6C, cells=0x4FAA2, parts=0x4FEE6, head_frames=0x50374, body_frames=0x50394,
               speed=0x4F062, count=16, slots=5),
    # the creature at the end of the level ($508A8, $505AA, $5081A, $503DA, $50478): a block
    # of 6 x 7 tile words; three pictures of 2 x 4 words for the cells that animate, and
    # where in the block the two rows of four go; frames of its weak spot (four longs), of
    # the parts of its arm, of the arm's last part by direction (eight longs), the animation
    # of what it fires; the words holding its energy and the scroll positions at which it
    # wakes, starts to fight and is drawn
    boss=dict(tiles=0x509EE, cols=6, rows=7, mouth=(0x50A42, 0x50A52, 0x50A62), mouth_cells=(31, 37),
              spot_frames=0x50866, part_frame=0x5405A, head_frames=0x5058A, bullet_anim=0x4F4B0,
              energy=0x4F058, wake=0x505AC, fight=0x506A6, show=0x5081C),
    types={
        # creatures drawn as 2 x 2 map tiles that animate, shoot sideways and can be destroyed
        1: dict(kind=K_TILES, box=(0x0A, 4, 0x12, 0x18), frames=4, shift=2, rows=2, fire_at=0, rate=0x4F04F,
                bullet=(0x20, 0x0E), bullet_index=0x4F050, bullet_speed=0x4F052, energy=0x4F05C, score=100,
                cell_dx=(0, 0), anim=(0x4F88C, 0x4F8AC), first=(0x4F88C, 0x4F8AC), dead=(0x4F8D4, 0x4F8CC)),
        2: dict(kind=K_TILES, box=(4, 4, 0x18, 0x18), frames=4, shift=0, rows=2, fire_at=0, rate=0x4F043,
                bullet=(0x10, 0x0E), bullet_index=0x4F044, bullet_speed=0x4F046, energy=0x4F05A, score=100,
                cell_dx=(-1, 0), anim=(0x4F5D2, 0x4F5B2), first=(0x4F5D2, 0x4F5B2), dead=(0x4F5FA, 0x4F5F2)),
        3: dict(kind=K_TILES, box=(8, 8, 0x10, 0x10), frames=20, shift=1, rows=1, fire_at=0x18, rate=0x4F049,
                bullet=(0x1A, 2), bullet_index=0x4F04A, bullet_speed=0x4F04C, energy=0x4F05E, score=100,
                cell_dx=(0, 0), anim=(0x4F6FA, 0x4F74A), first=(0x4FCD4, 0x4FCDC), dead=(0x4F79A, 0x4F79A)),
        # a sprite that slides up and down the wall and fires a three-way spread
        4: dict(kind=K_SLIDER, anim=(0x4F3D4, 0x4F412), fired=(0x4F3F8, 0x4F436), bullet_index=0x4F054,
                bullet_speed=0x4F056, energy=0x4F060, score=250),
    })
FIXED_SPECS = {1: LEVEL1_FIXED}


def fixed_table(level_img):
    """Trigger entries of the fixed creatures: scroll, type, a parameter, x, y in the level, side."""
    out, p = [], struct.unpack_from(">I", level_img, 0x14)[0] - LEVEL
    while struct.unpack_from(">h", level_img, p)[0] >= 0:
        scroll, typ, _, param, x, y, side = struct.unpack_from(">7H", level_img, p)
        out.append(dict(scroll=scroll, type=typ, param=param, x=x, y=y, side=1 if side else 0))
        p += 14
    return out


def fixed_dispatch(level_img, types):
    hook = 0x1A + struct.unpack_from(">h", level_img, 0x1A)[0]
    if level_img[hook:hook + 10] != bytes.fromhex("d040d040247b00044ed2"):
        return None
    return struct.unpack_from(f">{types}I", level_img, hook + 10)


def fixed_spec(level_img, n):
    """The level's description if its code is the one that description was made from."""
    spec = FIXED_SPECS.get(n)
    if spec and fixed_dispatch(level_img, len(spec["dispatch"])) == spec["dispatch"]:
        return spec
    return None


def _tile_words(level_img, t):
    """(side 0, side 1) lists of map words for a tile creature: animation, first, dead."""
    w = lambda addr, count: list(struct.unpack_from(f">{count}H", level_img, addr - LEVEL))
    return [dict(anim=w(t["anim"][s], t["frames"] * t["rows"] * 2), first=w(t["first"][s], 4), dead=w(t["dead"][s], 4))
            for s in (0, 1)]


def fixed_tile_words(level_img, n):
    """Tile words the level's routines draw with, so the tile exporter includes those tiles."""
    return map_tile_words(level_img, n) | boss_tile_words(level_img, n)


def map_tile_words(level_img, n):
    """The words among those that are written into the map itself."""
    spec = fixed_spec(level_img, n)
    words = set()
    for t in (spec["types"].values() if spec else ()):
        if t["kind"] == K_TILES:
            for side in _tile_words(level_img, t):
                for part in side.values():
                    words.update(part)
    return words | snake_cell_words(level_img, n)


def convert_fixed(conv, level_img, n, tile_ids):
    """Trigger table, one definition per type and the tile ids those definitions use."""
    table = fixed_table(level_img)
    types = max(e["type"] for e in table) + 1
    dispatch = fixed_dispatch(level_img, types)
    spec = fixed_spec(level_img, n)
    u16 = lambda addr: struct.unpack_from(">H", level_img, addr - LEVEL)[0]
    blank = dict(kind=K_NONE, box=(0, 0, 0, 0), frames=0, shift=0, rows=0, fire_at=0, rate=0, bullet=(0, 0),
                 bullet_speed=0, bullet_frame=0, energy=0, score=0, cell_dx=(0, 0), a=(0, 0), b=(0, 0), c=(0, 0))
    defs, tiles = [], []

    def put(words):
        tiles.extend(tile_ids.get(w, 0) for w in words)
        return len(tiles) - len(words)

    for t in range(types):
        d = dict(blank)
        if dispatch and dispatch[t] == 0xEB4:
            d["kind"] = K_CHECKPOINT
        elif spec and t in spec["types"]:
            s = spec["types"][t]
            frame = struct.unpack_from(">I", level_img, spec["bullet_table"] + 4 * u16(s["bullet_index"]) - LEVEL)[0]
            img, base = conv._img(frame)
            d.update(kind=s["kind"], energy=u16(s["energy"]), score=s["score"], bullet_speed=u16(s["bullet_speed"]),
                     bullet_frame=conv.frame(struct.unpack_from(">I", img, frame - base)[0]))
            if s["kind"] == K_TILES:
                sides = _tile_words(level_img, s)
                d.update(box=s["box"], frames=s["frames"], shift=s["shift"], rows=s["rows"], fire_at=s["fire_at"],
                         rate=u16(s["rate"] - 1) & 0xFF, bullet=s["bullet"], cell_dx=s["cell_dx"],
                         a=tuple(put(x["anim"]) for x in sides), b=tuple(put(x["first"]) for x in sides),
                         c=tuple(put(x["dead"]) for x in sides))
            else:
                d.update(a=tuple(conv.anim(x) for x in s["anim"]), b=tuple(conv.anim(x) for x in s["fired"]))
        else:
            conv.notes.append(f"fixed creature type {t}: a routine of its level, not ported")
        defs.append(d)
    events = {k: (u16(spec[k]) if spec else 0) for k in ("midway_y", "midway_scroll", "arena_top", "arena_bottom")}
    return dict(fixed=table, fixed_defs=defs, fixed_tiles=tiles, **events)


def convert(main_img, level_img, frame_ids, n=0, tile_ids=None):
    """Everything one level needs for its waves and fixed creatures, as plain lists and numbers."""
    waves = wave_table(level_img)
    types = max(w["type"] for w in waves) + 1
    conv = Converter(main_img, level_img, frame_ids)
    defs = []
    conv.definition(CAPSULE_DEF, defs)                     # type 0
    stubs = wave_stubs(level_img, types)
    if stubs is None:
        conv.notes.append("wave hook has an unknown shape: no wave definitions exported")
        types = 1
    else:
        placeholders = len(defs)
        defs += [None] * (types - 1)
        for t in range(1, types):
            if stubs[t] is None:
                conv.notes.append(f"wave type {t}: started by a routine of its level, not ported")
                defs[placeholders + t - 1] = dict(type=0, score=0, anim=0, flags=F_UNSUPPORTED, next=NO_DEF)
                continue
            tail = []
            conv.definition(stubs[t], tail)
            for d in tail[1:]:                             # further parts go behind the per-type entries
                if d["next"] != NO_DEF:
                    d["next"] += len(defs) - 1
            if tail[0]["next"] != NO_DEF:
                tail[0]["next"] = len(defs)
            defs[placeholders + t - 1] = tail[0]
            defs += tail[1:]
    words, starts = paths(level_img)
    small, big = energies(level_img)
    fixed = convert_fixed(conv, level_img, n, tile_ids or {})
    snake = convert_snakes(conv, level_img, n, tile_ids or {}, words)
    boss = convert_boss(conv, level_img, n, tile_ids or {})
    pickups = [conv.anim(struct.unpack_from(">I", main_img, PICKUP_TABLE + 6 * i + 2 - MAIN)[0]) for i in range(PICKUPS)]
    cash_end, cash_mid = struct.unpack_from(">2H", level_img, 0x3C)   # least cash on entering the shop ($7D08, $7D30)
    return dict(ship_explosion=conv.anim(SHIP_EXPLOSION), snake=snake, boss=boss, cash_end=cash_end, cash_mid=cash_mid, pickups=pickups, bubble_small=conv.anim(BUBBLE_SMALL),
                bubble_big=conv.anim(BUBBLE_BIG), **fixed, waves=[w for w in waves if w["type"] < types], defs=defs, types=types, anims=conv.anims,
                paths=words, path_start=starts, energy_small=small, energy_big=big,
                explosion_small=conv.anim(EXPLOSION_SMALL), explosion_big=conv.anim(EXPLOSION_BIG),
                bullet_frame=conv.frame(struct.unpack_from(">I", level_img, 0x28)[0]),
                notes=conv.notes, missing_frames=sorted(conv.missing_frames))


def _anim_frame_slots(anims):
    """Positions in the flat animation table that hold a frame id."""
    return [i for i in range(0, len(anims), 2) if anims[i] < A_HOLD]


def frames_used(e):
    """Frame ids named by a converted level."""
    out = {e["anims"][i] for i in _anim_frame_slots(e["anims"])}
    out.add(e["bullet_frame"])
    out.update(d["bullet_frame"] for d in e["fixed_defs"])
    if e.get("snake"):
        out.update(e["snake"]["head_frames"] + e["snake"]["body_frames"])
    if e.get("boss"):
        out.update(_boss_frames(e["boss"]))
    return out


def renumber_frames(e, ids):
    """Copy of a converted level with its frame ids replaced through `ids`."""
    out = dict(e, anims=list(e["anims"]), bullet_frame=ids[e["bullet_frame"]],
               fixed_defs=[dict(d, bullet_frame=ids[d["bullet_frame"]]) for d in e["fixed_defs"]])
    for i in _anim_frame_slots(out["anims"]):
        out["anims"][i] = ids[out["anims"][i]]
    if e.get("snake"):
        out["snake"] = dict(e["snake"], head_frames=[ids[f] for f in e["snake"]["head_frames"]],
                            body_frames=[ids[f] for f in e["snake"]["body_frames"]])
    if e.get("boss"):
        b = e["boss"]
        out["boss"] = dict(b, spot_frames=[ids[f] for f in b["spot_frames"]], part_frame=ids[b["part_frame"]],
                           head_frames=[ids[f] for f in b["head_frames"]], bullet_frames=[ids[f] for f in b["bullet_frames"]])
    return out


def sine_table(main_img):
    return list(struct.unpack_from(f">{SINE_LEN}b", main_img, SINE_TABLE - MAIN))


def bullet_directions(main_img):
    """Unit vectors (x 16384) for the eight bullet directions: 0 = up, clockwise."""
    return (list(struct.unpack_from(">8h", main_img, BULLET_DX - MAIN)),
            list(struct.unpack_from(">8h", main_img, BULLET_DY - MAIN)))
