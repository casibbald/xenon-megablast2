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


def energies(level_img):
    """Hit points of small and big enemies: the level's init code multiplies the game's
    round counter ($E18, 1 in the first round) by two constants into $424 and $426."""
    out = []
    for dest in (0x424, 0x426):
        m = re.search(b"\x30\x38\x0e\x18\xc0\xfc(..)\x31\xc0" + struct.pack(">H", dest), level_img, re.S)
        out.append(struct.unpack(">H", m.group(1))[0] if m else 1)
    return out


def convert(main_img, level_img, frame_ids):
    """Everything one level needs for its waves, as plain lists and numbers."""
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
    return dict(waves=[w for w in waves if w["type"] < types], defs=defs, types=types, anims=conv.anims,
                paths=words, path_start=starts, energy_small=small, energy_big=big,
                explosion_small=conv.anim(EXPLOSION_SMALL), explosion_big=conv.anim(EXPLOSION_BIG),
                bullet_frame=conv.frame(struct.unpack_from(">I", level_img, 0x28)[0]),
                notes=conv.notes, missing_frames=sorted(conv.missing_frames))


def sine_table(main_img):
    return list(struct.unpack_from(f">{SINE_LEN}b", main_img, SINE_TABLE - MAIN))


def bullet_directions(main_img):
    """Unit vectors (x 16384) for the eight bullet directions: 0 = up, clockwise."""
    return (list(struct.unpack_from(">8h", main_img, BULLET_DX - MAIN)),
            list(struct.unpack_from(">8h", main_img, BULLET_DY - MAIN)))
