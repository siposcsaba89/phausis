"""
Fit one "camera look" profile per camera from several raw files (each with its embedded camera JPEG),
and test how well it generalises with leave-one-image-out (LOO).

Shared per camera : 3x3 matrix (camera WB -> linear sRGB), HueSatMap (DNG layout), tone curve,
                    second colour stage after the curve (colour_stage.py)
Per image         : white balance (from the file) and one exposure gain (camera AE / DR settings vary)

Same-scene files (e.g. one shot saved in several raw modes) are merged into one scene so that LOO
never tests on a scene it was trained on.

usage: python multi_fit.py <raw_dir> <linear_dng_dir> <out_dir> [-j N] [--only NAME]
Caches are shared with profile_fit.py (<out_dir>/cache/*.npz).
"""
import argparse
import collections
import json
import os
import sys

for _v in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ.setdefault(_v, "1")

import numpy as np
from scipy import optimize

import colour_stage
import profile_fit as pf
from hsm import HueSatMap


# ----------------------------------------------------------------------------- model with per-image gain
PRIOR_ROWS = 100  # splitting the penalty over many rows keeps the robust loss quadratic for it
MAKER_PULL = 0.1


def fit_multi(xs, ts, fixed_m=None, prior=0.0):
    """Shared matrix + curve, per-image log gain (image 0 fixed). Returns m, curve params, gains."""
    x, t = np.concatenate(xs), np.concatenate(ts)
    img = np.concatenate([np.full(len(a), i) for i, a in enumerate(xs)])
    k, nq = len(xs), (0 if fixed_m is not None else 6)
    ng = k - 1
    p0 = pf.curve_init(pf.lum(x[None])[0], pf.lum(t[None])[0])
    ratio = [np.median(pf.srgb_decode(pf.lum(b[None])[0])) / max(np.median(pf.lum(a[None])[0]), 1e-6)
             for a, b in zip(xs, ts)]
    lg0 = np.log(np.array(ratio[1:]) / ratio[0]) if ng else np.zeros(0)
    q0 = pf.pack_m(np.eye(3)) if nq else np.zeros(0)
    n = len(x)
    wp = prior * np.sqrt(3 * n / k / PRIOR_ROWS) if nq else 0.0

    def split(params):
        m = fixed_m if fixed_m is not None else pf.unpack_m(params[:nq])
        g = np.exp(np.concatenate([[0.0], params[nq:nq + ng]]))
        return m, g, params[nq + ng:]

    def model(params):
        m, g, p = split(params)
        return pf.curve_eval(g[img][:, None] * (x @ m.T), p)

    def jac(params):
        m, g, p = split(params)
        z = (g[img][:, None] * (x @ m.T)).ravel()
        _, dz, dp = pf.curve_eval_grad(z, p)
        j = np.zeros((3 * n, nq + ng + len(p)))
        j[:, nq + ng:] = dp
        if nq:
            for r in range(3):
                rows = np.arange(n) * 3 + r
                for q, col in enumerate(pf.M_IDX[r]):
                    j[rows, 2 * r + q] = dz[rows] * g[img] * (x[:, col] - x[:, r])
        for gi in range(ng):
            px = np.flatnonzero(img == gi + 1)
            rows = (px[:, None] * 3 + np.arange(3)).ravel()
            j[rows, nq + gi] = dz[rows] * z[rows]
        if wp:
            pj = np.zeros((nq * PRIOR_ROWS, j.shape[1]))
            pj[np.arange(len(pj)), np.repeat(np.arange(nq), PRIOR_ROWS)] = wp
            j = np.concatenate([j, pj])
        return j

    def resid(params):
        r = (model(params) - t).ravel()
        return np.concatenate([r, wp * np.repeat(params[:nq], PRIOR_ROWS)]) if wp else r

    res = optimize.least_squares(resid, np.concatenate([q0, lg0, p0]),
                                 jac=jac, loss="soft_l1", f_scale=0.02, max_nfev=200, tr_solver="lsmr")
    m, g, p = split(res.x)
    return m, p, g


def fit_gain(predict, x, t):
    """Fit one exposure gain for a new image: predict(x, gain) -> display prediction."""
    def cost(lg):
        r = (predict(x, np.exp(lg)) - t).ravel() / 0.02
        return np.sum(2 * (np.sqrt(1 + r * r) - 1))  # soft_l1
    return float(np.exp(optimize.minimize_scalar(cost, bounds=(-4, 4), method="bounded").x))


def to_prophoto(x, m):
    return np.maximum((x @ m.T) @ pf.S2P.T, 0.0)


