"""
Compare the fit of the program (submodules/lookfit) with tools/profile_fit on the same photos.

usage: python compare_look_fit.py <look_fit_check.exe> <list of photos> <work folder> [-j N] [--repaired]
The list has one full path per line. The work folder keeps the aligned photos of the Python tool for the next run.
Both variants of a look are compared: the errors on unseen scenes, the photos that are skipped, and the looks themselves
on 5000 colours of these photos. The look of the Python tool from another random draw of samples shows how much of a
difference is chance. The same numbers for 5000 random colours, most of them far stronger than in photos, have no limit.
--repaired runs the Python tool without two weaknesses that the program does not have: it reduces pictures by whole
pixels, which moves colours by up to half a pixel, and its first curve is flat above white, where the solver can get stuck.
Use another work folder for it.
"""
import argparse
import json
import os
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "profile_fit"))
import multi_fit as mf
import numpy as np
import profile_fit as pf

VARIANTS = ("matrix", "matrix_stage")
MAX_ERROR_DIFFERENCE, MAX_LOOK_DIFFERENCE = 0.15, 0.5
NO_MAP = (None, 0, 0)


def fit(samples, variant):
    # multi_fit.py starts every fit at the matrix of the first photo, also those that must not know this photo
    start = pf.start_matrix(samples[0]["info"])
    return mf.fit_profile(samples, *NO_MAP, with_hsm=False, with_stage=variant == "matrix_stage", start=start)


def fit_job(job):
    """The look of all scenes, or the error on the one that is left out."""
    scenes, left_out, variant = job
    if left_out is None:
        prof, gains = fit(scenes, variant)
        look = {"matrix_cam_wb_to_srgb": prof.m.tolist(), "tone_curve": mf.display_curve(prof, scenes, gains)}
        if prof.stage is not None:
            look["colour_stage"] = mf.colour_stage.to_json(prof.stage)
        return look
    prof, _ = fit(scenes[:left_out] + scenes[left_out + 1:], variant)
    s = scenes[left_out]
    return mf.de(prof.predict(s["xt"], mf.fit_gain(prof.predict, s["x"], s["t"])), s["tt"])


def reduce_rows(a, count):
    """Mean of the exact area under each new row."""
    sums = np.concatenate([np.zeros((1,) + a.shape[1:]), np.cumsum(a, 0, dtype=np.float64)])
    edges = np.linspace(0, len(a), count + 1)
    whole = np.minimum(edges.astype(int), len(a) - 1)
    part = (edges - whole).reshape((-1,) + (1,) * (a.ndim - 1))
    return (np.diff(sums[whole] * (1 - part) + sums[whole + 1] * part, axis=0) * count / len(a)).astype(np.float32)


def rising_curve(x_lum, y_lum):
    scale = np.median(pf.srgb_decode(y_lum)) / max(np.median(x_lum), 1e-6)
    return np.log(np.expm1(np.diff((pf.KNOTS * scale) ** (1 / 2.2))))


def repair():
    pf.resize = lambda img, w, h: reduce_rows(reduce_rows(img, h).swapaxes(0, 1), w).swapaxes(0, 1)
    pf.curve_init = rising_curve


def nothing():
    pass


def lighten(samples, count):
    return [{"x": s["x"][:count], "t": s["t"][:count], "xt": s["xt"], "tt": s["tt"], "info": s["info"]}
            for s in samples]


