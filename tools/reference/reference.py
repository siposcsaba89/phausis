"""
Create reference images from the current pipeline and compare later results with them.

usage: python reference.py create  <reference_render.exe> <photo_dir> <reference_dir>
       python reference.py compare <reference_render.exe> <photo_dir> <reference_dir> [--keep DIR]

References are valid for one graphics chip and are stored in <reference_dir>/<chip>. "compare" renders everything
again, prints one line per changed image and ends with exit code 1 when an image is outside the tolerance.
For those images it writes reference | result | difference pictures to <reference_dir>/<chip>_failed.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
PROFILES = os.path.join(ROOT, "submodules", "plengine", "examples", "plimgui", "profiles")
REPOSITORIES = (".", "submodules/CVLight", "submodules/napalm")
MAX_DIFFERENCE = 0.002
MAX_DIFFERENCE_8BIT = 1.01 / 255
MEAN_DIFFERENCE = 0.0001
MOVED_HISTOGRAM_SHARE = 0.001
WORKERS = 4
ROWS = 256


def photos(photo_dir):
    lines = open(os.path.join(HERE, "photos.txt"), encoding="utf8").read().splitlines()
    return [(name, os.path.join(photo_dir, path)) for name, path in (line.split(None, 1) for line in lines if line)]


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def git(repository, *args):
    return subprocess.run(["git", "-C", os.path.join(ROOT, repository), *args],
                          capture_output=True, text=True, check=True).stdout.strip()


def render(a, out):
    names = photos(a.photo_dir)
    for name in ["synthetic"] + [name for name, _ in names]:
        os.makedirs(os.path.join(out, name))
    command = [os.path.abspath(a.renderer), str(a.platform), str(a.device), os.path.abspath(out), PROFILES]
    for name, path in names:
        command += [name, os.path.abspath(path)]
    with tempfile.TemporaryDirectory() as no_kernel_cache:
        done = subprocess.run(command, cwd=no_kernel_cache, capture_output=True, text=True)
    if done.returncode:
        sys.exit(f"rendering failed ({done.returncode})\n{done.stdout}\n{done.stderr}")
    chip = re.search(r"Selected device name: (.*)", done.stdout).group(1).strip("\0 ")
    platform = re.search(r"Selected platform vendor: (.*)", done.stdout).group(1).replace("\0", "").strip()
    inputs = {name: sha256(path) for name, path in names}
    inputs.update({f"profiles/{f}": sha256(os.path.join(PROFILES, f)) for f in sorted(os.listdir(PROFILES))
                   if f.endswith(".json")})
    return {"chip": chip, "platform": platform, "inputs": inputs,
            "code": {r: {"commit": git(r, "rev-parse", "HEAD"),
                         "changed_files": git(r, "status", "--porcelain", "--untracked-files=no").splitlines()}
                     for r in REPOSITORIES}}


def arrays(directory):
    return sorted(os.path.relpath(os.path.join(d, f), directory).replace("\\", "/")
                  for d, _, files in os.walk(directory) for f in files if f.endswith(".npy"))


def compare_histogram(old, new):
    moved = np.abs(old.astype(np.int64) - new.astype(np.int64)).sum() / 2 / max(int(old.sum()), 1)
    return {"ok": bool(moved <= MOVED_HISTOGRAM_SHARE), "identical": bool((old == new).all()),
            "text": f"{moved:.4%} of the pixels moved to another bin"}


def compare_image(old, new):
    scale = np.iinfo(old.dtype).max if old.dtype.kind == "u" else 1.0
    identical, worst, total, position = True, 0.0, 0.0, None
    for y in range(0, len(old), ROWS):
        p, q = old[y:y + ROWS], new[y:y + ROWS]
        if np.array_equal(p, q, equal_nan=p.dtype.kind == "f"):
            continue
        identical = False
        d = np.abs(p.astype(np.float32) - q.astype(np.float32)) / scale
        d[np.isnan(p) & np.isnan(q)] = 0
        d = np.nan_to_num(d, nan=np.inf, posinf=np.inf)
        total += float(d.sum(dtype=np.float64))
        if d.max() > worst:
            worst = float(d.max())
            row, column, _ = np.unravel_index(d.argmax(), d.shape)
            position = (int(column), int(row) + y)
    mean = total / old.size
    limit = MAX_DIFFERENCE_8BIT if old.dtype == np.uint8 else MAX_DIFFERENCE
    return {"ok": worst <= limit and mean <= MEAN_DIFFERENCE, "identical": identical,
            "text": f"mean {mean:.6f}, max {worst:.6f} at {position}"}


def compare_file(reference, result, name):
    if not os.path.exists(os.path.join(result, name)):
        return name, {"ok": False, "identical": False, "text": "missing in the new result"}
    if not os.path.exists(os.path.join(reference, name)):
        return name, {"ok": False, "identical": False, "text": "has no reference"}
    old, new = (np.load(os.path.join(d, name), mmap_mode="r") for d in (reference, result))
    if old.shape != new.shape or old.dtype != new.dtype:
        text = f"{old.dtype}{old.shape} became {new.dtype}{new.shape}"
        return name, {"ok": False, "identical": False, "text": text}
    return name, (compare_histogram if name.endswith("histogram.npy") else compare_image)(old, new)


def picture(reference, result, name, path):
    old, new = (np.load(os.path.join(d, name), mmap_mode="r") for d in (reference, result))
    if old.ndim != 3 or old.shape != new.shape:
        return
    scale = np.iinfo(old.dtype).max if old.dtype.kind == "u" else 1.0
    step = max(1, old.shape[1] // 900)
    p, q = (np.nan_to_num(np.asarray(a[::step, ::step, :3], np.float32) / scale) for a in (old, new))
    difference = np.abs(p - q)
    difference /= max(float(difference.max()), 1e-9)
    joined = np.concatenate([np.broadcast_to(i, i.shape[:2] + (3,)) for i in (p, q, difference)], 1)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    Image.fromarray((joined.clip(0, 1) * 255).astype(np.uint8)).save(path)


def compare(reference, result, failed_dir):
    names = sorted(set(arrays(reference)) | set(arrays(result)))
    with ThreadPoolExecutor(WORKERS) as pool:
        rows = list(pool.map(lambda name: compare_file(reference, result, name), names))
    for name, row in rows:
        if not row["identical"]:
            print(f"{'close ' if row['ok'] else 'FAILED'} {name}: {row['text']}")
    failed = [name for name, row in rows if not row["ok"]]
    for name in failed:
        if os.path.exists(os.path.join(reference, name)) and os.path.exists(os.path.join(result, name)):
            picture(reference, result, name, os.path.join(failed_dir, name[:-4] + ".png"))
    identical = sum(row["identical"] for _, row in rows)
    print(f"{len(rows)} images: {identical} identical, {len(rows) - identical - len(failed)} close, {len(failed)} failed")
    return bool(rows) and not failed


def chip_dir(a, info):
    return os.path.join(a.reference_dir, re.sub(r"[^\w-]+", "_", info["chip"]))


def create(a, work):
    info = render(a, work)
    target = chip_dir(a, info)
    if os.path.exists(target):
        sys.exit(f"{target} already exists. Move it away first, references are never overwritten.")
    json.dump(info, open(os.path.join(work, "manifest.json"), "w", encoding="utf8"), indent=1)
    os.rename(work, target)
    print(f"{len(arrays(target))} references for {info['chip']} written to {target}")
    return True


def check(a, work):
    info = render(a, work)
    reference = chip_dir(a, info)
    manifest = os.path.join(reference, "manifest.json")
    if not os.path.exists(manifest):
        sys.exit(f"no references for {info['chip']} in {a.reference_dir}")
    old = json.load(open(manifest, encoding="utf8"))
    changed = sorted(k for k in set(old["inputs"]) | set(info["inputs"])
                     if old["inputs"].get(k) != info["inputs"].get(k))
    if changed:
        print("WARNING: inputs differ from those of the references:", ", ".join(changed))
    if old["platform"] != info["platform"]:
        print(f"WARNING: driver changed from {old['platform']} to {info['platform']}")
    failed_dir = reference + "_failed"
    if os.path.exists(failed_dir):
        shutil.rmtree(failed_dir)
    ok = compare(reference, work, failed_dir)
    if a.keep:
        shutil.copytree(work, a.keep)
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("create", "compare"))
    parser.add_argument("renderer")
    parser.add_argument("photo_dir")
    parser.add_argument("reference_dir")
    parser.add_argument("--platform", type=int, default=0)
    parser.add_argument("--device", type=int, default=0)
    parser.add_argument("--keep", help="copy the new results into this new directory")
    a = parser.parse_args()
    os.makedirs(a.reference_dir, exist_ok=True)
    work = tempfile.mkdtemp(prefix="rendering_", dir=a.reference_dir)
    try:
        ok = (create if a.command == "create" else check)(a, work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