class Profile:
    """Fitted camera profile: matrix, tone curve, optional HueSatMap and second colour stage."""

    def __init__(self, m, p, hsm=None, stage=None):
        self.m, self.p, self.hsm, self.stage = m, p, hsm, stage

    def finish(self, linear_srgb):
        d = pf.curve_eval(linear_srgb, self.p)
        return d if self.stage is None else colour_stage.apply(d, self.stage)

    def predict(self, x, gain, use_hsm=True):
        if use_hsm and self.hsm is not None:
            pp = self.hsm.apply(to_prophoto(x, self.m), self.hsm.params)
            return self.finish(gain * (pp @ pf.P2S.T))
        return self.finish(gain * (x @ self.m.T))


def fit_profile(samples, hsm_dims, hsm_smooth, hsm_id, fixed_m=None, with_hsm=True, with_stage=False, start=None):
    ts = [s["t"] for s in samples]
    base, pull = (np.eye(3), 0.0) if start is None else (start, MAKER_PULL)
    xs = [s["x"] @ base.T for s in samples]
    m, p, g = fit_multi(xs, ts, fixed_m=fixed_m, prior=pull)
    q = None
    if with_stage:
        m, p, g, q = colour_stage.fit(xs, ts, m, p, g, pull=pull)
    xs, m = [s["x"] for s in samples], m @ base
    prof = Profile(m, p, stage=q)
    if with_hsm:
        x, t = np.concatenate(xs), np.concatenate(ts)
        gs = np.concatenate([np.full(len(a), gi) for a, gi in zip(xs, g)])
        hsm = HueSatMap(*hsm_dims)
        hsm.fit(to_prophoto(x, m), t, lambda pp: prof.finish(gs[:, None] * (pp @ pf.P2S.T)),
                lam_smooth=hsm_smooth, lam_id=hsm_id)
        prof.hsm = hsm
    return prof, g


def de(pred, target):
    d = pf.delta_e76(pf.srgb_decode(pred), pf.srgb_decode(target))
    return float(d.mean()), float(np.percentile(d, 95))


# ----------------------------------------------------------------------------- per camera
def scene_key(jpeg):
    from PIL import Image
    a = np.asarray(Image.fromarray((pf.lum(jpeg) * 255).astype(np.uint8)).resize((64, 48)), np.float32)
    return (a - a.mean()) / (a.std() + 1e-6)


def group_scenes(samples):
    keys, groups = [scene_key(s["jpeg"]) for s in samples], []
    for i, kv in enumerate(keys):
        for g in groups:
            # same view reframed scores >= 0.50, different scenes <= 0.39 (Sony, Olympus, OM, Fuji sets)
            if max((kv * keys[j]).mean() for j in g) > 0.45:
                g.append(i)
                break
        else:
            groups.append([i])
    return groups


def _loo_fold(rest, s, file, hd, m_adobe, start):
    """Fit on `rest`; on the held-out scene fit only the exposure gain, then score its test blocks."""
    pr, _ = fit_profile(rest, *hd, start=start)
    pf_, _ = fit_profile(rest, *hd, with_stage=True, start=start)
    row = {"file": file}
    models = [("matrix", pr, False), ("matrix_hsm", pr, True), ("matrix_stage", pf_, False), ("full", pf_, True)]
    if m_adobe is not None:
        models.append(("adobe_matrix", fit_profile(rest, *hd, fixed_m=m_adobe, with_hsm=False)[0], False))
    for name, P, use in models:
        g = fit_gain(lambda x, gg: P.predict(x, gg, use), s["x"], s["t"])
        row[name] = de(P.predict(s["xt"], g, use), s["tt"])
    return row


def fit_camera(job, pool):
    """Runs in a thread; the CPU-heavy fits go to the shared process pool."""
    camera, caches, out_dir, opts = job
    try:
        samples = [pf.load_samples(c, opts["n_samples"]) for c in caches]
        groups = group_scenes(samples)
        # one representative file per scene (the others are the same picture in another raw mode)
        scenes = [samples[g[0]] for g in groups]
        hd = (opts["hsm_dims"], opts["hsm_smooth"], opts["hsm_id"])
        m_adobe, _ = pf.adobe_camera_to_srgb(scenes[0]["info"])
        start = pf.start_matrix(scenes[0]["info"]) if opts["maker_start"] else None
        light = [{k: s[k] for k in ("x", "t", "xt", "tt")} for s in scenes]
        full = pool.submit(fit_profile, light, *hd, with_stage=True, start=start)
        folds = [pool.submit(_loo_fold, light[:i] + light[i + 1:], light[i], s["meta"]["file"], hd, m_adobe, start)
                 for i, s in enumerate(scenes)] if len(scenes) >= 2 else []
        prof, gains = full.result()

        # in-sample: all scenes fitted together, scored on each scene's held-out blocks
        ins = {"matrix_stage": [], "full": []}
        for s, g in zip(scenes, gains):
            ins["matrix_stage"].append(de(prof.predict(s["xt"], g, use_hsm=False), s["tt"]))
            ins["full"].append(de(prof.predict(s["xt"], g), s["tt"]))

        loo = [f.result() for f in folds]

        dims, data = prof.hsm.to_dng()
        result = {
            "camera": camera, "files": [os.path.basename(c) for c in caches],
            "scenes": [[samples[i]["meta"]["file"] for i in g] for g in groups],
            "in_sample_test_blocks": {k: [list(v) for v in vals] for k, vals in ins.items()},
            "leave_one_scene_out": loo,
            "profile": {"matrix_cam_wb_to_srgb": prof.m.round(5).tolist(),
                        "forward_matrix_d50": (pf.SRGB_TO_XYZD50 @ prof.m).round(5).tolist(),
                        "hue_sat_map_dims": dims, "hue_sat_map_data": data,
                        "tone_curve": {"x": pf.KNOTS.round(6).tolist(),
                                       "y": pf.curve_eval(pf.KNOTS, prof.p).round(6).tolist()},
                        "colour_stage": colour_stage.to_json(prof.stage)},
        }
        safe = camera.replace(" ", "_").replace("/", "_")
        json.dump(result, open(os.path.join(out_dir, f"profile_{safe}.json"), "w"), indent=2)
        return result
    except Exception as e:
        import traceback
        return {"error": f"{camera}: {e!r}\n{traceback.format_exc()}"}


