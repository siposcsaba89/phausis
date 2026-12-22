import ctypes
import os
import struct

import numpy as np

_SIZE = {1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 6: 1, 7: 1, 8: 2, 9: 4, 10: 8, 11: 4, 12: 8, 13: 4}
_CODE = {1: "B", 3: "H", 4: "I", 6: "b", 7: "B", 8: "h", 9: "i", 13: "I"}


class UnsupportedRaw(RuntimeError):
    pass


class Ifd:
    def __init__(self, buf, offset, base=0):
        self.buf, self.base, self.entries = buf, base, {}
        count = struct.unpack_from("<H", buf, offset)[0]
        for i in range(count):
            p = offset + 2 + 12 * i
            tag, typ, n, value = struct.unpack_from("<HHII", buf, p)
            size = _SIZE.get(typ, 1) * n
            self.entries[tag] = (typ, n, p + 8 if size <= 4 else base + value)

    def __contains__(self, tag):
        return tag in self.entries

    def get(self, tag, default=None):
        if tag not in self.entries:
            return default
        typ, n, p = self.entries[tag]
        return struct.unpack_from(f"<{n}{_CODE[typ]}", self.buf, p)

    def offset(self, tag):
        return self.entries[tag][2]


def _normalised(m):
    m = np.array(m, float).reshape(3, 3)
    s = m.sum(1, keepdims=True)
    return m / s if (s > 0).all() else None


