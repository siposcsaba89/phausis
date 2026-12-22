"""
DNG-style HueSatMap (ProfileHueSatMap) evaluation and fitting.

Semantics follow the DNG SDK's RefBaselineHueSatMap: the map is applied to linear ProPhoto RGB
(D50) in HSV with hue in [0, 6); each node holds (hue shift in degrees, saturation scale, value
scale); bilinear interpolation over (hue, saturation); the hue axis wraps, the last saturation
division is the upper bound. Value divisions are fixed to 1 (a "2.5D" map is not fitted here).

Data layout written out matches the DNG tag: index = (val * hue_divs + hue) * sat_divs + sat.
"""
import numpy as np
from scipy import optimize, sparse

XYZD50_TO_PROPHOTO = np.array([[1.3459433, -0.2556075, -0.0511118],
                               [-0.5445989, 1.5081673, 0.0205351],
                               [0.0, 0.0, 1.2118128]])


def rgb_to_hsv(rgb):
    r, g, b = rgb[:, 0], rgb[:, 1], rgb[:, 2]
    v = rgb.max(1)
    gap = v - rgb.min(1)
    safe = np.where(gap > 0, gap, 1.0)
    h = np.where(r == v, (g - b) / safe, np.where(g == v, 2 + (b - r) / safe, 4 + (r - g) / safe))
    h = np.where(h < 0, h + 6, h)
    h = np.where(gap > 0, h, 0.0)
    s = np.where((gap > 0) & (v > 0), gap / np.where(v > 0, v, 1.0), 0.0)
    return h, s, v


def hsv_to_rgb(h, s, v):
    h = np.mod(h, 6.0)
    i = np.floor(h).astype(int) % 6
    f = h - np.floor(h)
    p, q, t = v * (1 - s), v * (1 - s * f), v * (1 - s * (1 - f))
    sel = [np.stack(c, 1) for c in
           [(v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q)]]
    out = np.zeros((h.size, 3))
    for k in range(6):
        m = i == k
        out[m] = sel[k][m]
    return out


