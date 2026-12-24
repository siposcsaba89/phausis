"""
Fit a "camera look" colour profile from a raw file and the camera's own embedded JPEG.

Model (per pixel, camera-native linear RGB c, as-shot neutral n):
    jpeg_code / 255  ~=  S( f( H( M · (c / n) ) ) )
  M : 3x3 camera(white-balanced) -> linear sRGB matrix, rows sum to 1 (neutral stays neutral)
  H : optional DNG-style HueSatMap (hsm.py)
  f : monotone tone curve shared by the three channels (includes exposure and sRGB encoding)
  S : optional second colour stage on the display-encoded result (colour_stage.py)

The camera corrects lens distortion in its JPEG but the raw is uncorrected, so the pair is registered
with an affine + radial model to sub-pixel accuracy, and only smooth areas are sampled.

Inputs per camera:
  * the original raw file (only used to extract the embedded camera JPEG)
    and, for formats raw_decode.py supports, for the sensor data itself
  * optionally a *linear* DNG of the same file made with Adobe DNG Converter (-l -u). For other
    formats it provides the camera-native RGB. Adobe's ColorMatrix tags are only ever used for the
    "adobe" comparison figures, never in our own fit; without a DNG that comparison is skipped.

Outputs: a JSON with the fitted matrices plus a diagnostic PNG per camera, and a summary table.

usage: python profile_fit.py <raw_dir> <linear_dng_dir> <out_dir> [--only NAME] [--no-png] [-j N]
The slow decode/align step is cached per camera in <out_dir>/cache/*.npz; fitting runs from the cache.
Cameras are processed in parallel worker processes.
"""
import io
import json
import os
import sys

# one BLAS thread per process: cameras run in parallel worker processes instead
for _v in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ.setdefault(_v, "1")

import numpy as np
import tifffile
from PIL import Image
from scipy import ndimage, optimize

import colour_stage
import raw_decode
from hsm import XYZD50_TO_PROPHOTO, HueSatMap

# ----------------------------------------------------------------------------- colour constants
XYZD50_TO_SRGB = np.array([[3.1338561, -1.6168667, -0.4906146],
                           [-0.9787684, 1.9161415, 0.0334540],
                           [0.0719453, -0.2289914, 1.4052427]])
SRGB_TO_XYZD50 = np.linalg.inv(XYZD50_TO_SRGB)
SRGB_TO_XYZD65 = np.array([[0.4124564, 0.3575761, 0.1804375],
                           [0.2126729, 0.7151522, 0.0721750],
                           [0.0193339, 0.1191920, 0.9503041]])
S2P = XYZD50_TO_PROPHOTO @ SRGB_TO_XYZD50  # linear sRGB -> linear ProPhoto
P2S = np.linalg.inv(S2P)
D50 = np.array([0.9642, 1.0, 0.8249])
D65 = np.array([0.95047, 1.0, 1.08883])
BRADFORD = np.array([[0.8951, 0.2664, -0.1614],
                     [-0.7502, 1.7135, 0.0367],
                     [0.0389, -0.0685, 1.0296]])
# EXIF LightSource -> correlated colour temperature, as in the DNG SDK
ILLUMINANT_TEMP = {1: 5500, 2: 4200, 3: 2850, 4: 5500, 9: 5500, 10: 6500, 11: 7500, 12: 6430,
                   13: 5000, 14: 4150, 15: 3450, 16: 2940, 17: 2856, 18: 4874, 19: 6774,
                   20: 5503, 21: 6504, 22: 7504, 23: 5003, 24: 3200}


def srgb_encode(x):
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.0031308, 12.92 * x, 1.055 * np.power(x, 1 / 2.4) - 0.055)


def srgb_decode(v):
    v = np.clip(v, 0.0, 1.0)
    return np.where(v <= 0.04045, v / 12.92, np.power((v + 0.055) / 1.055, 2.4))


def lab_from_linear_srgb(rgb):
    xyz = rgb @ SRGB_TO_XYZD65.T / D65
    e = 216 / 24389
    f = np.where(xyz > e, np.cbrt(np.maximum(xyz, 0)), (24389 / 27 * xyz + 16) / 116)
    return np.stack([116 * f[:, 1] - 16, 500 * (f[:, 0] - f[:, 1]), 200 * (f[:, 1] - f[:, 2])], 1)


def delta_e76(rgb_a, rgb_b):
    return np.linalg.norm(lab_from_linear_srgb(rgb_a) - lab_from_linear_srgb(rgb_b), axis=1)


def bradford(src_xyz, dst_xyz):
    s, d = BRADFORD @ src_xyz, BRADFORD @ dst_xyz
    return np.linalg.inv(BRADFORD) @ np.diag(d / s) @ BRADFORD


def xy_to_cct(xy):
    # McCamy's approximation; adequate for interpolation weights
    n = (xy[0] - 0.3320) / (0.1858 - xy[1])
    return 449 * n ** 3 + 3525 * n ** 2 + 6823.3 * n + 5520.33


# ----------------------------------------------------------------------------- DNG reading
def _num(tag, n):
    v = tag.value
    if isinstance(v, (int, float)):
        v = (v,)
    v = list(v)
    if len(v) == 2 * n:
        return np.array([v[2 * i] / v[2 * i + 1] for i in range(n)], float)
    return np.array(v[:n], float)


def read_dng_tags(path):
    return read_linear_dng(path, pixels=False)[1]