def _sony_decrypt(data, key):
    mask = 0xFFFFFFFF
    pad = []
    for _ in range(4):
        key = (key * 48828125 + 1) & mask
        pad.append(key)
    pad[3] = ((pad[3] << 1) | ((pad[0] ^ pad[2]) >> 31)) & mask
    for i in range(4, 127):
        pad.append((((pad[i - 4] ^ pad[i - 2]) << 1) | ((pad[i - 3] ^ pad[i - 1]) >> 31)) & mask)
    words = np.frombuffer(data[:len(data) // 4 * 4], ">u4")
    stream = pad[:127]
    for i in range(127, 127 + len(words)):
        stream.append(stream[i - 127] ^ stream[i - 63])
    return (words ^ np.array(stream[127:], np.uint32)).astype(">u4").tobytes()


def _sony_curve(points):
    knots = [0] + [p >> 2 for p in points] + [4095]
    step = np.concatenate([np.full(b - a, 1 << i) for i, (a, b) in enumerate(zip(knots, knots[1:]))])
    return np.minimum(np.concatenate([[0], np.cumsum(step)]), 16383)


def _sony_compressed(data, w, h, points):
    raw = np.frombuffer(data, np.uint8, w * h).reshape(h, w // 32, 2, 16).astype(np.uint32)
    word = [raw[..., i] | raw[..., i + 1] << 8 | raw[..., i + 2] << 16 | raw[..., i + 3] << 24 for i in range(13)]
    hi, lo = word[0] & 0x7FF, word[0] >> 11 & 0x7FF
    imax, imin = word[0] >> 22 & 15, word[0] >> 26 & 15
    shift = np.zeros_like(hi)
    for s in range(4):
        shift += (0x80 << s) <= hi.astype(np.int64) - lo
    out = np.empty(raw.shape, np.uint32)
    bit = np.full(hi.shape, 30)
    padded = np.concatenate([raw, np.zeros(raw.shape[:-1] + (2,), np.uint32)], -1)
    for i in range(16):
        at = (bit >> 3)[..., None]
        two = np.take_along_axis(padded, at, -1)[..., 0] | np.take_along_axis(padded, at + 1, -1)[..., 0] << 8
        delta = np.minimum(((two >> (bit & 7) & 0x7F) << shift) + lo, 0x7FF)
        is_hi, is_lo = imax == i, (imin == i) & (imax != i)
        out[..., i] = np.where(is_hi, hi, np.where(is_lo, lo, delta))
        bit = bit + np.where(is_hi | is_lo, 0, 7)
    return _sony_curve(points)[out.transpose(0, 1, 3, 2).reshape(h, w) << 1].astype(np.uint16)


def _decode_arw(buf):
    ifd0 = Ifd(buf, struct.unpack_from("<I", buf, 4)[0])
    raw = Ifd(buf, ifd0.get(0x014A)[0])
    w, h = raw.get(0x0100)[0], raw.get(0x0101)[0]
    comp, start, size = raw.get(0x0103)[0], raw.get(0x0111)[0], raw.get(0x0117)[0]
    data = buf[start:start + size]
    if comp == 1 and size == 2 * w * h:
        bayer = np.frombuffer(data, "<u2").reshape(h, w).copy()
    elif comp == 32767 and size == w * h and w % 32 == 0:
        bayer = _sony_compressed(data, w, h, raw.get(0x7010))
    else:
        raise UnsupportedRaw(f"ARW compression {comp}, {size} bytes for {w}x{h}")

    private = Ifd(buf, struct.unpack("<I", bytes(ifd0.get(0xC634)))[0])
    off, length = private.get(0x7200)[0], private.get(0x7201)[0]
    key = struct.unpack_from("<I", buf, private.offset(0x7221))[0]
    sr2 = Ifd(_sony_decrypt(buf[off:off + length], key), 0, -off)
    rggb = sr2.get(0x7313) or raw.get(0x7313)
    return {"bayer": bayer, "cfa": np.array(raw.get(0x828E)).reshape(2, 2),
            "crop": raw.get(0xC61F) + raw.get(0xC620),
            "black": float(np.mean(sr2.get(0x7310) or raw.get(0x7310))), "white": float(sr2.get(0x787F, (16383,))[0]),
            "wb": np.array([rggb[0], (rggb[1] + rggb[2]) / 2, rggb[3]]) / ((rggb[1] + rggb[2]) / 2),
            "maker_matrix": _normalised(sr2.get(0x7800)) if 0x7800 in sr2 else None}


def _orf_library():
    here = os.path.dirname(os.path.abspath(__file__))
    path = os.environ.get("ORF_UNPACK_DLL") or os.path.join(here, "..", "..", "build", "profile_fit_native", "orf_unpack.dll")
    if not os.path.exists(path):
        raise UnsupportedRaw(f"ORF decoding needs {os.path.normpath(path)}; build it with clang-cl /O2 /EHsc /LD orf_unpack.cpp")
    lib = ctypes.CDLL(os.path.abspath(path))
    lib.orf_unpack.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_void_p]
    lib.orf_unpack.restype = ctypes.c_int
    return lib


def _decode_orf(buf):
    ifd0 = Ifd(buf, struct.unpack_from("<I", buf, 4)[0])
    w, h = ifd0.get(0x0100)[0], ifd0.get(0x0101)[0]
    start, size = ifd0.get(0x0111)[0], ifd0.get(0x0117)[0]
    if size * 8 >= 12 * w * h:
        raise UnsupportedRaw("ORF that is not 12-bit compressed")
    maker = Ifd(buf, ifd0.get(0x8769)[0]).offset(0x927C)
    head = 16 if buf[maker:maker + 9] == b"OM SYSTEM" else 12 if buf[maker:maker + 7] == b"OLYMPUS" else None
    if head is None:
        raise UnsupportedRaw("ORF with an old maker-note layout")
    proc = Ifd(buf, maker + Ifd(buf, maker + head, maker).get(0x2040)[0], maker)
    if start + size > len(buf):
        raise UnsupportedRaw("truncated ORF")
    src, bayer = np.frombuffer(buf, np.uint8, size, start), np.empty((h, w), np.uint16)
    status = _orf_library().orf_unpack(src.ctypes.data, size, w, h, bayer.ctypes.data)
    if status:
        raise UnsupportedRaw(f"ORF data did not decode (status {status})")
    r, b = proc.get(0x0100)[:2]
    m = proc.get(0x0200)
    return {"bayer": bayer, "cfa": np.array([[0, 1], [1, 2]]),
            "crop": tuple(proc.get(t)[0] for t in (0x0612, 0x0613, 0x0614, 0x0615)),
            "black": float(np.mean(proc.get(0x0600))), "white": 4095.0, "wb": np.array([r / 256, 1.0, b / 256]),
            "maker_matrix": _normalised(np.array(m, np.uint16).astype(np.int16)) if m else None}


def supported(path):
    return os.path.splitext(path)[1].lower() in (".arw", ".orf")


def decode(path):
    with open(path, "rb") as f:
        buf = f.read()
    ext = os.path.splitext(path)[1].lower()
    if buf[:2] != b"II" or not supported(path):
        raise UnsupportedRaw(f"{path}: not a supported ARW or ORF file")
    return _decode_arw(buf) if ext == ".arw" else _decode_orf(buf)
