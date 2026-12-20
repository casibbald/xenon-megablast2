"""Audio: the intro's sampled "Megablast" loop and the in-game YM2149 music driver blob."""
import struct
import wave

INTRO_BASE = 0x40000
PLAYLIST_ADDR = 0x41760      # (length, start address) longs, terminated by a zero length
DAC_TABLE_ADDR = 0x41822     # 256 x 8 bytes: "08 vA 09 vB 0A vC 00 00" YM volume triples
SAMPLE_RATE = 2457600 / 4 / 77   # MFP Timer A, /4 prescaler, data 77 -> 7979 Hz

# In-game music/sfx driver (David Whittaker) inside the main program
MUSIC_INIT, MUSIC_PLAY, MUSIC_SFX, MUSIC_END = 0x2CF42, 0x2CF50, 0x2CF7A, 0x32D5C
YM_LEVEL = [0.0] + [2 ** ((v - 15) / 2) for v in range(1, 16)]


def playlist(intro):
    out, o = [], PLAYLIST_ADDR - INTRO_BASE
    while True:
        length, start = struct.unpack_from(">II", intro, o)
        if length == 0:
            return out
        out.append((start, length))
        o += 8


def dac_curve(intro):
    """Output amplitude for each 8-bit sample value, from the three-channel volume table."""
    o = DAC_TABLE_ADDR - INTRO_BASE
    amp = [sum(YM_LEVEL[intro[o + i * 8 + k] & 15] for k in (1, 3, 5)) for i in range(256)]
    top = max(amp) or 1.0
    return [a / top for a in amp]


def write_wav(path, samples):
    """Unsigned 8-bit sample bytes -> 16-bit mono WAV.  The bytes are treated as linear
    PCM: the YM volume table exists to approximate exactly that on the chip."""
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(round(SAMPLE_RATE))
        w.writeframes(b"".join(struct.pack("<h", (b - 128) * 256) for b in samples))


def export_intro(intro, outdir):
    """Write each distinct sample and the full playlist pass as WAV; return a description."""
    pl = playlist(intro)
    info = []
    blocks = {}
    for start, length in pl:
        blocks[start] = max(blocks.get(start, 0), length)
    for start, length in sorted(blocks.items()):
        o = start - INTRO_BASE
        name = f"intro_sample_{start:05x}.wav"
        write_wav(f"{outdir}/{name}", intro[o:o + length])
        info.append(f"{name}: ${start:05x}, {length} bytes, {length / SAMPLE_RATE:.2f} s")
    seq = b"".join(intro[s - INTRO_BASE: s - INTRO_BASE + n] for s, n in pl)
    write_wav(f"{outdir}/intro_megablast_sequence.wav", seq)
    info.append(f"intro_megablast_sequence.wav: playlist of {len(pl)} entries, {len(seq) / SAMPLE_RATE:.2f} s (loops)")
    return info
