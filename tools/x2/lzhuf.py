"""LZHUF decoder (LZSS, 4 KiB window, adaptive Huffman - Yoshizaki/Okumura 1988), as used
for the five level modules.  Differences from stock LZHUF.C: the dictionary is pre-filled
LArc-style (13x each byte value, 0..255, 255..0, 128 zeros, 128 spaces) and each packed
file is framed as: zero padding, one non-zero marker byte ($2A), 4-byte little-endian
unpacked size, bitstream."""
import struct

N, F, THRESHOLD = 4096, 60, 2
N_CHAR = 256 - THRESHOLD + F
T = N_CHAR * 2 - 1
R = T - 1
MAX_FREQ = 0x8000
PREFILL = (bytes(b for v in range(256) for b in [v] * 13) + bytes(range(256))
           + bytes(range(255, -1, -1)) + bytes(128) + b" " * 128)


def _position_tables():
    code, length = [0] * 32, [3] * 32
    for lo, hi, rep, bits in ((1, 4, 16, 4), (4, 12, 8, 5), (12, 24, 4, 6), (24, 48, 2, 7), (48, 64, 1, 8)):
        for i in range(lo, hi):
            code += [i] * rep
            length += [bits] * rep
    return code, length


D_CODE, D_LEN = _position_tables()


class _Bits:
    def __init__(self, src, pos):
        self.src, self.pos, self.buf, self.n = src, pos, 0, 0

    def bit(self):
        if self.n == 0:
            self.buf = self.src[self.pos] if self.pos < len(self.src) else 0
            self.pos += 1
            self.n = 8
        self.n -= 1
        return (self.buf >> self.n) & 1

    def bits(self, count):
        v = 0
        for _ in range(count):
            v = (v << 1) | self.bit()
        return v


def decode(src, pos, textsize):
    """Decode textsize bytes starting at src[pos]; returns (data, position after stream)."""
    freq = [0] * (T + 1)
    prnt = [0] * (T + N_CHAR)
    son = [0] * T
    for i in range(N_CHAR):
        freq[i], son[i], prnt[i + T] = 1, i + T, i
    i, j = 0, N_CHAR
    while j <= R:
        freq[j] = freq[i] + freq[i + 1]
        son[j] = i
        prnt[i] = prnt[i + 1] = j
        i += 2
        j += 1
    freq[T] = 0xFFFF
    prnt[R] = 0

    def reconst():
        j = 0
        for i in range(T):
            if son[i] >= T:
                freq[j] = (freq[i] + 1) // 2
                son[j] = son[i]
                j += 1
        i, j = 0, N_CHAR
        while j < T:
            f = freq[i] + freq[i + 1]
            freq[j] = f
            k = j - 1
            while f < freq[k]:
                k -= 1
            k += 1
            freq[k + 1:j + 1] = freq[k:j]
            freq[k] = f
            son[k + 1:j + 1] = son[k:j]
            son[k] = i
            i += 2
            j += 1
        for i in range(T):
            k = son[i]
            prnt[k] = i
            if k < T:
                prnt[k + 1] = i

    def update(c):
        if freq[R] == MAX_FREQ:
            reconst()
        c = prnt[c + T]
        while True:
            freq[c] += 1
            k = freq[c]
            m = c + 1
            if k > freq[m]:
                while k > freq[m + 1]:
                    m += 1
                freq[c], freq[m] = freq[m], k
                i = son[c]
                prnt[i] = m
                if i < T:
                    prnt[i + 1] = m
                j = son[m]
                son[m] = i
                prnt[j] = c
                if j < T:
                    prnt[j + 1] = c
                son[c] = j
                c = m
            c = prnt[c]
            if c == 0:
                break

    rd = _Bits(src, pos)
    ring = bytearray(PREFILL)
    r = N - F
    out = bytearray()
    while len(out) < textsize:
        c = son[R]
        while c < T:
            c = son[c + rd.bit()]
        c -= T
        update(c)
        if c < 256:
            out.append(c)
            ring[r] = c
            r = (r + 1) & (N - 1)
        else:
            i = rd.bits(8)
            p = (D_CODE[i] << 6) | (((i << (D_LEN[i] - 2)) | rd.bits(D_LEN[i] - 2)) & 0x3F)
            s = (r - p - 1) & (N - 1)
            for k in range(c - 255 + THRESHOLD):
                ch = ring[(s + k) & (N - 1)]
                out.append(ch)
                ring[r] = ch
                r = (r + 1) & (N - 1)
    return bytes(out[:textsize]), rd.pos


EMBEDDED_STREAM_ADDR, EMBEDDED_SECTORS = 0x32B5C + 0x200, 18


def level_stream(main_image, disk2, main_base=0x400):
    """The packed level stream: 18 sectors embedded in the main program, then disk 2 from sector 1."""
    o = EMBEDDED_STREAM_ADDR - main_base
    return main_image[o:o + EMBEDDED_SECTORS * 512] + disk2[512:]


def unpack_levels(stream):
    """Yield (stream offset, packed size, data) for each level module in the stream."""
    pos = 0
    while True:
        while pos < len(stream) and stream[pos] == 0:
            pos += 1
        if pos + 5 >= len(stream):
            return
        start = pos
        size = struct.unpack_from("<I", stream, pos + 1)[0]
        if not 0 < size < 0x40000:
            return
        data, pos = decode(stream, pos + 5, size)
        yield start, pos - start, data
