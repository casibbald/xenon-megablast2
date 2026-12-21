"""The tune, from the original's own driver to tracks for the F256's PSG.

The main program carries a music and effects driver for the ST's YM2149 ($2CF42 init,
$2CF50 once a frame; data to $32D5C).  Nothing here decodes its data: the driver itself
is run on an emulated 68000 (unicorn) and what it writes to the sound chip is noted
frame by frame.

The tune it plays (number 0, the only one) is three voices: tones on the chip's
channels B and C, noise on A (and now and then on B or C).  Its sequencer steps 19 times
in 64 frames; the music is 800 steps of lead-in and then repeats every 2336 steps -
7868.6 frames, so frame for frame it only comes round after nineteen turns (50 minutes).
The port keeps the lead-in and one turn, 7869 frames, and goes back to the start of the
turn: a third of a frame is lost there every two and a half minutes.

The F256's PSG (SN76489) has the same make-up - three tones and noise - with coarser
steps.  What the YM would sound is turned into what the PSG is to be told:
    tone period   YM f = 125000 / TP; PSG f = 111860.8 / N, N 1..1023, so no lower than
                  109.3 Hz: a note below that goes up by octaves until it fits
    volume        YM steps are 3 dB, the PSG's attenuation steps 2 dB
    noise         the PSG's noise is clocked by its third tone (silent itself), set to
                  the YM noise generator's rate
and kept as three tracks - tone, tone, noise - each a list of "from this frame on: this
period, this attenuation" with the frames in between counted, packed by pointing back
at earlier stretches of the same track (tools/x2/sound.py pack_track; src/sound.c plays
them).
"""
import math
import struct

DRIVER_INIT, DRIVER_PLAY = 0x2CF42, 0x2CF50
MAIN_BASE = 0x400
LEAD_IN, TURN = 2694, 7869              # frames: before the music repeats, and one repeat
PSG_CLOCK = 3579545.0 / 32              # N = PSG_CLOCK / f
YM_CLOCK = 2000000.0 / 16               # f = YM_CLOCK / TP
LOWEST = PSG_CLOCK / 1023               # 109.3 Hz
# attenuation (0 loudest, 15 off) for a YM volume 0..15: 3 dB a step against 2 dB
ATTENUATION = [15, 15, 15, 15, 15, 15, 14, 12, 11, 9, 8, 6, 5, 3, 2, 0]

# a track's bytes
WAIT = 0x00                             # 00nnnnnn: n + 1 frames go by
SET_ATT = 0x40                          # 01aaaa00: attenuation a, then a frame
REPEAT = 0x41                           # + offset (2), length (2): those bytes of the track again
JUMP = 0x42                             # + offset (2): on from there (the end of the turn)
SET_PERIOD = 0x80                       # 10ppaaaa nn: period pp:nn and attenuation a, then a frame


def dump_tune(main_img, frames, tune=0):
    """The 14 YM registers after each of `frames` calls of the driver's frame routine,
    on a 50 Hz colour ST, at full volume."""
    try:
        from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_MEM_WRITE
        from unicorn.m68k_const import UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_SR, UC_M68K_REG_PC, UC_CPU_M68K_M68000
    except ImportError as e:
        raise SystemExit("the tune is taken from the original's driver by running it: pip install unicorn") from e
    uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
    uc.ctl_set_cpu_model(UC_CPU_M68K_M68000)       # the default is a ColdFire
    uc.mem_map(0, 0x100000)
    uc.mem_map(0xFF0000, 0x10000)                 # the ST's I/O, as the driver's long addresses see it,
    uc.mem_map(0xFFFF0000, 0x10000)               # and its short ones
    uc.mem_write(MAIN_BASE, main_img)
    stop, stack = 0x80000, 0x7F000
    uc.mem_write(0xFFFA01, b"\x80")               # colour monitor, 50 Hz: the driver skips no frames ($2D0E4)
    uc.mem_write(0xFF820A, b"\x02")
    regs, select = [0] * 16, [0]

    def on_write(_uc, _access, addr, size, value, _user):
        byte = (value >> 8) & 255 if size == 2 else value & 255
        if addr & ~1 == 0xFF8800:
            select[0] = byte & 15
        elif addr & ~1 == 0xFF8802:
            regs[select[0]] = byte

    uc.hook_add(UC_HOOK_MEM_WRITE, on_write, begin=0xFF8800, end=0xFF8803)

    def call(addr, d0=0):
        uc.reg_write(UC_M68K_REG_SR, 0x2700)
        uc.reg_write(UC_M68K_REG_A7, stack)
        uc.mem_write(stack, struct.pack(">I", stop))
        uc.reg_write(UC_M68K_REG_D0, d0)
        uc.emu_start(addr, stop, count=2000000)
        if uc.reg_read(UC_M68K_REG_PC) != stop:
            raise ValueError("the driver did not come back")

    call(DRIVER_INIT, tune)
    out = []
    for _ in range(frames):
        call(DRIVER_PLAY)
        out.append(bytes(regs[:14]))
    return out


