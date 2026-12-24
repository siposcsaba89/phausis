"""
How bright our export with default settings is beside the JPEG that the camera has stored in the file.

usage: python brightness.py FILE... --cli PIXELLIGHT_CLI

Gives the median difference in stops over the middle tones, positive when ours is brighter, and the middle half of the
differences. For RAF also the RawExposureBias and the dynamic range of the JPEG in percent. Photos with a saved edit are
left out. The settings of the user are not touched. Needs rawpy, Pillow and numpy.
"""
import argparse
import os
import struct
import tempfile

import numpy as np
from PIL import Image

from contact_sheet import camera_jpeg, export

SIZE = (150, 100)
MIDDLE_TONES = (0.03, 0.45)
CLIPPED = 0.9
BIAS = 0x9650
DYNAMIC_RANGE, CHOSEN_RANGE, AUTO_RANGE = 0x1402, 0x1403, 0x140B


def light(image):
    size = SIZE if image.width >= image.height else SIZE[::-1]
    values = np.asarray(image.convert("RGB").resize(size, Image.Resampling.BOX)).astype(float) / 255
    return np.where(values <= 0.04045, values / 12.92, ((values + 0.055) / 1.055) ** 2.4)


def difference(ours, camera):
    ours, camera = light(ours), light(camera)
    a, b = (np.maximum(picture @ (0.2126, 0.7152, 0.0722), 1e-5) for picture in (ours, camera))
    both = np.sqrt(a * b)
    used = (both > MIDDLE_TONES[0]) & (both < MIDDLE_TONES[1]) & (ours.max(-1) < CLIPPED) & (camera.max(-1) < CLIPPED)
    return (*np.percentile(np.log2(a / b)[used], (50, 25, 75)), used.mean()) if used.sum() > 200 else None


def records(data):
    at = struct.unpack_from(">I", data, 92)[0]
    count, at, found = struct.unpack_from(">I", data, at)[0], at + 4, {}
    for _ in range(count):
        tag, size = struct.unpack_from(">HH", data, at)
        found[tag] = data[at + 4:at + 4 + size]
        at += 4 + size
    return found


def fujifilm(path):
    with open(path, "rb") as f:
        data = f.read()
    bias = records(data).get(BIAS)
    notes = {}
    at = data.find(b"FUJIFILM\x0c\x00\x00\x00")
    if at >= 0:
        for i in range(struct.unpack_from("<H", data, at + 12)[0]):
            tag, kind, count, value = struct.unpack_from("<HHII", data, at + 14 + 12 * i)
            notes[tag] = value & 0xFFFF if kind == 3 else value
    bias = "%5.2f" % (lambda pair: pair[0] / pair[1])(struct.unpack(">hh", bias[:4])) if bias else "    -"
    return f"  bias {bias}  range setting {notes.get(DYNAMIC_RANGE)}  chosen {notes.get(CHOSEN_RANGE)}  automatic {notes.get(AUTO_RANGE)}"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("files", nargs="+", metavar="FILE")
    parser.add_argument("--cli", required=True)
    args = parser.parse_args()
    files = [path for path in args.files if not os.path.exists(path + ".pixellight.json")]
    with tempfile.TemporaryDirectory() as folder:
        exported = export(os.path.abspath(args.cli), files, folder, 1200)
        medians = []
        for path in files:
            item, camera = exported[os.path.normcase(os.path.abspath(path))], camera_jpeg(path)
            name = os.path.basename(path)
            if not item.get("file") or camera is None:
                print(f"{name:28} {item.get('error', 'no JPEG in the file').rsplit(': ', 1)[-1]}")
                continue
            with Image.open(item["file"]) as ours:
                found = difference(ours, camera)
            if not found:
                print(f"{name:28} too few middle tones")
                continue
            medians.append(found[0])
            extra = fujifilm(path) if path.lower().endswith(".raf") else ""
            print("%-28s %+5.2f  (%+5.2f to %+5.2f, %2.0f %% of the picture)%s" % (name, *found[:3], 100 * found[3], extra))
    if medians:
        print("%-28s %+5.2f  (middle half %+5.2f to %+5.2f, %d photos)" % ("median", *np.percentile(medians, (50, 25, 75)), len(medians)))


if __name__ == "__main__":
    main()
