"""Makes pixellight.ico with the drawing of pixellight.svg. Needs Pillow."""
import math
from pathlib import Path
from PIL import Image, ImageDraw

SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
UNIT = 1024
AREAS = [((620, 0, 1024, 256), "#e84c68"), ((620, 512, 1024, 768), "#27ae86"), ((640, 256, 1024, 512), "#f3b955"),
         ((384, 0, 640, 256), "#b96cf0"), ((384, 512, 640, 768), "#4cc6e6"), ((0, 0, 384, 1024), "#5260ea"),
         ((384, 256, 640, 512), "#ffffff")]


def draw(size):
    fine = size * 16
    shift = (math.ceil(size / 8) - size / 8) * 16  # puts the borders of the colours on whole pixels

    def box(area):
        left, top, right, bottom = (value * fine / UNIT for value in area)
        return left + shift, top, right + shift - 1, bottom - 1

    colours = Image.new("RGB", (fine, fine), "#5260ea")
    for area, colour in AREAS:
        ImageDraw.Draw(colours).rectangle(box(area), fill=colour)
    mask = Image.new("L", (fine, fine), 0)
    shape = ImageDraw.Draw(mask)
    shape.rounded_rectangle(box((128, 0, 384, 1024)), 64 * fine / UNIT, 255, corners=(True, False, False, True))
    shape.rounded_rectangle(box((370, 0, 896, 768)), 192 * fine / UNIT, 255, corners=(False, True, True, False))
    icon = colours.resize((size, size), Image.Resampling.BOX)
    icon.putalpha(mask.resize((size, size), Image.Resampling.BOX))
    return icon


icons = [draw(size) for size in SIZES]
icons[-1].save(Path(__file__).with_name("pixellight.ico"), sizes=[(size, size) for size in SIZES], append_images=icons[:-1])