def psg_period(tp):
    f = YM_CLOCK / max(tp, 1)
    while f < LOWEST:
        f *= 2
    return max(1, min(1023, int(round(PSG_CLOCK / f))))


NOISE_MIN = 5       # the shortest period given to the PSG's third tone when it clocks the noise


def psg_noise(np, att):
    """The YM's noise period -> (period for the PSG's third tone, attenuation).  The
    YM's noise generator steps 125000 / np times a second, the PSG's once for each
    cycle of the third tone.  The tune's fastest noise (np 1 and 2, its hi-hat) steps
    far above what can be heard, so only a part of its power is in the audible band.
    A period under NOISE_MIN is not asked of the PSG: an emulator that makes its sound
    at 44.1 kHz cannot step the noise that fast and would put all of that power where
    it is heard, several times too loud.  Instead the noise steps at NOISE_MIN and is
    made quieter by as much as the slower stepping makes it louder in that band (its
    power there goes as 1 / rate), which sounds the same up to about 11 kHz on the
    real chip and in an emulator alike."""
    ideal = PSG_CLOCK / (YM_CLOCK / (np or 1))
    if ideal >= NOISE_MIN or att == 15:
        return max(NOISE_MIN, min(1023, int(round(ideal)))), att
    return NOISE_MIN, min(15, att + int(round(10 * math.log10(NOISE_MIN / ideal) / 2)))


def psg_states(ym):
    """For each frame what the PSG should be doing: ((period, attenuation) for tone 1,
    tone 2 and the noise)."""
    out = []
    for f in ym:
        mix, vol = f[7], [f[8] & 15, f[9] & 15, f[10] & 15]
        if any(f[8 + c] & 16 for c in range(3)):
            raise ValueError("the tune uses the YM's envelope generator: not handled")
        state = []
        for ch in (1, 2):
            tp = f[2 * ch] | (f[2 * ch + 1] & 15) << 8
            v = vol[ch] if not (mix >> ch) & 1 else 0
            if YM_CLOCK / max(tp, 1) > 14000:    # a tone too high to hear lets the channel's noise through alone
                v = 0
            state.append((psg_period(tp), ATTENUATION[v]))
        if not (mix & 1) and vol[0]:
            raise ValueError("the tune sounds a tone on channel A: not handled")
        loud = max([vol[c] for c in range(3) if not (mix >> (3 + c)) & 1] or [0])
        state.append(psg_noise(f[6] & 31, ATTENUATION[loud]))
        out.append(tuple(state))
    return out


def track_events(values):
    """(period, attenuation) per frame -> commands, each a whole number of bytes and
    complete in itself.  A frame in which something changes is one command: SET_ATT |
    attenuation << 2 when the period stays, else SET_PERIOD | the period's top two bits
    << 4 | attenuation, then its low eight bits.  Frames in which nothing changes are
    counted by WAIT.  The first frame always says everything."""
    cmds, last, quiet = [], None, 0

    def flush():
        nonlocal quiet
        while quiet:
            n = min(quiet, 64)
            cmds.append(bytes([WAIT | (n - 1)]))
            quiet -= n

    for period, att in values:
        if (period, att) == last:
            quiet += 1
            continue
        flush()
        if last is not None and period == last[0]:
            cmds.append(bytes([SET_ATT | att << 2]))
        else:
            cmds.append(bytes([SET_PERIOD | (period >> 8) << 4 | att, period & 255]))
        last = (period, att)
    flush()
    return cmds


def pack_track(parts):
    """Lists of commands -> (bytes, [where each list starts]).  A stretch of commands
    that has been written before is replaced by REPEAT (offset, length in bytes).  A
    REPEAT only points at bytes that were written out in full, so the player needs to
    remember just one place to come back to."""
    out, part_at = bytearray(), []
    written = []                                   # (offset, command, run): commands written in full; a run has no REPEAT in it
    index = {}                                     # three commands in a row -> [(offset, position in written)]
    run = 0
    for cmds in parts:
        part_at.append(len(out))
        run += 1
        i = 0
        while i < len(cmds):
            best_len = best_at = best_n = 0
            for at, k in index.get(tuple(cmds[i:i + 3]), ()):
                n = length = 0
                while (i + n < len(cmds) and k + n < len(written) and written[k + n][1] == cmds[i + n]
                       and written[k + n][2] == written[k][2]):
                    length += len(cmds[i + n])
                    n += 1
                if length > best_len:
                    best_len, best_at, best_n = length, at, n
            if best_len > 6:
                out += bytes([REPEAT]) + struct.pack("<HH", best_at, best_len)
                i += best_n
                run += 1
                continue
            k = len(written)
            written.append((len(out), cmds[i], run))
            if k >= 2 and written[k - 2][2] == run:
                index.setdefault((written[k - 2][1], written[k - 1][1], cmds[i]), []).append((written[k - 2][0], k - 2))
            out += cmds[i]
            i += 1
    return bytes(out), part_at


