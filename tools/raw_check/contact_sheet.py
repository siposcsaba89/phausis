"""
Put the photos as PixelLight exports them beside the JPEGs that the cameras have stored in the files.

usage: python contact_sheet.py SHEET.jpg FILE... --cli PIXELLIGHT_CLI [--width 480]

Left the JPEG of the camera, right ours. Needs rawpy and Pillow. The settings of the user are not touched.
"""
import argparse
import io
import json
import os
import subprocess
import sys
import tempfile

import rawpy
from PIL import Image, ImageDraw, ImageOps

TEXT_HEIGHT = 18
GAP = 6
ORIENTATION_TAG = 0x0112
TURNS = {3: Image.Transpose.ROTATE_180, 5: Image.Transpose.ROTATE_90, 6: Image.Transpose.ROTATE_270}


def camera_jpeg(path):
    try:
        with rawpy.imread(path) as raw:
            thumbnail, flip = raw.extract_thumb(), raw.sizes.flip
    except rawpy.LibRawError:
        return None
    if thumbnail.format != rawpy.ThumbFormat.JPEG:
        return Image.fromarray(thumbnail.data)
    image = Image.open(io.BytesIO(thumbnail.data))
    if ORIENTATION_TAG in image.getexif():
        return ImageOps.exif_transpose(image).convert("RGB")
    return (image.transpose(TURNS[flip]) if flip in TURNS else image).convert("RGB")


def export(cli, paths, folder, longest):
    photos, data = os.path.join(folder, "photos"), os.path.join(folder, "data")
    os.makedirs(photos)
    os.makedirs(data)
    run = subprocess.run([cli, "export_start", *map(os.path.abspath, paths), "--folder", photos,
                          "--longest_side", str(longest), "--json"],
                         env={**os.environ, "LOCALAPPDATA": data}, capture_output=True, encoding="utf-8")
    if not run.stdout:
        sys.exit(run.stderr)
    return {os.path.normcase(item["photo"]): item for item in json.loads(run.stdout)["photos"]}


def cell(image, width, message):
    if image is None:
        picture = Image.new("RGB", (width, width // 2), "white")
        ImageDraw.Draw(picture).text((GAP, GAP), message, fill="black")
        return picture
    return ImageOps.contain(image, (width, width))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sheet")
    parser.add_argument("files", nargs="+", metavar="FILE")
    parser.add_argument("--cli", required=True)
    parser.add_argument("--width", type=int, default=480, help="of one picture")
    args = parser.parse_args()
    rows = []
    with tempfile.TemporaryDirectory(dir=os.path.dirname(os.path.abspath(args.sheet))) as folder:
        exported = export(args.cli, args.files, folder, args.width * 2)
        for path in args.files:
            item = exported[os.path.normcase(os.path.abspath(path))]
            ours = Image.open(item["file"]).convert("RGB") if item.get("file") else None
            rows.append((os.path.basename(path), cell(camera_jpeg(path), args.width, "no JPEG in the file"),
                         cell(ours, args.width, item.get("error", "not exported").rsplit(": ", 1)[-1])))
    heights = [max(left.height, right.height) + TEXT_HEIGHT + GAP for _, left, right in rows]
    sheet = Image.new("RGB", (args.width * 2 + GAP, sum(heights)), "gray")
    draw, top = ImageDraw.Draw(sheet), 0
    for (name, left, right), height in zip(rows, heights):
        draw.text((GAP, top + 2), name, fill="white")
        sheet.paste(left, (0, top + TEXT_HEIGHT))
        sheet.paste(right, (args.width + GAP, top + TEXT_HEIGHT))
        top += height
    sheet.save(args.sheet, quality=90)


if __name__ == "__main__":
    main()
