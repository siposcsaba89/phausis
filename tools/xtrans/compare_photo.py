"""
Put crops of an X-Trans photo side by side: our prototype, LibRaw with its best X-Trans demosaic, the JPEG of the camera.

usage: python compare_photo.py PHOTO.RAF RESULT.png X,Y [X,Y ...] [--size 180] [--zoom 2] [--light STOPS]

X and Y are the middle of a crop as shares of the width and height, before the photo is turned. Needs rawpy, Pillow and
a built rawdecode_c. Both raw versions get the same colours and brightness, and no noise reduction or sharpening.
"""
import argparse
import io
import os
import sys

import numpy as np
import rawpy
from PIL import Image, ImageDraw

import prototype

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "profile_fit"))
import raw_decode

MARGIN = 24
TEXT_HEIGHT = 18
GAP = 4
BRIGHT_SHARE = 99.0
MOST_GAIN = 16.0


def balanced(raw):
    samples = np.maximum((raw["bayer"].astype(np.float32) - raw["black"]) / (raw["white"] - raw["black"]), -0.1)
    gains = raw["wb"] / raw["wb"].min()
    return samples * gains[prototype.colours_of(raw["cfa"], samples.shape)].astype(np.float32)


def libraw_colours(path, raw):
    """In the same scale as balanced(), and where its picture begins on the sensor."""
    with rawpy.imread(path) as file:
        gains = list(raw["wb"] / raw["wb"].min())
        picture = file.postprocess(output_color=rawpy.ColorSpace.raw, gamma=(1, 1), no_auto_bright=True, user_flip=0,
                                   user_wb=[*gains, gains[1]], output_bps=16, user_black=int(raw["black"]), user_sat=int(raw["white"]),
                                   adjust_maximum_thr=0, demosaic_algorithm=rawpy.DemosaicAlgorithm.AHD)
        range_of_black = (raw["white"] - raw["black"]) / raw["white"]
        return picture.astype(np.float32) / 65535 / range_of_black, (file.sizes.left_margin, file.sizes.top_margin)


def finished(colours, matrix, gain):
    linear = np.clip(np.clip(colours * gain, 0, 1) @ matrix.T.astype(np.float32), 0, 1)
    encoded = np.where(linear <= 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055)
    return Image.fromarray((encoded * 255 + 0.5).astype(np.uint8))


def camera_picture(path):
    with rawpy.imread(path) as file:
        return Image.open(io.BytesIO(file.extract_thumb().data)).convert("RGB")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("photo")
    parser.add_argument("result")
    parser.add_argument("places", nargs="+", metavar="X,Y")
    parser.add_argument("--size", type=int, default=180)
    parser.add_argument("--zoom", type=int, default=2)
    parser.add_argument("--light", type=float, default=0.0)
    args = parser.parse_args()

    raw = raw_decode.decode(args.photo)
    mosaic = balanced(raw)
    reference, (left, top) = libraw_colours(args.photo, raw)
    jpeg = camera_picture(args.photo)
    area_x, area_y, width, height = raw["crop"]
    gain = min(1 / np.percentile(reference[..., 1], BRIGHT_SHARE), MOST_GAIN) * 2 ** args.light
    side, cell = args.size, args.size * args.zoom
    sheet = Image.new("RGB", (3 * cell + 2 * GAP, len(args.places) * (cell + TEXT_HEIGHT)), "gray")
    draw = ImageDraw.Draw(sheet)
    for row, place in enumerate(args.places):
        x, y = (float(value) for value in place.split(","))
        x = int(np.clip(x * width - side / 2, 0, width - side))
        y = int(np.clip(y * height - side / 2, 0, height - side))
        first_x = (area_x + x - MARGIN) // prototype.SIDE * prototype.SIDE
        first_y = (area_y + y - MARGIN) // prototype.SIDE * prototype.SIDE
        inner_x, inner_y = area_x + x - first_x, area_y + y - first_y
        part = mosaic[first_y:first_y + side + 2 * MARGIN + prototype.SIDE, first_x:first_x + side + 2 * MARGIN + prototype.SIDE]
        ours = prototype.demosaic(part, raw["cfa"])[inner_y:inner_y + side, inner_x:inner_x + side]
        theirs = reference[area_y + y - top:, area_x + x - left:][:side, :side]
        scale = jpeg.width / width
        box = (x * scale, y * scale, (x + side) * scale, (y + side) * scale)
        pictures = [finished(ours, raw["maker_matrix"], gain).resize((cell, cell), Image.Resampling.NEAREST),
                    finished(theirs, raw["maker_matrix"], gain).resize((cell, cell), Image.Resampling.NEAREST),
                    jpeg.resize((cell, cell), Image.Resampling.BICUBIC, box)]
        titles = ["our prototype", "LibRaw, 3 passes", f"JPEG of the camera ({jpeg.width} pixels wide)"]
        for column, (picture, title) in enumerate(zip(pictures, titles)):
            at = (column * (cell + GAP), row * (cell + TEXT_HEIGHT))
            draw.text((at[0] + GAP, at[1] + 2), f"{raw['model']}  {title}  {args.zoom * 100} %", fill="white")
            sheet.paste(picture, (at[0], at[1] + TEXT_HEIGHT))
    sheet.save(args.result)


if __name__ == "__main__":
    main()
