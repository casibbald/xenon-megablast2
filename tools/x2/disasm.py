"""Recursive-descent 68000 disassembler (needs the `capstone` package)."""
import collections
import re

BRANCHES = {"bra", "bsr", "bhi", "bls", "bcc", "bcs", "bne", "beq", "bvc", "bvs", "bpl", "bmi", "bge", "blt", "bgt", "ble"}


def analyse(mem, base, entries):
    from capstone import CS_ARCH_M68K, CS_MODE_BIG_ENDIAN, CS_MODE_M68K_000, Cs

    md = Cs(CS_ARCH_M68K, CS_MODE_BIG_ENDIAN | CS_MODE_M68K_000)
    end = base + len(mem)
    seen, work = {}, list(entries)
    xref, calls = collections.defaultdict(set), set()
    while work:
        pc = work.pop()
        while base <= pc < end and pc not in seen and not pc & 1:
            ins = next(md.disasm(bytes(mem[pc - base: pc - base + 12]), pc), None)
            seen[pc] = ins
            if ins is None:
                break
            mn, ops, target = ins.mnemonic, ins.op_str, None
            root = mn.split(".")[0]
            if root in BRANCHES or mn.startswith("db"):
                m = re.search(r"\$([0-9a-f]+)$", ops)
                target = int(m.group(1), 16) if m else None
            elif mn in ("jmp", "jsr"):
                m = re.match(r"^\$([0-9a-f]+)(\.[wl]|\(pc\))$", ops)
                if m and not (m.group(2) == ".w" and int(m.group(1), 16) >= 0x8000):
                    target = int(m.group(1), 16)
            if target is not None:
                xref[target].add(pc)
                if root == "bsr" or mn == "jsr":
                    calls.add(target)
                work.append(target)
            if mn in ("rts", "rte", "rtr", "jmp", "illegal") or root == "bra":
                break
            pc += ins.size
    return seen, xref, calls


HANDLER_STORES = {0x217C, 0x237C, 0x257C, 0x277C, 0x297C, 0x2B7C, 0x2D7C}   # MOVE.L #imm,d16(An)


def handler_seeds(mem, lo, hi):
    """Object handlers are reached only through pointers stored in the object records
    (update routine at +2, draw routine at +6).  Collect every `MOVE.L #addr,2(An)` /
    `MOVE.L #addr,6(An)` immediate that lands in [lo, hi) as an extra entry point."""
    import struct

    out = {}
    for o in range(0, len(mem) - 8, 2):
        if struct.unpack_from(">H", mem, o)[0] in HANDLER_STORES:
            imm, disp = struct.unpack_from(">IH", mem, o + 2)
            if disp in (2, 6, 0x0A) and lo <= imm < hi and not imm & 1:
                out.setdefault(imm, set()).add({2: "update", 6: "draw", 0x0A: "hit"}[disp])
    return out


def wave_definition_seeds(level, base=0x4F000):
    """Routines named by a level's wave definitions (update, draw, hit at +4, +8, +$C of
    each 24-byte part), found through the stubs `lea <definition>,a2 / jmp $E72.w`."""
    import struct

    out = set()
    for o in range(0, len(level) - 10, 2):
        op, addr, jmp, target = struct.unpack_from(">HIHH", level, o)
        if (op, jmp, target) != (0x45F9, 0x4EF8, 0x0E72) or not base <= addr < base + len(level) - 0x1A:
            continue
        d = addr - base
        while d + 0x18 <= len(level):
            out.update(v for v in struct.unpack_from(">3I", level, d + 4) if base <= v < base + len(level) and not v & 1)
            d += 0x18
            if struct.unpack_from(">H", level, d)[0] == 0:
                break
    return out


def jump_table_seeds(mem, base, lo=None, hi=None):
    """Targets of `MOVEA.L table(pc,Dn.w),An` + `JMP (An)` dispatches: the longs that follow
    at the table address, for as long as they point into [lo, hi)."""
    import struct

    lo = base if lo is None else lo
    hi = base + len(mem) if hi is None else hi
    out = set()
    for o in range(0, len(mem) - 6, 2):
        op, ext, nxt = struct.unpack_from(">HHH", mem, o)
        if op & 0xF1FF == 0x207B and nxt & 0xFFF8 == 0x4ED0 and (op >> 9) & 7 == nxt & 7:
            t = o + 2 + ((ext & 0xFF) ^ 0x80) - 0x80
            while 0 <= t <= len(mem) - 4:
                v = struct.unpack_from(">I", mem, t)[0]
                if not lo <= v < hi or v & 1:
                    break
                out.add(v)
                t += 4
    return out


def short_call_seeds(mem, lo=0x400, hi=0x8000):
    """Targets of `JSR addr.w` / `JMP addr.w`: how the level modules call into the main
    program, whose low addresses fit a 16-bit absolute operand."""
    import struct

    out = set()
    for o in range(0, len(mem) - 4, 2):
        op, addr = struct.unpack_from(">HH", mem, o)
        if op in (0x4EB8, 0x4EF8) and lo <= addr < hi and not addr & 1:
            out.add(addr)
    return out


def listing(mem, base, entries):
    seen, xref, calls = analyse(mem, base, entries)
    addrs = sorted(a for a in seen if seen[a])
    lines = [f"; base ${base:x}, {sum(seen[a].size for a in addrs)} code bytes, {len(calls)} subroutines"]
    prev = None
    for a in addrs:
        i = seen[a]
        if prev is not None and prev != a:
            lines.append(f";---- {a - prev} bytes not reached (data or indirectly called code)")
        if a in calls:
            lines.append(f"\nsub_{a:06x}:   ; called from " + ",".join(f"{x:06x}" for x in sorted(xref[a])[:6]))
        elif a in xref:
            lines.append(f"loc_{a:06x}:")
        lines.append(f"{a:06x}  {i.bytes.hex():<22} {i.mnemonic} {i.op_str}")
        prev = a + i.size
    return "\n".join(lines) + "\n"