def _prepare(job):
    raw, dng, cache = job
    if not pf.cache_is_current(cache):
        pf.prepare(raw, dng, cache)
    return cache


def main():
    from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor, as_completed
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("raw_dir")
    ap.add_argument("dng_dir")
    ap.add_argument("out_dir")
    ap.add_argument("--only")
    ap.add_argument("-j", "--workers", type=int)
    ap.add_argument("--samples", type=int, default=6000, help="samples per image and split")
    ap.add_argument("--hsm-smooth", type=float, default=0.3)
    ap.add_argument("--hsm-id", type=float, default=0.1)
    ap.add_argument("--hsm-dims", default="24x9")
    ap.add_argument("--no-maker-start", action="store_true", help="ignore the matrix stored in the raw file")
    a = ap.parse_args()
    opts = {"n_samples": a.samples, "hsm_smooth": a.hsm_smooth, "hsm_id": a.hsm_id, "maker_start": not a.no_maker_start,
            "hsm_dims": tuple(int(v) for v in a.hsm_dims.lower().split("x"))}
    cache_dir = os.path.join(a.out_dir, "cache")
    os.makedirs(cache_dir, exist_ok=True)
    workers = a.workers or max(1, (os.cpu_count() or 2) - 1)

    prep = []
    for f in sorted(os.listdir(a.raw_dir)):
        base = os.path.splitext(f)[0]
        dng = os.path.join(a.dng_dir, base + ".dng")
        if (a.only and a.only.lower() not in base.lower()) or not (os.path.exists(dng) or pf.raw_decode.supported(f)):
            continue
        prep.append((os.path.join(a.raw_dir, f), dng, os.path.join(cache_dir, base + ".npz")))
    with ProcessPoolExecutor(workers) as ex:
        caches = list(ex.map(_prepare, prep))

    by_cam = collections.defaultdict(list)
    for c in caches:
        meta = json.loads(str(np.load(c)["meta"]))
        by_cam[meta["model"]].append(c)

    rows = []
    with ProcessPoolExecutor(workers) as pool, ThreadPoolExecutor(4) as ex:
        futs = [ex.submit(fit_camera, (cam, cs, a.out_dir, opts), pool) for cam, cs in sorted(by_cam.items())]
        for fut in as_completed(futs):
            r = fut.result()
            if "error" in r:
                print("FAILED", r["error"], flush=True)
                continue
            rows.append(r)
            loo = r["leave_one_scene_out"]
            line = f"{r['camera']:<26} files {len(r['files']):2d} scenes {len(r['scenes']):2d}"
            if loo:
                avg = lambda k: np.mean([row[k][0] if k in row else np.nan for row in loo])
                line += (f" | LOO dE mean: matrix {avg('matrix'):5.2f}  +HSM {avg('matrix_hsm'):5.2f}"
                         f"  +stage {avg('matrix_stage'):5.2f}  full {avg('full'):5.2f}  adobe {avg('adobe_matrix'):5.2f}")
            else:
                line += " | LOO n/a (one scene)"
            print(line, flush=True)
            for row in loo:
                print(f"    {row['file']:<34}" + "".join(
                    f"  {k} {row[k][0]:5.2f}/{row[k][1]:5.2f}" for k in ("matrix", "matrix_hsm", "matrix_stage", "full", "adobe_matrix") if k in row), flush=True)
    json.dump(rows, open(os.path.join(a.out_dir, "multi_summary.json"), "w"), indent=2)


if __name__ == "__main__":
    main()
