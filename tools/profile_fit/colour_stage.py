"""
Second colour stage, applied after the tone curve on display-encoded RGB.

Camera JPEG engines adjust colour again after the tone curve, in a luma/chroma space. The stage is
    Y  = 0.299 R + 0.587 G + 0.114 B
    [Cb', Cr'] = saturation(Y) * K * [B - Y, R - Y]        (K: 2x2, saturation: piecewise linear in Y)
Luma is unchanged and neutrals stay neutral. This is NOT expressible in a DNG profile; a renderer
needs one extra step after the tone curve.
"""
import numpy as np
from scipy import optimize

LUMA = np.array([0.299, 0.587, 0.114])
LUMA_KNOTS = np.array([0.0, 0.15, 0.35, 0.55, 0.75, 1.0])
N_PARAMS = 4 + len(LUMA_KNOTS)  # K - identity (row-major), log saturation at the knots


def apply(display_rgb, q):
    y = display_rgb @ LUMA
    c = np.stack([display_rgb[:, 2] - y, display_rgb[:, 0] - y], 1) @ (np.eye(2) + q[:4].reshape(2, 2)).T
    c *= np.exp(np.interp(y, LUMA_KNOTS, q[4:]))[:, None]
    r, b = y + c[:, 1], y + c[:, 0]
    return np.stack([r, (y - LUMA[0] * r - LUMA[2] * b) / LUMA[1], b], 1)


def fit(xs, ts, m, p, gains, max_nfev=40, pull=0.0):
    """Refine matrix, tone curve and per-image gains together with the stage, starting from an
    existing fit. xs/ts: per-image lists of N x 3 arrays. Returns m, p, gains, q."""
    import profile_fit as pf
    from multi_fit import PRIOR_ROWS

    x, t, k = np.concatenate(xs), np.concatenate(ts), len(xs)
    img = np.concatenate([np.full(len(a), i) for i, a in enumerate(xs)])
    np_ = len(p)
    wp = pull * np.sqrt(3 * len(x) / k / PRIOR_ROWS)

    def split(v):
        return pf.unpack_m(v[:6]), v[6:6 + np_], np.exp(np.r_[0.0, v[6 + np_:5 + np_ + k]]), v[5 + np_ + k:]

    def resid(v):
        m_, p_, g_, q_ = split(v)
        pred = apply(pf.curve_eval(g_[img][:, None] * (x @ m_.T), p_), q_)
        # overall chroma scale is shared between K and saturation: keep the latter smooth and centred
        return np.r_[(pred - t).ravel(), 0.3 * np.diff(q_[4:]), 0.3 * q_[4:].mean(), wp * np.repeat(v[:6], PRIOR_ROWS)]

    v0 = np.r_[pf.pack_m(m), p, np.log(np.asarray(gains[1:]) / gains[0]), np.zeros(N_PARAMS)]
    return split(optimize.least_squares(resid, v0, loss="soft_l1", f_scale=0.02, max_nfev=max_nfev).x)


def to_json(q):
    return {"luma_weights": LUMA.tolist(), "chroma_matrix_cb_cr": (np.eye(2) + q[:4].reshape(2, 2)).round(5).tolist(),
            "saturation": {"luma": LUMA_KNOTS.tolist(), "gain": np.exp(q[4:]).round(5).tolist()}}