def run_python(photos, folder, workers, prepare_tool):
    names = [os.path.basename(p) for p in photos]
    jobs = [(p, "", os.path.join(folder, os.path.splitext(n)[0] + ".npz")) for p, n in zip(photos, names)]
    prepare_tool()
    with ProcessPoolExecutor(workers, initializer=prepare_tool) as pool:
        prepared = list(pool.map(mf._prepare, jobs))
        skipped = {n: reason for n, (_, reason) in zip(names, prepared) if reason}
        samples = [pf.load_samples(c, 6000) for c, _ in prepared if c]
        groups = mf.group_scenes(samples)
        for g in groups:
            skipped.update({samples[i]["meta"]["file"]: "same scene" for i in g[1:]})
        scenes = [samples[g[0]] for g in groups]
        while True:
            per_scene = max(1000, mf.MAX_FIT_SAMPLES // len(scenes))
            light = lighten(scenes, per_scene)
            places = [None] + list(range(len(scenes)) if len(scenes) > 1 else [])
            results = {v: list(pool.map(fit_job, [(light, i, v) for i in places])) for v in VARIANTS}
            files = [s["meta"]["file"] for s in scenes]
            lowest = [min(results[v][i + 1][0] for v in VARIANTS) for i in range(len(places) - 1)]
            limit = max(mf.EXTREME_ERROR, mf.EXTREME_RATIO * float(np.median(lowest))) if lowest else np.inf
            extreme = [i for i, e in enumerate(lowest) if e > limit]
            if not extreme or "extreme" in skipped.values() or len(scenes) - len(extreme) < mf.GOOD_SCENES:
                break
            skipped.update({files[i]: "extreme" for i in extreme})
            scenes = [s for i, s in enumerate(scenes) if i not in extreme]
        caches = {s["meta"]["file"]: c for s, c in zip(samples, [c for c, _ in prepared if c])}
        redrawn = lighten([pf.load_samples(caches[f], 6000, seed=1) for f in files], per_scene)
        again = list(pool.map(fit_job, [(redrawn, None, v) for v in VARIANTS]))
    _, gains = fit(light, "matrix")
    colours = np.concatenate([s["xt"] * g for s, g in zip(scenes, gains)]) / np.median(gains)
    colours = colours[np.random.default_rng(0).choice(len(colours), 5000, replace=False)]
    return {"skipped": skipped, "again": dict(zip(VARIANTS, again)), "colours": colours.tolist(), "looks": {v: results[v][0] for v in VARIANTS},
            "scenes": [{"file": f, **{v: results[v][i + 1] for v in VARIANTS}} for i, f in enumerate(files[:len(lowest)])]}


def show(look, camera):
    display = np.interp(camera @ np.array(look["matrix_cam_wb_to_srgb"]).T, look["tone_curve"]["x"], look["tone_curve"]["y"])
    if "colour_stage" not in look:
        return display
    stage = look["colour_stage"]
    chroma = (np.array(stage["chroma_matrix_cb_cr"]) - np.eye(2)).ravel()
    return mf.colour_stage.apply(display, np.r_[chroma, np.log(stage["saturation"]["gain"])])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("program")
    ap.add_argument("list")
    ap.add_argument("folder")
    ap.add_argument("-j", "--workers", type=int, default=3)
    ap.add_argument("--repaired", action="store_true")
    a = ap.parse_args()
    os.makedirs(a.folder, exist_ok=True)
    with open(a.list, encoding="utf8") as f:
        photos = f.read().split("\n")
    photos = [p.strip() for p in photos if p.strip()]
    result = os.path.join(a.folder, "program.json")
    named = os.path.join(a.folder, "photos.txt")
    with open(named, "w", encoding="utf8") as f:
        f.writelines(p + ("\tAdobeRGB" if pf.jpeg_colour_space(p) == "AdobeRGB" else "") + "\n" for p in photos)
    subprocess.run([a.program, named, result, str(a.workers)], check=True)
    with open(result, encoding="utf8") as f:
        ours = json.load(f)
    python = run_python(photos, a.folder, a.workers, repair if a.repaired else nothing)
    with open(os.path.join(a.folder, "python.json"), "w", encoding="utf8") as f:
        json.dump(python, f, indent=1)

    print(f"{ours['cameras']} {ours['picture_style']}: {ours['rating']} {ours['refusal']} {ours.get('chosen', '')}, "
          f"{ours['seconds']:.0f} s with {a.workers} threads, {ours['peak_megabytes']:.0f} MB")
    ok = set(ours["skipped"]) == set(python["skipped"])
    print("skipped:", ours["skipped"], "" if ok else f"DIFFERENT, Python: {python['skipped']}")
    theirs = {s["file"]: s for s in python["scenes"]}
    for s in ours["scenes"]:
        if s["file"] in theirs:
            print(f"    {s['file']:<30}" + "".join(f"  {v} {s[v][0]:5.2f} ({theirs[s['file']][v][0]:5.2f})" for v in VARIANTS))
    photo = np.array(python["colours"])
    strong = np.random.default_rng(0).random((5000, 3)) ** 2 * 0.8
    strong = strong @ np.linalg.inv(np.array(python["looks"]["matrix"]["matrix_cam_wb_to_srgb"])).T
    for v in VARIANTS if "looks" in ours else ():
        mean, other = (float(np.mean([s[v][0] for s in r["scenes"]])) for r in (ours, python))
        between, chance = ([mf.de(show(look, c), show(python["looks"][v], c))[0] for c in (photo, strong)]
                           for look in (ours["looks"][v], python["again"][v]))
        within = abs(mean - other) <= MAX_ERROR_DIFFERENCE and between[0] < MAX_LOOK_DIFFERENCE
        ok &= within
        print(f"{v:<13} unseen scenes {mean:.2f} (Python {other:.2f}); between the looks {between[0]:.2f} (chance "
              f"{chance[0]:.2f}), on random colours {between[1]:.2f} ({chance[1]:.2f}){'' if within else '  OUTSIDE THE LIMIT'}")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
