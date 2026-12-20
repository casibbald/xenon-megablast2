#!/usr/bin/env python3
"""Split PGZ segments that start below $8000 and run past it.

The F256's program loader runs with its own code mapped at $8000 and upwards.  A
segment that starts below $8000 is written straight through the CPU's address space,
so whatever part of it lies at $8000 or above lands on the loader's ROM and is lost
(seen in the Foenijs emulator with the stock firmware: the machine resets instead of
starting the program).  A segment that starts at $8000 or above is loaded correctly,
so the fix is to cut such a segment in two at $8000.  oscar64 writes one segment per
region, and the program region now reaches past $8000.

Segments above 64 KB are left out: that is code and data of a stage, which goes into
the stage's file on the SD card (tools/make_sd.py) and is read by the program itself,
so that nothing depends on what the loader does with addresses up there.
"""
import sys

CUT = 0x8000
STAGES = 0x10000


def split(data):
    if data[:1] != b"Z":
        raise ValueError("not a PGZ file (24-bit variant)")
    out, p, cuts, left = bytearray(b"Z"), 1, 0, 0
    while p < len(data):
        addr = int.from_bytes(data[p:p + 3], "little")
        size = int.from_bytes(data[p + 3:p + 6], "little")
        body = data[p + 6:p + 6 + size]
        p += 6 + size
        if size and addr >= STAGES:
            left += 1
            continue
        parts = [(addr, body)]
        if size and addr < CUT < addr + size:
            parts = [(addr, body[:CUT - addr]), (CUT, body[CUT - addr:])]
            cuts += 1
        for a, b in parts:
            out += a.to_bytes(3, "little") + len(b).to_bytes(3, "little") + b
    return bytes(out), cuts, left


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: pgz_split.py in.pgz out.pgz")
    with open(sys.argv[1], "rb") as fh:
        data, cuts, left = split(fh.read())
    with open(sys.argv[2], "wb") as fh:
        fh.write(data)
    print(f"{sys.argv[2]}: {len(data)} bytes, {cuts} segment(s) cut at ${CUT:04X}, {left} left to the stage files")


if __name__ == "__main__":
    main()