def read_linear_dng(path, pixels=True):
    t = tifffile.TiffFile(path)
    ifd0 = t.pages[0]
    raw = None
    for cand in [ifd0] + list(getattr(ifd0, "pages", []) or []):
        if cand.photometric == 34892:  # LinearRaw
            raw = cand
            break
    if raw is None:
        raise RuntimeError(f"{path}: no LinearRaw IFD (convert with -l)")
    tags0, tagsr = ifd0.tags, raw.tags

    def get(code, n, default=None, tags=None):
        for tg in ([tags] if tags is not None else [tagsr, tags0]):
            if code in tg:
                return _num(tg[code], n)
        return default

    info = {
        "model": tags0[50708].value if 50708 in tags0 else os.path.basename(path),
        "cm": [get(c, 9, tags=tags0) for c in (50721, 50722)],
        "cc": [get(c, 9, tags=tags0) for c in (50723, 50724)],
        "fm": [get(c, 9, tags=tags0) for c in (50964, 50965)],
        "ab": get(50727, 3, np.ones(3), tags=tags0),
        "neutral": get(50728, 3, tags=tags0),
        "illum": [int(tags0[c].value) if c in tags0 else None for c in (50778, 50779)],
    }
    if not pixels:
        return None, info
    data = raw.asarray().astype(np.float32)
    black = get(50714, 3, np.zeros(3))
    white = get(50717, 3, np.full(3, 65535.0))
    rgb = (data - black) / (white - black)
    org = get(50719, 2, np.zeros(2)).astype(int)
    size = get(50720, 2, np.array(rgb.shape[1::-1], float)).astype(int)
    rgb = rgb[org[1]:org[1] + size[1], org[0]:org[0] + size[0]]
    return rgb, info