class HueSatMap:
    def __init__(self, hue_divs=24, sat_divs=9):
        self.hd, self.sd = hue_divs, sat_divs
        # parameters per node; saturation index 0 (neutral axis) is pinned to identity
        self.free_sat = sat_divs - 1
        self.n_nodes = hue_divs * self.free_sat

    # node (h, s) -> parameter slot, or -1 for the pinned neutral column
    def slot(self, hi, si):
        return np.where(si == 0, -1, hi * self.free_sat + (si - 1))

    def weights(self, h, s):
        """Per-pixel corner slots and bilinear weights, exactly as RefBaselineHueSatMap."""
        hs = h * (self.hd / 6.0)
        ss = s * (self.sd - 1)
        h0 = np.floor(hs).astype(int)
        s0 = np.minimum(np.floor(ss).astype(int), self.sd - 2)
        h1 = h0 + 1
        last = h0 >= self.hd - 1
        h0 = np.where(last, self.hd - 1, h0)
        h1 = np.where(last, 0, h1)
        hf = hs - h0
        sf = np.clip(ss - s0, 0.0, 1.0)
        corners = [(h0, s0, (1 - hf) * (1 - sf)), (h1, s0, hf * (1 - sf)),
                   (h0, s0 + 1, (1 - hf) * sf), (h1, s0 + 1, hf * sf)]
        slots = np.stack([self.slot(a, b) for a, b, _ in corners], 1)
        w = np.stack([c[2] for c in corners], 1)
        return slots, w

    @staticmethod
    def unpack(params, n):
        return params[:n], params[n:2 * n], params[2 * n:3 * n]  # hue deg, log sat, log val

    def apply(self, rgb, params, cache=None):
        h, s, v = rgb_to_hsv(rgb) if cache is None else cache[:3]
        slots, w = self.weights(h, s) if cache is None else cache[3:]
        dh, ls, lv = self.unpack(params, self.n_nodes)
        def interp(p):
            vals = np.where(slots >= 0, p[np.maximum(slots, 0)], 0.0)
            return (vals * w).sum(1)
        h2 = h + interp(dh) * (6.0 / 360.0)
        s2 = np.minimum(s * np.exp(interp(ls)), 1.0)
        v2 = v * np.exp(interp(lv))
        return hsv_to_rgb(h2, s2, v2)

    def precompute(self, rgb):
        h, s, v = rgb_to_hsv(rgb)
        return (h, s, v) + self.weights(h, s)

    def regularization(self, params, lam_smooth, lam_id):
        """Smoothness along hue (wrapping) and saturation, plus a weak pull to identity."""
        dh, ls, lv = self.unpack(params, self.n_nodes)
        out = []
        for p, unit in ((dh, 30.0), (ls, 1.0), (lv, 1.0)):
            g = p.reshape(self.hd, self.free_sat) / unit
            out += [lam_smooth * (np.roll(g, -1, 0) - g).ravel(),
                    lam_smooth * np.diff(np.concatenate([np.zeros((self.hd, 1)), g], 1), axis=1).ravel(),
                    lam_id * g.ravel()]
        return np.concatenate(out)

    def jac_sparsity(self, slots, n_data_rows_per_px=3):
        """Which parameters each residual depends on (data rows: its 4 corners; reg rows: neighbours)."""
        n, npx = self.n_nodes, slots.shape[0]
        rows, cols = [], []
        for c in range(4):
            ok = slots[:, c] >= 0
            px = np.flatnonzero(ok)
            for k in range(n_data_rows_per_px):
                for blk in range(3):
                    rows.append(px * n_data_rows_per_px + k)
                    cols.append(slots[ok, c] + blk * n)
        r0 = npx * n_data_rows_per_px
        grid = np.arange(n).reshape(self.hd, self.free_sat)
        reg_pairs = [(grid.ravel(), np.roll(grid, -1, 0).ravel()),                       # hue neighbour
                     (grid.ravel(), np.concatenate([grid[:, :1] * 0 - 1, grid[:, :-1]], 1).ravel()),  # sat
                     (grid.ravel(), np.full(n, -1))]                                     # identity
        for blk in range(3):
            for a, b in reg_pairs:
                rr = r0 + np.arange(n)
                rows += [rr]; cols += [a + blk * n]
                okb = b >= 0
                rows += [rr[okb]]; cols += [b[okb] + blk * n]
                r0 += n
        rows, cols = np.concatenate(rows), np.concatenate(cols)
        return sparse.coo_matrix((np.ones(rows.size), (rows, cols)), shape=(r0, 3 * n)).tocsr()

    def fit(self, prophoto, target, render, lam_smooth=1.0, lam_id=0.1, max_nfev=60):
        """prophoto: N x 3 linear ProPhoto input; render(rgb_prophoto) -> N x 3 prediction in the
        target's (display) space; target: N x 3."""
        cache = self.precompute(prophoto)
        slots = cache[3]

        def resid(p):
            pred = render(self.apply(prophoto, p, cache))
            return np.concatenate([(pred - target).ravel(), self.regularization(p, lam_smooth, lam_id)])

        p0 = np.zeros(3 * self.n_nodes)
        res = optimize.least_squares(resid, p0, jac_sparsity=self.jac_sparsity(slots), loss="soft_l1",
                                     f_scale=0.02, tr_solver="lsmr", max_nfev=max_nfev)
        self.params = res.x
        return res.x

    def to_dng(self, params=None):
        """(dims, flat data) in DNG ProfileHueSatMapData order: (hue shift deg, sat scale, val scale)."""
        dh, ls, lv = self.unpack(self.params if params is None else params, self.n_nodes)
        data = np.zeros((self.hd, self.sd, 3))
        data[:, :, 1:] = 1.0
        g = lambda p: p.reshape(self.hd, self.free_sat)
        data[:, 1:, 0] = g(dh)
        data[:, 1:, 1] = np.exp(g(ls))
        data[:, 1:, 2] = np.exp(g(lv))
        return [self.hd, self.sd, 1], data.reshape(-1).round(5).tolist()
