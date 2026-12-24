"""
Compare the sensor data and the basic values of rawdecode with LibRaw, which is only used here and never shipped.

usage: python compare_libraw.py FOLDER_OR_FILE... [--csv FILE]

Needs rawpy and a built rawdecode_c, the newest one below build/ or the one in RAWDECODE_DLL. Exit code 1 when a sample,
the size, the colour filters, the orientation, the black level or the white balance differ. White level and crop are only
shown, because the two programs choose them in different ways.
"""
import argparse
import csv
import os
import sys
import time

import numpy as np
import rawpy

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "profile_fit"))
import raw_decode

EXIF_ORIENTATION = {0: 1, 3: 3, 5: 8, 6: 6}
BLACK_TOLERANCE = 2.0
BALANCE_TOLERANCE = 0.005
PATTERN_SIZE = 6


def read_ours(path):
    start = time.perf_counter()
    raw = raw_decode.decode(path)
    seconds = time.perf_counter() - start
    x, y, _, _ = raw["crop"]
    size = len(raw["cfa"])
    return {"samples": raw["bayer"], "crop": raw["crop"], "orientation": raw["orientation"], "black": raw["black"],
            "white": raw["white"], "balance": raw["wb"], "model": raw["model"], "seconds": seconds,
            "colours": np.array([[raw["cfa"][r % size, c % size] for c in range(x, x + PATTERN_SIZE)]
                                 for r in range(y, y + PATTERN_SIZE)])}


def read_libraw(path, origin):
    start = time.perf_counter()
    with rawpy.imread(path) as raw:
        samples = raw.raw_image.copy()
        seconds = time.perf_counter() - start
        sizes, pattern = raw.sizes, raw.raw_pattern
        balance = np.array(raw.camera_whitebalance[:3], float)
        names = raw.color_desc.decode()
        colour = np.vectorize(lambda site: "RGB".index(names[site]))
        rows = [(origin[1] - sizes.top_margin + i) % len(pattern) for i in range(PATTERN_SIZE)]
        columns = [(origin[0] - sizes.left_margin + i) % len(pattern) for i in range(PATTERN_SIZE)]
        return {"samples": samples, "crop": (sizes.left_margin, sizes.top_margin, sizes.width, sizes.height),
                "orientation": EXIF_ORIENTATION.get(sizes.flip, 1), "black": float(np.mean(raw.black_level_per_channel)),
                "white": float(raw.white_level), "balance": balance / balance[1], "seconds": seconds,
                "colours": colour(pattern[np.ix_(rows, columns)])}


def compare(ours, theirs):
    a, b = ours["samples"], theirs["samples"]
    height, width = min(a.shape[0], b.shape[0]), min(a.shape[1], b.shape[1])
    difference = np.abs(a[:height, :width].astype(np.int32) - b[:height, :width])
    count = int(np.count_nonzero(difference))
    problems = [name for name, is_wrong in {
        "samples": count > 0,
        "size": a.shape != b.shape,
        "colours": not np.array_equal(ours["colours"], theirs["colours"]),
        "orientation": ours["orientation"] != theirs["orientation"],
        "black": abs(ours["black"] - theirs["black"]) > BLACK_TOLERANCE,
        "white balance": not np.allclose(ours["balance"], theirs["balance"], rtol=BALANCE_TOLERANCE, atol=0),
    }.items() if is_wrong]
    return count, int(difference.max(initial=0)), problems


def pair(ours, theirs):
    return ours if ours == theirs else f"{ours} / {theirs}"


def describe(path):
    row = {"file": os.path.basename(path)}
    try:
        ours = read_ours(path)
    except raw_decode.UnsupportedRaw as e:
        return {**row, "result": "refused: " + str(e).removeprefix(path + ": ")}
    try:
        theirs = read_libraw(path, ours["crop"])
    except rawpy.LibRawError as e:
        return {**row, "result": f"LibRaw cannot read it: {e}"}
    count, largest, problems = compare(ours, theirs)
    size = lambda raw: "x".join(map(str, raw["samples"].shape[::-1]))
    balance = lambda raw: "{:.4f} {:.4f}".format(raw["balance"][0], raw["balance"][2])
    return {**row, "result": "DIFFERENT: " + ", ".join(problems) if problems else "identical", "model": ours["model"],
            "size": pair(size(ours), size(theirs)), "crop": pair(str(ours["crop"]), str(theirs["crop"])),
            "colours": "".join("RGB"[c] for c in ours["colours"][:2, :2].flat),
            "orientation": pair(ours["orientation"], theirs["orientation"]),
            "black": pair(round(ours["black"], 1), round(theirs["black"], 1)), "white": pair(ours["white"], theirs["white"]),
            "white balance": pair(balance(ours), balance(theirs)), "different samples": count, "largest difference": largest,
            "ms": "{:.0f} / {:.0f}".format(ours["seconds"] * 1000, theirs["seconds"] * 1000)}


def files_in(places):
    for place in places:
        if os.path.isfile(place):
            yield place
        for folder, _, names in os.walk(place):
            yield from (os.path.join(folder, name) for name in sorted(names) if raw_decode.supported(name))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("places", nargs="+", metavar="FOLDER_OR_FILE")
    parser.add_argument("--csv", metavar="FILE")
    args = parser.parse_args()
    rows = []
    for path in files_in(args.places):
        rows.append(row := describe(path))
        print("  ".join(f"{name} {value}" if name not in ("file", "result", "model") else str(value)
                        for name, value in row.items()), flush=True)
    if not rows:
        parser.error("no raw file of a known format")
    if args.csv:
        with open(args.csv, "w", newline="", encoding="utf-8") as f:
            table = csv.DictWriter(f, max(rows, key=len))
            table.writeheader()
            table.writerows(rows)
    different = [row for row in rows if row["result"].startswith("DIFFERENT")]
    identical = sum(row["result"] == "identical" for row in rows)
    print(f"\n{identical} identical, {len(different)} different, {len(rows) - identical - len(different)} not compared")
    for row in different:
        print(f"  {row['file']}: {row['result']}")
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main())