def read_raw(path):
    d = raw_decode.decode(path)
    if d["cfa"].shape != (2, 2):
        raise raw_decode.UnsupportedRaw(f"{path}: only Bayer sensors can be fitted")
    x, y, w, h = d["crop"]
    m = d["bayer"][y:y + h // 2 * 2, x:x + w // 2 * 2].astype(np.float32)
    m = (m - d["black"]) / (d["white"] - d["black"])
    cfa = np.roll(d["cfa"], (-(y % 2), -(x % 2)), (0, 1))
    rgb = np.zeros((m.shape[0] // 2, m.shape[1] // 2, 3), np.float32)
    for r in range(2):
        for c in range(2):
            plane = m[r::2, c::2]
            for axis, late in ((0, r), (1, c)):
                other = np.roll(plane, 1 if late else -1, axis)
                plane = 0.75 * plane + 0.25 * other
            rgb[..., cfa[r, c]] += plane * (0.5 if cfa[r, c] == 1 else 1.0)
    return rgb, 1.0 / d["wb"], d["maker_matrix"]


def read_pair(raw_path, dng_path):
    has_dng = os.path.exists(dng_path)
    if raw_decode.supported(raw_path):
        try:
            rgb, neutral, maker = read_raw(raw_path)
        except raw_decode.UnsupportedRaw as e:
            if not has_dng:
                raise
            print(f"{os.path.basename(raw_path)}: {e}; using the DNG", flush=True)
        else:
            info = read_dng_tags(dng_path) if has_dng else {
                "model": raw_decode.camera_model(raw_path),
                "cm": [None, None], "cc": [None, None], "fm": [None, None], "ab": np.ones(3), "illum": [None, None]}
            info.update(neutral=neutral, maker_matrix=maker, decoder="own")
            return rgb, info
    rgb, info = read_linear_dng(dng_path)
    info.update(maker_matrix=None, decoder="dng")
    return rgb, info


def start_matrix(info):
    # Sony stores a matrix too, but it covers only part of the camera's processing and is a poor start
    return info["maker_matrix"] if info["file"].lower().endswith(".orf") else None


# ----------------------------------------------------------------------------- Adobe reference
def _mat(v):
    return None if v is None else np.asarray(v, float).reshape(3, 3)


def adobe_camera_to_srgb(info, use_forward_matrix=False):
    """Camera(white-balanced) -> linear sRGB matrix from Adobe's DNG tags (matrix part only).

    Defaults to the ColorMatrix (colorimetric) path. Adobe Standard's ForwardMatrix is a deliberately
    desaturated base that only gives correct colour together with the profile's HueSatMap, so it is
    not a fair matrix-only reference."""
    if not use_forward_matrix:
        info = dict(info, fm=[None, None])
    if info["cm"][0] is None:
        return None, float("nan")
    n = info["neutral"]
    cm = [_mat(m) for m in info["cm"]]
    cc = [_mat(m) if m is not None else np.eye(3) for m in info["cc"]]
    fm = [_mat(m) for m in info["fm"]]
    ab = np.diag(info["ab"])
    temps = [ILLUMINANT_TEMP.get(i, 5000) if i else 5000 for i in info["illum"]]
    dual = cm[1] is not None and temps[0] != temps[1]

    def weight(T):
        if not dual:
            return 1.0
        t1, t2 = temps
        lo, hi = (t1, t2) if t1 < t2 else (t2, t1)
        if T <= lo:
            g = 1.0
        elif T >= hi:
            g = 0.0
        else:
            g = (1 / T - 1 / hi) / (1 / lo - 1 / hi)
        return g if t1 < t2 else 1 - g

    def lerp(a, b, g):
        return a if b is None or not dual else g * a + (1 - g) * b

    xy = np.array([0.3457, 0.3585])
    for _ in range(30):
        g = weight(xy_to_cct(xy))
        xyz_to_cam = ab @ lerp(cc[0], cc[1], g) @ lerp(cm[0], cm[1], g)
        xyz = np.linalg.solve(xyz_to_cam, n)
        xy = xyz[:2] / xyz.sum()
    g = weight(xy_to_cct(xy))
    abcc = ab @ lerp(cc[0], cc[1], g)
    if fm[0] is not None:
        f = lerp(fm[0], fm[1], g)
        ref_neutral = np.linalg.solve(abcc, n)
        cam_to_pcs = f @ np.diag(1 / ref_neutral) @ np.linalg.inv(abcc)
    else:
        cam_to_xyz = np.linalg.inv(ab @ lerp(cc[0], cc[1], g) @ lerp(cm[0], cm[1], g))
        white = cam_to_xyz @ n
        cam_to_pcs = bradford(white / white[1], D50) @ cam_to_xyz / white[1]
    m = XYZD50_TO_SRGB @ cam_to_pcs @ np.diag(n)  # input is c / n
    return m, float(xy_to_cct(xy))


# ----------------------------------------------------------------------------- embedded JPEG
def largest_embedded_jpeg(raw_path):
    buf = open(raw_path, "rb").read()
    best, best_px = None, 0
    pos = buf.find(b"\xff\xd8\xff")
    while pos >= 0:
        if buf[pos + 3] in (0xE0, 0xE1, 0xDB, 0xC4, 0xC0, 0xFE):
            try:
                im = Image.open(io.BytesIO(buf[pos:]))
                if im.format == "JPEG" and im.size[0] * im.size[1] > best_px:
                    best, best_px = pos, im.size[0] * im.size[1]
            except Exception:
                pass
        pos = buf.find(b"\xff\xd8\xff", pos + 3)
    if best is None:
        raise RuntimeError(f"{raw_path}: no embedded JPEG found")
    im = Image.open(io.BytesIO(buf[best:]))
    im.load()
    return np.asarray(im.convert("RGB"), np.float32) / 255.0


ADOBE_RGB_TO_SRGB = np.linalg.inv(SRGB_TO_XYZD65) @ np.array([[0.5767309, 0.1855540, 0.1881852],
                                                              [0.2973769, 0.6273491, 0.0752741],
                                                              [0.0270343, 0.0706872, 0.9911085]])


def jpeg_colour_space(raw_path):
    """Colour space the camera was set to: 'sRGB', 'AdobeRGB' or 'unknown'. Scans for the EXIF ColorSpace
    entry (tag 0xA001, SHORT, count 1), or Nikon's maker-note ColorSpace (0x001E), in either byte order."""
    buf = open(raw_path, "rb").read()

    def values(tag):
        out = set()
        for order in ("little", "big"):
            key = tag.to_bytes(2, order) + (3).to_bytes(2, order) + (1).to_bytes(4, order)
            i = buf.find(key)
            while i >= 0:
                out.add(int.from_bytes(buf[i + 8:i + 10], order))
                i = buf.find(key, i + 1)
        return out

    exif = values(0xA001) & {1, 2, 65535}
    if not exif and raw_path.lower().endswith((".nef", ".nrw")):
        exif = values(0x001E) & {1, 2}
    if exif == {1}:
        return "sRGB"
    return "AdobeRGB" if exif and 1 not in exif else "unknown"


def jpeg_to_linear_srgb(img, space):
    if space == "AdobeRGB":  # out-of-sRGB colours go negative; the sampling mask drops them
        return (np.power(img, 563 / 256) @ ADOBE_RGB_TO_SRGB.T).astype(np.float32)
    return srgb_decode(img)


# ----------------------------------------------------------------------------- geometry
def resize(img, w, h):
    chans = [np.asarray(Image.fromarray(img[..., k].astype(np.float32), "F").resize((w, h), Image.BOX))
             for k in range(img.shape[2])]
    return np.stack(chans, -1)


def lum(img):
    return img[..., 0] * 0.25 + img[..., 1] * 0.5 + img[..., 2] * 0.25


def _ncc_shift(a, b):
    a = (a - a.mean()) / (a.std() + 1e-9)
    b = (b - b.mean()) / (b.std() + 1e-9)
    r = np.fft.ifft2(np.fft.fft2(a) * np.conj(np.fft.fft2(b))).real / a.size
    iy, ix = np.unravel_index(np.argmax(r), r.shape)
    dy = iy if iy <= a.shape[0] // 2 else iy - a.shape[0]
    dx = ix if ix <= a.shape[1] // 2 else ix - a.shape[1]
    return r.max(), dy, dx


def align(jpeg, raw_wb):
    """Find the orientation, scale and shift mapping raw onto the JPEG and warp all channels of
    raw_wb (first 3 = white-balanced camera RGB, extra channels e.g. a clip mask follow along)."""
    h, w = jpeg.shape[:2]
    small_w = 320
    small_h = int(round(h * small_w / w))
    jl = np.log(lum(resize(jpeg, small_w, small_h)) + 1e-3)
    best = None
    for rot in range(4):
        r = np.rot90(raw_wb[..., :3], rot)
        if (r.shape[0] > r.shape[1]) != (h > w):
            continue
        rs = resize(r, small_w, small_h)
        rl = np.log(srgb_encode(lum(rs) / max(np.percentile(lum(rs), 99), 1e-6)) + 1e-3)
        for s in np.linspace(0.95, 1.05, 21):
            z = ndimage.affine_transform(rl, [1 / s, 1 / s],
                                         offset=[(1 - 1 / s) * small_h / 2, (1 - 1 / s) * small_w / 2],
                                         order=1, mode="nearest")
            score, dy, dx = _ncc_shift(jl, z)
            if best is None or score > best[0]:
                best = (score, rot, s, dy * w / small_w, dx * w / small_w)
    score, rot, s, dy, dx = best
    r = resize(np.rot90(raw_wb, rot), w, h)
    out = np.empty_like(r)
    for k in range(r.shape[2]):
        out[..., k] = ndimage.affine_transform(
            r[..., k], [1 / s, 1 / s],
            offset=[(1 - 1 / s) * h / 2 - dy / s, (1 - 1 / s) * w / 2 - dx / s], order=1, mode="nearest")
    return out, {"rotation": rot * 90, "scale": float(s), "shift": [float(dy), float(dx)], "ncc": float(score)}


def _geo_basis(px, py, w, h):
    """Displacement basis: affine (6) + radial r^2, r^4 (2), in units of half the width."""
    u, v = (px - w / 2) / (w / 2), (py - h / 2) / (w / 2)
    r2 = u * u + v * v
    o, z = np.ones_like(u), np.zeros_like(u)
    return (np.stack([o, u, v, z, z, z, u * r2, u * r2 * r2], -1),
            np.stack([z, z, z, o, u, v, v * r2, v * r2 * r2], -1))


def _block_shifts(a, b, n=96, step=80):
    """Sub-pixel shift of b against a on a grid of blocks: rows (x, y, dx, dy)."""
    h, w = a.shape
    win = np.hanning(n)[:, None] * np.hanning(n)[None]

    def peak(lo, mid, hi):
        d = lo - 2 * mid + hi
        return 0.5 * (lo - hi) / d if d < 0 else 0.0

    out = []
    for y in range(8, h - n - 8, step):
        for x in range(8, w - n - 8, step):
            p, q = a[y:y + n, x:x + n], b[y:y + n, x:x + n]
            if p.std() < 0.01 or q.std() < 0.01:
                continue
            p, q = (p - p.mean()) * win, (q - q.mean()) * win
            c = np.fft.ifft2(np.conj(np.fft.fft2(p)) * np.fft.fft2(q)).real / np.sqrt((p * p).sum() * (q * q).sum())
            iy, ix = np.unravel_index(c.argmax(), c.shape)
            dy = iy + peak(c[iy - 1, ix], c[iy, ix], c[(iy + 1) % n, ix])
            dx = ix + peak(c[iy, ix - 1], c[iy, ix], c[iy, (ix + 1) % n])
            dy, dx = (dy - n if dy > n / 2 else dy), (dx - n if dx > n / 2 else dx)
            if c[iy, ix] > 0.5 and abs(dx) < 12 and abs(dy) < 12:
                out.append((x + n / 2, y + n / 2, dx, dy))
    return np.array(out).reshape(-1, 4)


def refine_alignment(ref_lum, src_lum, x0, y0, iterations=3):
    """Refine sampling coordinates (x0, y0) of src so it registers with ref (both linear luminance)."""
    h, w = ref_lum.shape
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float64)
    bx, by = _geo_basis(xx, yy, w, h)

    def band(im):
        g = np.log(im + 0.02)
        return ndimage.gaussian_filter(g, 0.7) - ndimage.gaussian_filter(g, 8)

    ref = band(ref_lum)
    src = src_lum * (np.median(ref_lum) / max(np.median(src_lum), 1e-6))

    def measure(par):
        x, y = x0 + bx @ par, y0 + by @ par
        return _block_shifts(ref, band(ndimage.map_coordinates(src, [y, x], order=1, mode="nearest")))

    def residual(b):
        return float(np.median(np.hypot(b[:, 2], b[:, 3]))) if len(b) else float("nan")

    par = np.zeros(8)
    b = measure(par)
    history, best = [residual(b)], (residual(b), par)
    for _ in range(iterations):
        if len(b) < 24:  # too little texture to constrain 8 parameters
            break
        gx, gy = _geo_basis(b[:, 0], b[:, 1], w, h)
        a, t = np.concatenate([gx, gy]), np.concatenate([b[:, 2], b[:, 3]])
        wgt = np.ones(len(t))
        for _ in range(15):  # robust (Cauchy) reweighting
            q = np.linalg.lstsq(a * wgt[:, None], t * wgt, rcond=None)[0]
            r = np.abs(a @ q - t)
            wgt = np.sqrt(1 / (1 + (r / (1.5 * np.median(r) + 0.05)) ** 2))
        par = par + q
        b = measure(par)
        history.append(residual(b))
        if history[-1] < best[0]:
            best = (history[-1], par)
    par = best[1]
    return x0 + bx @ par, y0 + by @ par, {"blocks": len(b), "residual_px_history": history,
                                          "affine_radial": par.tolist()}


# ----------------------------------------------------------------------------- model
KNOTS = np.concatenate([[0.0], np.geomspace(1e-3, 4.0, 31)])


def _softplus(p):
    return np.logaddexp(0.0, p)


def curve_eval(x, p):
    y = np.concatenate([[0.0], np.cumsum(_softplus(p))])  # monotone, f(0)=0
    return np.interp(x, KNOTS, y)


def curve_eval_grad(z, p):
    """Piecewise-linear curve value, d/dz and d/dp (analytic) for flat z."""
    y = np.concatenate([[0.0], np.cumsum(_softplus(p))])
    i = np.clip(np.searchsorted(KNOTS, z, side="right") - 1, 0, len(KNOTS) - 2)
    a = (z - KNOTS[i]) / (KNOTS[i + 1] - KNOTS[i])
    inside = (z > 0) & (z < KNOTS[-1])
    a = np.where(z >= KNOTS[-1], 1.0, np.where(z <= 0, 0.0, a))
    val = y[i] * (1 - a) + y[i + 1] * a
    dz = np.where(inside, (y[i + 1] - y[i]) / (KNOTS[i + 1] - KNOTS[i]), 0.0)
    k = np.arange(len(p))[None, :]
    sig = 1.0 / (1.0 + np.exp(-p))
    dp = ((k <= (i - 1)[:, None]) * (1 - a)[:, None] + (k <= i[:, None]) * a[:, None]) * sig[None, :]
    return val, dz, dp


def curve_init(x_lum, y_lum):
    s = np.median(srgb_decode(y_lum)) / max(np.median(x_lum), 1e-6)
    y = srgb_encode(KNOTS * s)
    d = np.maximum(np.diff(y), 1e-6)
    return np.log(np.expm1(d))


def unpack_m(q):
    off = q.reshape(3, 2)
    m = np.zeros((3, 3))
    idx = [(1, 2), (0, 2), (0, 1)]
    for r in range(3):
        m[r, idx[r][0]], m[r, idx[r][1]] = off[r]
        m[r, r] = 1.0 - off[r].sum()
    return m


def pack_m(m):
    idx = [(1, 2), (0, 2), (0, 1)]
    return np.array([[m[r, idx[r][0]], m[r, idx[r][1]]] for r in range(3)]).ravel()


M_IDX = [(1, 2), (0, 2), (0, 1)]


def fit(wb, target, m_init=None, fixed_m=None):
    nq = 0 if fixed_m is not None else 6
    p0 = curve_init(lum(wb[None])[0], lum(target[None])[0])
    q0 = pack_m(m_init if m_init is not None else np.eye(3)) if nq else np.zeros(0)
    n = wb.shape[0]

    def model(params):
        m = fixed_m if fixed_m is not None else unpack_m(params[:nq])
        return curve_eval(wb @ m.T, params[nq:])

    def resid(params):
        return (model(params) - target).ravel()

    def jac(params):
        m = fixed_m if fixed_m is not None else unpack_m(params[:nq])
        z = (wb @ m.T).ravel()  # order: pixel-major, channel-minor (matches ravel of resid)
        _, dz, dp = curve_eval_grad(z, params[nq:])
        j = np.zeros((3 * n, nq + len(p0)))
        j[:, nq:] = dp
        if nq:
            for r in range(3):
                rows = np.arange(n) * 3 + r
                for q, col in enumerate(M_IDX[r]):
                    j[rows, 2 * r + q] = dz[rows] * (wb[:, col] - wb[:, r])
        return j

    # lsmr: iterative trust-region subproblem; the default exact solver spends most time in SVDs
    res = optimize.least_squares(resid, np.concatenate([q0, p0]), jac=jac, loss="soft_l1",
                                 f_scale=0.02, max_nfev=200, tr_solver="lsmr")
    m = fixed_m if fixed_m is not None else unpack_m(res.x[:nq])
    return m, res.x[nq:], model(res.x)


# ----------------------------------------------------------------------------- per camera
def prepare(raw_path, dng_path, cache_path, work_w=1600):
    """Slow part, done once per file: decode, register the pair, cache arrays at half the working size."""
    rgb, info = read_pair(raw_path, dng_path)
    clipped = (rgb >= 0.97).any(-1, keepdims=True).astype(np.float32)
    wb = np.concatenate([rgb / info["neutral"], clipped], -1).astype(np.float32)
    del rgb
    full = largest_embedded_jpeg(raw_path)
    jh, jw = full.shape[:2]
    w = min(work_w, jw) // 2 * 2
    h = int(round(jh * w / jw)) // 2 * 2
    space = jpeg_colour_space(raw_path)
    jpeg = resize(jpeg_to_linear_srgb(full, space), w, h)  # average in linear light, like the raw
    # local JPEG contrast at full resolution: box averages of textured areas do not follow the tone curve
    jl = lum(full).astype(np.float32)
    k = max(3, 4 * jw // w)
    var = ndimage.uniform_filter(jl * jl, k) - ndimage.uniform_filter(jl, k) ** 2
    texture = resize(np.sqrt(np.maximum(var, 0))[..., None], w, h)

    # coarse: orientation, scale, shift; fine: affine + lens distortion
    rh, rw = wb.shape[:2]
    s = 1600 / max(rw, rh)
    _, geo = align(resize(srgb_encode(jpeg), 800, int(round(h * 800 / w))), np.maximum(resize(wb, int(rw * s), int(rh * s)), 0))
    src = resize(np.rot90(wb, geo["rotation"] // 90), w, h)
    del wb
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float64)
    z, (dy, dx) = geo["scale"], np.array(geo["shift"]) * w / 800
    x0 = xx / z + (1 - 1 / z) * w / 2 - dx / z
    y0 = yy / z + (1 - 1 / z) * h / 2 - dy / z
    x, y, geo["refined"] = refine_alignment(np.maximum(lum(jpeg), 0), np.maximum(lum(src), 0), x0, y0)
    warped = np.stack([ndimage.map_coordinates(src[..., c], [y, x], order=1, mode="nearest") for c in range(4)], -1)

    def half(a):
        return a.reshape(h // 2, 2, w // 2, 2, -1).mean((1, 3)).astype(np.float32)

    warped = half(warped)
    meta = {k: (v.tolist() if isinstance(v, np.ndarray) else
                [x.tolist() if isinstance(x, np.ndarray) else x for x in v] if isinstance(v, list) else v)
            for k, v in info.items()}
    meta.update(file=os.path.basename(raw_path), jpeg_full_size=[int(jw), int(jh)], alignment=geo, jpeg_colour_space=space, prep=3)
    np.savez_compressed(cache_path, jpeg=srgb_encode(half(jpeg)).astype(np.float32), wb=warped[..., :3],
                        clip=warped[..., 3], texture=half(texture)[..., 0], meta=json.dumps(meta))


def cache_is_current(cache_path):
    return os.path.exists(cache_path) and '"prep": 3' in str(np.load(cache_path)["meta"])


def _info_from_meta(meta):
    info = dict(meta)
    info["neutral"] = np.array(meta["neutral"])
    info["ab"] = np.array(meta["ab"])
    info["maker_matrix"] = None if meta["maker_matrix"] is None else np.array(meta["maker_matrix"])
    for k in ("cm", "cc", "fm"):
        info[k] = [None if v is None else np.array(v) for v in meta[k]]
    return info


def load_samples(cache_path, n_samples=10000, seed=0):
    """Load a prepared cache and draw train/test samples (checkerboard of 32 px blocks).
    Returns dict with x/t (train), xt/tt (test), the full arrays, sample mask, meta and info."""
    z = np.load(cache_path)
    jpeg, warped, clip_w = z["jpeg"], z["wb"], z["clip"]
    meta = json.loads(str(z["meta"]))
    h, w = jpeg.shape[:2]
    # sample mask: centre, unclipped, mid-tones, smooth areas (relaxed if a scene has too few of them)
    yy, xx = np.mgrid[0:h, 0:w]
    centre = (np.abs(yy - h / 2) < 0.4 * h) & (np.abs(xx - w / 2) < 0.4 * w)
    ok = (centre & (clip_w < 0.01) & (jpeg.min(-1) > 6 / 255) & (jpeg.max(-1) < 249 / 255)
          & (warped.min(-1) > 0))
    limit = max(0.02, float(np.partition(z["texture"][ok], min(4000, ok.sum() - 1))[min(4000, ok.sum() - 1)]))
    ok &= z["texture"] <= limit
    meta["texture_limit"] = limit
    test_blk = ((yy // 32 + xx // 32) % 2).astype(bool)
    rng = np.random.default_rng(seed)

    def sample(mask):
        i = np.flatnonzero(mask)
        i = rng.choice(i, min(n_samples, i.size), replace=False)
        return warped.reshape(-1, 3)[i], jpeg.reshape(-1, 3)[i]

    x, t = sample(ok & ~test_blk)
    xt, tt = sample(ok & test_blk)
    return {"x": x, "t": t, "xt": xt, "tt": tt, "jpeg": jpeg, "warped": warped, "mask": ok,
            "meta": meta, "info": _info_from_meta(meta)}


def process(cache_path, out_dir, n_samples=10000, seed=0, png=True,
            hsm_dims=(24, 9), hsm_smooth=0.3, hsm_id=0.1):
    """Fast part: fit from the cached, aligned arrays."""
    s = load_samples(cache_path, n_samples, seed)
    x, t, xt, tt = s["x"], s["t"], s["xt"], s["tt"]
    jpeg, warped, ok, meta, info = s["jpeg"], s["warped"], s["mask"], s["meta"], s["info"]
    geo = meta["alignment"]
    h, w = jpeg.shape[:2]

    m_adobe, cct = adobe_camera_to_srgb(info)
    from multi_fit import MAKER_PULL, fit_multi
    start = start_matrix(info)
    base, pull = (np.eye(3), 0.0) if start is None else (start, MAKER_PULL)
    xb = x @ base.T
    m_corr, p_fit, _ = fit_multi([xb], [t], prior=pull)
    m_fit = m_corr @ base
    p_ad = fit(x, t, fixed_m=m_adobe)[1] if m_adobe is not None else None

    # HueSatMap on top of the fitted matrix, in linear ProPhoto like the DNG pipeline
    def to_prophoto(xx_, m):
        return np.maximum((xx_ @ m.T) @ S2P.T, 0.0)

    hsm = HueSatMap(hsm_dims[0], hsm_dims[1])
    render_hsm = lambda pp: curve_eval(pp @ P2S.T, p_fit)
    hsm.fit(to_prophoto(x, m_fit), t, render_hsm, lam_smooth=hsm_smooth, lam_id=hsm_id)

    # full model: matrix, curve and second colour stage refined together, then its own HueSatMap
    m_st, p_st, _, q = colour_stage.fit([xb], [t], m_corr, p_fit, [1.0], pull=pull)
    m_st = m_st @ base
    hsm_st = HueSatMap(hsm_dims[0], hsm_dims[1])
    render_st = lambda pp: colour_stage.apply(curve_eval(pp @ P2S.T, p_st), q)
    hsm_st.fit(to_prophoto(x, m_st), t, render_st, lam_smooth=hsm_smooth, lam_id=hsm_id)
    full_model = lambda xx_: render_st(hsm_st.apply(to_prophoto(xx_, m_st), hsm_st.params))

    def stats(pred, target):
        de = delta_e76(srgb_decode(pred), srgb_decode(target))
        return {"rms_8bit": float(np.sqrt(np.mean(((pred - target) * 255) ** 2))),
                "dE76_mean": float(de.mean()), "dE76_p95": float(np.percentile(de, 95))}

    def evaluate(xx_, tt_):
        out = {"matrix": stats(curve_eval(xx_ @ m_fit.T, p_fit), tt_),
                "matrix_hsm": stats(render_hsm(hsm.apply(to_prophoto(xx_, m_fit), hsm.params)), tt_),
                "matrix_stage": stats(colour_stage.apply(curve_eval(xx_ @ m_st.T, p_st), q), tt_),
                "full": stats(full_model(xx_), tt_)}
        if m_adobe is not None:
            out["adobe_matrix"] = stats(curve_eval(xx_ @ m_adobe.T, p_ad), tt_)
        return out

    vs_adobe = None
    if m_adobe is not None:
        lin_f, lin_a = xt @ m_fit.T, xt @ m_adobe.T
        k = 1.0 / max(np.percentile(lum(lin_a[None])[0], 99), 1e-6)
        de_mats = delta_e76(np.clip(lin_f * k, 0, None), np.clip(lin_a * k, 0, None))
        vs_adobe = {"mean": float(de_mats.mean()), "p95": float(np.percentile(de_mats, 95))}

    hsm_dims_out, hsm_data = hsm.to_dng()
    name = os.path.splitext(meta["file"])[0]
    dims_st, data_st = hsm_st.to_dng()
    result = {
        "camera": info["model"], "jpeg_colour_space": meta["jpeg_colour_space"], "texture_limit": meta["texture_limit"], "file": meta["file"], "samples_train_test": [len(x), len(xt)],
        "jpeg_size": [int(w), int(h)], "alignment": geo, "as_shot_neutral": info["neutral"].tolist(),
        "adobe_scene_cct": None if m_adobe is None else round(cct),
        "decoder": meta["decoder"], "maker_matrix": meta["maker_matrix"],
        "train": evaluate(x, t), "test": evaluate(xt, tt),
        "fit_vs_adobe_matrix_dE76": vs_adobe,
        "profile": {
            "matrix_cam_wb_to_srgb": m_fit.round(5).tolist(),
            "forward_matrix_d50": (SRGB_TO_XYZD50 @ m_fit).round(5).tolist(),
            "hue_sat_map_dims": hsm_dims_out, "hue_sat_map_data": hsm_data,
            "tone_curve": {"x": KNOTS.round(6).tolist(),
                           "y": curve_eval(KNOTS, p_fit).round(6).tolist()},
        },
        # better match to the camera, but the colour stage has no DNG equivalent
        "full_profile": {
            "matrix_cam_wb_to_srgb": m_st.round(5).tolist(),
            "forward_matrix_d50": (SRGB_TO_XYZD50 @ m_st).round(5).tolist(),
            "hue_sat_map_dims": dims_st, "hue_sat_map_data": data_st,
            "tone_curve": {"x": KNOTS.round(6).tolist(), "y": curve_eval(KNOTS, p_st).round(6).tolist()},
            "colour_stage": colour_stage.to_json(q),
        },
        "adobe_matrix_cam_wb_to_srgb": None if m_adobe is None else m_adobe.round(5).tolist(),
    }
    json.dump(result, open(os.path.join(out_dir, name + ".json"), "w"), indent=2)
    if png:
        full_hsm = full_model(warped.reshape(-1, 3)).reshape(warped.shape)
        _diagnostic_png(os.path.join(out_dir, name + ".png"), jpeg, warped, m_fit, p_fit, m_adobe, p_ad,
                        ok, np.clip(full_hsm, 0, 1), hsm_st)
    return result


def _diagnostic_png(path, jpeg, warped, m_fit, p_fit, m_ad, p_ad, mask, ours_hsm, hsm):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    ours = np.clip(curve_eval(warped @ m_fit.T, p_fit), 0, 1)
    adobe = np.clip(curve_eval(warped @ m_ad.T, p_ad), 0, 1) if m_ad is not None else np.zeros_like(jpeg)
    fig, ax = plt.subplots(2, 4, figsize=(24, 9))
    for a, im, ttl in zip(ax[0], [jpeg, ours, ours_hsm, adobe],
                          ["camera JPEG", "fitted matrix + curve", "full model (matrix, HueSatMap, curve, stage)",
                           "Adobe matrix + fitted curve"]):
        a.imshow(im); a.set_title(ttl); a.axis("off")
    ax[1, 0].imshow(mask, cmap="gray"); ax[1, 0].set_title("samples used"); ax[1, 0].axis("off")
    xs = np.geomspace(1e-3, 4, 200)
    ax[1, 1].semilogx(xs, curve_eval(xs, p_fit), label="fitted curve (ours)")
    if m_ad is not None:
        ax[1, 1].semilogx(xs, curve_eval(xs, p_ad), label="fitted curve (Adobe matrix)")
    ax[1, 1].semilogx(xs, srgb_encode(xs), "--", label="plain sRGB")
    ax[1, 1].legend(); ax[1, 1].set_title("tone curve"); ax[1, 1].grid(True, which="both", alpha=0.3)
    for a, im, ttl in ((ax[1, 2], ours, "|matrix - JPEG|"), (ax[1, 3], ours_hsm, "|full model - JPEG|")):
        d = a.imshow(np.abs(im - jpeg).mean(-1), vmin=0, vmax=0.1, cmap="magma")
        a.set_title(ttl); a.axis("off"); fig.colorbar(d, ax=a)
    fig.tight_layout(); fig.savefig(path, dpi=70); plt.close(fig)
    _hsm_png(path.replace(".png", "_hsm.png"), hsm)


def _hsm_png(path, hsm):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    _, data = hsm.to_dng()
    d = np.array(data).reshape(hsm.hd, hsm.sd, 3)
    fig, ax = plt.subplots(1, 3, figsize=(15, 4))
    for a, k, ttl, rng_, cmap in ((ax[0], 0, "hue shift (deg)", (-15, 15), "coolwarm"),
                                  (ax[1], 1, "saturation scale", (0.6, 1.4), "coolwarm"),
                                  (ax[2], 2, "value scale", (0.8, 1.2), "coolwarm")):
        im = a.imshow(d[:, :, k].T, origin="lower", aspect="auto", vmin=rng_[0], vmax=rng_[1], cmap=cmap,
                      extent=[0, 360, 0, 1])
        a.set_xlabel("hue (deg, ProPhoto HSV)"); a.set_ylabel("saturation"); a.set_title(ttl)
        fig.colorbar(im, ax=a)
    fig.tight_layout(); fig.savefig(path, dpi=70); plt.close(fig)


def _run_one(job):
    import time
    raw, dng, cache, out_dir, png, opts = job
    try:
        t0 = time.time()
        if not cache_is_current(cache):
            prepare(raw, dng, cache)
        t1 = time.time()
        r = process(cache, out_dir, png=png, **opts)
        r["_timing"] = [t1 - t0, time.time() - t1]
        return r
    except Exception as e:  # keep going for the other cameras
        return {"error": f"{os.path.basename(raw)}: {e!r}"}


def main(raw_dir, dng_dir, out_dir, only=None, png=True, workers=None, **opts):
    from concurrent.futures import ProcessPoolExecutor, as_completed
    os.makedirs(out_dir, exist_ok=True)
    cache_dir = os.path.join(out_dir, "cache")
    os.makedirs(cache_dir, exist_ok=True)
    jobs = []
    for f in sorted(os.listdir(raw_dir)):
        base = os.path.splitext(f)[0]
        if only and only.lower() not in base.lower():
            continue
        dng = os.path.join(dng_dir, base + ".dng")
        if os.path.exists(dng) or raw_decode.supported(f):
            jobs.append((os.path.join(raw_dir, f), dng, os.path.join(cache_dir, base + ".npz"), out_dir, png, opts))
    workers = workers or min(len(jobs), max(1, (os.cpu_count() or 2) - 1))
    rows = []
    with ProcessPoolExecutor(max_workers=workers) as ex:
        for fut in as_completed([ex.submit(_run_one, j) for j in jobs]):
            r = fut.result()
            if "error" in r:
                print("FAILED", r["error"], flush=True)
                continue
            rows.append(r)
            _print_row(r)
    rows.sort(key=lambda r: r["camera"])
    json.dump(rows, open(os.path.join(out_dir, "summary.json"), "w"), indent=2)


def _print_row(r):
    t = r.get("_timing", [0, 0])
    te, tr = r["test"], r["train"]
    cell = lambda k: f"{te[k]['dE76_mean']:5.2f}/{te[k]['dE76_p95']:5.2f}" if k in te else "-"
    ref = r["alignment"]["refined"]["residual_px_history"]
    print(f"{r['camera']:<24} {r['jpeg_colour_space']:<8} {r['decoder']:<3} matrix {cell('matrix')}  +HSM {cell('matrix_hsm')}  +stage {cell('matrix_stage')}"
          f"  full {cell('full')}  adobe {cell('adobe_matrix')} | full train {tr['full']['dE76_mean']:4.2f}"
          f" | shift px {ref[0]:4.2f}->{min(ref):4.2f} tex {r['texture_limit']:.3f} n {r['samples_train_test']}"
          f" | prep {t[0]:.0f}s fit {t[1]:.0f}s", flush=True)


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("raw_dir")
    ap.add_argument("dng_dir")
    ap.add_argument("out_dir")
    ap.add_argument("--only", help="substring filter on file names")
    ap.add_argument("--no-png", action="store_true", help="skip diagnostic images (faster)")
    ap.add_argument("-j", "--workers", type=int, help="parallel processes (default: cores-1)")
    ap.add_argument("--hsm-smooth", type=float, default=0.3,
                    help="HueSatMap smoothness weight (0.3 best on held-out blocks in the 9-camera sweep)")
    ap.add_argument("--hsm-id", type=float, default=0.1, help="HueSatMap pull-to-identity weight")
    ap.add_argument("--hsm-dims", default="24x9", help="hue x saturation divisions")
    ap.add_argument("--samples", type=int, default=10000, help="samples per train/test set")
    a = ap.parse_args()
    main(a.raw_dir, a.dng_dir, a.out_dir, a.only, not a.no_png, a.workers,
         hsm_smooth=a.hsm_smooth, hsm_id=a.hsm_id, n_samples=a.samples,
         hsm_dims=tuple(int(v) for v in a.hsm_dims.lower().split("x")))
