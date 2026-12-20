"""Disk image readers: raw .st sector dumps and Pasti .stx images (optionally inside a .zip)."""
import io
import struct
import zipfile

SECTOR = 512


def read_image_file(path):
    """Return the raw bytes of an .st/.stx file; a .zip is opened and its first image used."""
    if path.lower().endswith(".zip"):
        with zipfile.ZipFile(path) as z:
            for name in z.namelist():
                if name.lower().endswith((".st", ".stx")):
                    return name, z.read(name)
        raise ValueError(f"no .st/.stx inside {path}")
    with io.open(path, "rb") as f:
        return path, f.read()


def parse_stx(d):
    """Parse a Pasti STX file into a list of track dicts (sectors keep FDC flags and timing)."""
    if d[:4] != b"RSY\0":
        raise ValueError("not a Pasti STX image")
    _ver, _tool, _res, ntrk, _rev = struct.unpack_from("<HHHBB", d, 4)
    off = 16
    tracks = []
    for _ in range(ntrk):
        recsz, fuzz, nsec, flags, tlen, tno, _ttype = struct.unpack_from("<IIHHHBB", d, off)
        p = off + 16
        secs = []
        if flags & 1:  # sector descriptors present
            for s in range(nsec):
                doff, bitpos, rtime, st, sh, sn, ss, crc, fdc, _r = struct.unpack_from(
                    "<IHHBBBBHBB", d, p + s * 16
                )
                secs.append(dict(doff=doff, bitpos=bitpos, rtime=rtime, t=st, h=sh, n=sn, sz=ss, crc=crc, fdc=fdc))
            p += nsec * 16
        p += fuzz
        if not flags & 1:  # plain track: nsec 512-byte sectors follow
            for s in range(nsec):
                secs.append(dict(doff=s * SECTOR, bitpos=0, rtime=0, t=tno & 0x7F, h=tno >> 7, n=s + 1, sz=2, crc=0, fdc=0))
        tracks.append(dict(no=tno & 0x7F, side=tno >> 7, flags=flags, tlen=tlen, fuzz=fuzz, base=p, secs=secs))
        off += recsz
    return tracks


def to_sectors(name, d, tracks=80, spt=10):
    """Flatten an image into a single-sided logical sector dump (track*spt + sector-1)."""
    if d[:4] != b"RSY\0":
        return d
    img = bytearray(b"\xEE" * (tracks * spt * SECTOR))
    for t in parse_stx(d):
        if t["side"] or t["no"] >= tracks:
            continue
        for x in t["secs"]:
            if x["fdc"] & 0x10 or not 1 <= x["n"] <= spt:  # record-not-found
                continue
            data = d[t["base"] + x["doff"]: t["base"] + x["doff"] + SECTOR]
            o = (t["no"] * spt + x["n"] - 1) * SECTOR
            img[o:o + len(data)] = data
    return bytes(img)


def load(path):
    name, d = read_image_file(path)
    return to_sectors(name, d)


def protection_report(path):
    """Describe non-standard sectors of an STX image (the Copylock key sector shows up here)."""
    name, d = read_image_file(path)
    if d[:4] != b"RSY\0":
        return []
    out = []
    for t in parse_stx(d):
        for x in t["secs"]:
            if x["fdc"] or (x["rtime"] and abs(x["rtime"] - 16384) > 300):
                out.append(dict(track=t["no"], sector=x["n"], fdc=x["fdc"], read_time_us=x["rtime"], fuzzy=bool(x["fdc"] & 0x80)))
    return out
