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
