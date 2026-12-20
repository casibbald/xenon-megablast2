"""Static removal of the protection layers on disk 1.

Chain (all verified against the original Pasti dump):

boot sector  -> loads logical sectors 10..329 to $40000, JMP $40000
$40000       -> Rob Northen Copylock (trace-vector decoder). Key = checksum of the first
                24 bytes of track 0 / sector 6 ("Rob Northen Comp" + 8 serial bytes).
layer 1      -> key ^ $DE553A6C is installed as the trace vector ($67CFE); that handler
                moves $406F0..$67CFE down to $40000 with a running byte XOR.
layer 2      -> a second Copylock inside the decrypted program; running byte XOR from
                $40A7C upwards, then the trace vector becomes key ^ $DE575726 = $411B4,
                the real entry point of the intro/loader.
main game    -> intro loads logical sectors 340..799 to $400, applies the running XOR
                twice, sets the trace vector to $400 and "jumps" there via a trace exception.
"""
import struct

LOAD_ADDR = 0x40000
BOOT_FIRST_SECTOR, BOOT_SECTORS = 10, 320
MAIN_FIRST_SECTOR, MAIN_SECTORS, MAIN_ADDR = 340, 460, 0x400
EXPECTED_KEY = 0xDE534692


def key_from_sector(sec):
    """Copylock serial -> 32-bit key: for six longs, key = rol(key + long, 3)."""
    if sec[:16] != b"Rob Northen Comp":
        raise ValueError("track 0 sector 6 is not a Copylock key sector")
    k = 0
    for i in range(6):
        k = (k + struct.unpack_from(">I", sec, 4 * i)[0]) & 0xFFFFFFFF
        k = ((k << 3) | (k >> 29)) & 0xFFFFFFFF
    return k


def running_xor(buf, seed):
    """out[i] = in[i] ^ out[i-1], out[-1] = seed (the cipher used by every layer)."""
    out = bytearray(len(buf))
    s = seed
    for i, b in enumerate(buf):
        s ^= b
        out[i] = s
    return out


def trace_decode_long(mem, pc, base=LOAD_ADDR):
    """Decrypt the instruction long at pc the way the Copylock trace handler does:
    long(pc) ^= swap(not(long(pc-4)))."""
    prev = struct.unpack_from(">I", mem, pc - 4 - base)[0] ^ 0xFFFFFFFF
    k = ((prev >> 16) | (prev << 16)) & 0xFFFFFFFF
    return struct.unpack_from(">I", mem, pc - base)[0] ^ k


def decrypt_intro(disk1):
    """Return (key, intro program as loaded at $40000 with both Copylock layers removed)."""
    key = key_from_sector(disk1[5 * 512: 6 * 512])
    raw = disk1[BOOT_FIRST_SECTOR * 512: (BOOT_FIRST_SECTOR + BOOT_SECTORS) * 512]
    vec1 = key ^ 0xDE553A6C  # layer-1 trace handler address, must land inside the image
    if not LOAD_ADDR < vec1 < LOAD_ADDR + len(raw):
        raise ValueError(f"unexpected Copylock key {key:08x}")
    # layer 1: $406F0..vec1 -> $40000, seed = low byte of key ^ $B8
    stage1 = running_xor(raw[0x6F0: vec1 - LOAD_ADDR], (key & 0xFF) ^ 0xB8)
    # layer 2: from $40A7C, seed $2A (MOVEQ #$2A,D1 survives self-modification via prefetch)
    stage2 = bytearray(stage1)
    stage2[0xA7C:] = running_xor(stage1[0xA7C:], 0x2A)
    entry = key ^ 0xDE575726
    return key, bytes(stage2), entry


def decrypt_main(disk1):
    """Main game image as it sits at $400 after the intro's double running-XOR pass."""
    raw = disk1[MAIN_FIRST_SECTOR * 512: (MAIN_FIRST_SECTOR + MAIN_SECTORS) * 512]
    return bytes(running_xor(running_xor(raw, 0x2A), 0x2A))