def unpack_track(data, frames, start=0):
    """What the player makes of a track: (period, attenuation) for each of `frames`
    frames.  The same steps as src/sound.c."""
    out, at, back, left, wait = [], start, 0, 0, 0
    period = att = 0
    while len(out) < frames:
        if wait:
            wait -= 1
            out.append((period, att))
            continue
        while True:
            if not left and back:
                at, back = back, 0
            c = data[at]
            if c == REPEAT:
                off, n = struct.unpack_from("<HH", data, at + 1)
                back, at, left = at + 5, off, n
                continue
            if c == JUMP:
                at = struct.unpack_from("<H", data, at + 1)[0]
                continue
            break
        if c & 0x80:
            period, att = (c >> 4 & 3) << 8 | data[at + 1], c & 15
            at += 2
            left = max(0, left - 2)
        elif c & 0x40:
            att = c >> 2 & 15
            at += 1
            left = max(0, left - 1)
        else:
            wait = c
            at += 1
            left = max(0, left - 1)
        out.append((period, att))
    return out


def build(main_img):
    """-> (the three tracks' bytes one after the other, where each starts, report).
    Offsets inside a track count from its own start."""
    ym = dump_tune(main_img, LEAD_IN + TURN)
    states = psg_states(ym)
    blob, starts, sizes = bytearray(), [], []
    for t in range(3):
        values = [s[t] for s in states]
        packed, part_at = pack_track([track_events(values[:LEAD_IN]), track_events(values[LEAD_IN:])])
        track = packed + bytes([JUMP]) + struct.pack("<H", part_at[1])
        if len(track) > 0xFFFF:
            raise ValueError("a track is too long for 16-bit offsets")
        if unpack_track(track, len(values) + 500) != values + values[LEAD_IN:LEAD_IN + 500]:
            raise ValueError("a packed track does not play back as it was")
        starts.append(len(blob))
        sizes.append(len(track))
        blob += track
    low = sum(1 for f in ym if YM_CLOCK / max(f[2] | (f[3] & 15) << 8, 1) < LOWEST and not f[7] & 2 and f[9] & 15)
    return bytes(blob), starts, dict(frames=len(ym), lead_in=LEAD_IN, turn=TURN, track_bytes=sizes,
                                    frames_with_the_bass_up_an_octave=low)


def export(main_img, outdir, header, layout):
    """Writes music.bin (the tracks), music_psg.bin (for the host test: what the PSG is to
    be doing in each frame, six bytes - period low, period high, attenuation for tone 1,
    tone 2, noise... see below) and gen_sound.h.  Returns a report."""
    import os
    blob, starts, report = build(main_img)
    if len(blob) > layout.MUSIC_SIZE:
        raise ValueError("the tune does not fit its memory (tools/x2/layout.py)")
    with open(os.path.join(outdir, "music.bin"), "wb") as fh:
        fh.write(blob)
    states = psg_states(dump_tune(main_img, LEAD_IN + TURN))
    with open(os.path.join(outdir, "music_psg.bin"), "wb") as fh:      # nine bytes a frame: period (2) and attenuation for each track
        for s in states:
            fh.write(b"".join(struct.pack("<HB", p, a) for p, a in s))
    addr = [layout.MUSIC_ADDR + s for s in starts]
    lines = ["/* Generated by tools/export_assets.py (tools/x2/sound.py) - do not edit, do not commit. */",
             "#ifndef X2_GEN_SOUND_H", "#define X2_GEN_SOUND_H", "",
             "/* the tune: three tracks (tone, tone, noise) for the PSG; a track's bytes are */",
             f"#define X2_SND_WAIT        0x{WAIT:02x}   /* 00nnnnnn: n + 1 frames go by */",
             f"#define X2_SND_ATT         0x{SET_ATT:02x}   /* 01aaaa00: attenuation a, then a frame */",
             f"#define X2_SND_REPEAT      0x{REPEAT:02x}   /* + offset (2), length (2): those bytes of the track again */",
             f"#define X2_SND_JUMP        0x{JUMP:02x}   /* + offset (2): on from there */",
             f"#define X2_SND_PERIOD      0x{SET_PERIOD:02x}   /* 10ppaaaa nn: period pp:nn and attenuation a, then a frame */",
             f"#define X2_MUSIC_LEAD_IN   {LEAD_IN}    /* frames before the part that repeats */",
             f"#define X2_MUSIC_TURN      {TURN}    /* frames of that part */",
             "/* where each track starts: its 8 KB block and the place in it */",
             "#define X2_MUSIC_BLOCKS    {" + ", ".join(f"0x{a >> 13:x}" for a in addr) + "}",
             "#define X2_MUSIC_OFFSETS   {" + ", ".join(f"0x{a & 0x1fff:x}" for a in addr) + "}",
             "/* and in music.bin, for a build that keeps the file in one piece */",
             "#define X2_MUSIC_STARTS    {" + ", ".join(str(s) for s in starts) + "}", "", "#endif"]
    with open(header, "w") as fh:
        fh.write("\n".join(lines) + "\n")
    return report
