"""Makes phausis.ico and phausis.svg, and the pictures of the Android icon: a P flown by a blue firefly before mountains at night.
Sizes below 96 pixels have no mountains, a broader line and a brighter foot. Needs Pillow.

    python make_icon.py [folder for the Android pictures]"""
import math
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).parent
SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
UNIT = 1024
LEFT, TOP_ARC, FOOT, RADIUS, END = 292, 380, 880, 220, 420
NIGHT = "#0e2547", "#030712"
LINE = ["#1a2f9e", "#1f66e0", "#7cc8ff", "#f2fbff"]
SMALL_LINE = ["#2a55dc", "#2f7cf2", "#8ad0ff", "#f6fcff"]
GLOW, HALO = "#2f7dff", "#6fc4ff"
STARS = [(130, 170, 6), (230, 90, 4), (880, 130, 6), (800, 70, 4), (935, 300, 4), (90, 330, 4)]
RIDGES = [("#0f2a44", [(0, 640), (150, 520), (250, 600), (430, 430), (560, 560), (700, 450), (860, 590), (1024, 480)]),
          ("#091d30", [(0, 780), (190, 650), (330, 740), (520, 610), (700, 760), (860, 660), (1024, 770)]),
          ("#040b14", [(0, 920), (260, 820), (560, 910), (820, 830), (1024, 900)])]


def rgb(colour):
    return tuple(int(colour[i:i + 2], 16) for i in (1, 3, 5))


def colour_at(colours, at):
    place = min(max(at, 0), 1) * (len(colours) - 1)
    first = min(int(place), len(colours) - 2)
    return tuple(round(a + (b - a) * (place - first)) for a, b in zip(rgb(colours[first]), rgb(colours[first + 1])))


def path(step):
    lengths = FOOT - TOP_ARC, RADIUS * 1.5 * math.pi, LEFT + RADIUS - END
    count = round(sum(lengths) / step)
    for i in range(count + 1):
        way = sum(lengths) * i / count
        if way <= lengths[0]:
            yield LEFT, FOOT - way
        elif way <= lengths[0] + lengths[1]:
            angle = math.pi + (way - lengths[0]) / RADIUS
            yield LEFT + RADIUS + RADIUS * math.cos(angle), TOP_ARC + RADIUS * math.sin(angle)
        else:
            yield LEFT + RADIUS - (way - lengths[0] - lengths[1]), TOP_ARC + RADIUS


def dots(image, points, scale, radius, colours):
    target = ImageDraw.Draw(image)
    for i, (x, y) in enumerate(points):
        fill = colours if isinstance(colours, int) else colour_at(colours, i / (len(points) - 1))
        target.ellipse([(x - radius) * scale, (y - radius) * scale, (x + radius) * scale, (y + radius) * scale], fill=fill)


def draw_night(fine, has_mountains):
    coarse = Image.new("RGB", (256, 256))
    coarse.putdata([colour_at(NIGHT, math.hypot((x + .5) / 256 - .5, (y + .5) / 256 - .38) / .8) for y in range(256) for x in range(256)])
    picture = coarse.resize((fine, fine), Image.Resampling.BICUBIC)
    if has_mountains:
        target, scale = ImageDraw.Draw(picture), fine / UNIT
        for x, y, radius in STARS:
            target.ellipse([(x - radius) * scale, (y - radius) * scale, (x + radius) * scale, (y + radius) * scale], fill="#8ea8c4")
        for colour, ridge in RIDGES:
            target.polygon([(x * scale, y * scale) for x, y in ridge + [(UNIT, UNIT), (0, UNIT)]], fill=colour)
    return picture


def draw_letter(fine, small, tiny):
    scale, width, core = fine / UNIT, 132 if small else 108, 70 if tiny else 84 if small else 78
    points = list(path(3))
    end = points[-1]
    letter = Image.new("RGBA", (fine, fine), rgb(GLOW) + (0,))
    mask = Image.new("L", (fine, fine), 0)
    dots(mask, points, scale, width / 2 + 18, 217)
    letter.putalpha(mask.filter(ImageFilter.GaussianBlur((26 if small else 40) * scale)))
    line, mask = Image.new("RGB", (fine, fine)), Image.new("L", (fine, fine), 0)
    dots(line, points, scale, width / 2 + 2, SMALL_LINE if small else LINE)
    dots(mask, points, scale, width / 2, 255)
    letter.paste(line, mask=mask)
    halo = Image.new("RGBA", (fine, fine), rgb(HALO) + (0,))
    mask = Image.new("L", (fine, fine), 0)
    dots(mask, [end], scale, core * 1.35, 230)
    halo.putalpha(mask.filter(ImageFilter.GaussianBlur(core * .42 * scale)))
    letter = Image.alpha_composite(letter, halo)
    ImageDraw.Draw(letter).ellipse([(end[0] - core) * scale, (end[1] - core) * scale, (end[0] + core) * scale, (end[1] + core) * scale], fill="white")
    return letter


def draw(size):
    fine, small = max(1024, size * 4), size < 96
    picture = draw_night(fine, not small).convert("RGBA")
    picture.alpha_composite(draw_letter(fine, small, size <= 20))
    corners = Image.new("L", (fine, fine), 0)
    ImageDraw.Draw(corners).rounded_rectangle((0, 0, fine - 1, fine - 1), 228 * fine / UNIT, 255)
    picture.putalpha(corners)
    return picture.resize((size, size), Image.Resampling.LANCZOS)


def svg():
    points = list(path(12))
    polygon = lambda ridge: " ".join(f"{x},{y}" for x, y in ridge + [(UNIT, UNIT), (0, UNIT)])
    arc = f"M{LEFT} {FOOT}V{TOP_ARC}A{RADIUS} {RADIUS} 0 1 1 {LEFT + RADIUS} {TOP_ARC + RADIUS}H{END}"
    end = f'cx="{END}" cy="{TOP_ARC + RADIUS}"'
    glow = "\n".join(f'<path d="{arc}" stroke-width="{120 + 190 * (1 - i / 24) ** 1.5:.0f}"/>' for i in range(24))
    line = "\n".join('<circle cx="%.1f" cy="%.1f" r="54" fill="#%02x%02x%02x"/>' % (*point, *colour_at(LINE, i / (len(points) - 1)))
                     for i, point in enumerate(points))
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {UNIT} {UNIT}" width="{UNIT}" height="{UNIT}">
<defs>
<radialGradient id="night" cx=".5" cy=".38" r=".8"><stop offset="0" stop-color="{NIGHT[0]}"/><stop offset="1" stop-color="{NIGHT[1]}"/></radialGradient>
<radialGradient id="halo"><stop offset=".3" stop-color="{HALO}"/><stop offset="1" stop-color="{HALO}" stop-opacity="0"/></radialGradient>
<clipPath id="tile"><rect width="{UNIT}" height="{UNIT}" rx="228"/></clipPath>
</defs>
<g clip-path="url(#tile)">
<rect width="{UNIT}" height="{UNIT}" fill="url(#night)"/>
<g fill="#8ea8c4">{"".join(f'<circle cx="{x}" cy="{y}" r="{radius}"/>' for x, y, radius in STARS)}</g>
{"".join(f'<polygon points="{polygon(ridge)}" fill="{colour}"/>' for colour, ridge in RIDGES)}
<g fill="none" stroke="{GLOW}" stroke-opacity=".045" stroke-linecap="round" stroke-linejoin="round">
{glow}
</g>
{line}
<circle {end} r="165" fill="url(#halo)"/>
<circle {end} r="78" fill="#ffffff"/>
</g>
</svg>
'''


def android(folder):
    fine, size = 1728, 432
    placed = Image.new("RGBA", (fine, fine), rgb(GLOW) + (0,))
    letter = draw_letter(1024, False, False)
    placed.paste(letter, ((fine - 1024) // 2, (fine - 1024) // 2))
    draw_night(fine, True).resize((size, size), Image.Resampling.LANCZOS).save(folder / "icon_background.png")
    placed.resize((size, size), Image.Resampling.LANCZOS).save(folder / "icon_letter.png")


if __name__ == "__main__":
    icons = [draw(size) for size in SIZES]
    icons[-1].save(HERE / "phausis.ico", sizes=[(size, size) for size in SIZES], append_images=icons[:-1])
    (HERE / "phausis.svg").write_text(svg())
    for size in (32, 48, 128, 256):
        icons[SIZES.index(size)].save(HERE / "linux" / f"{size}.png")
    if len(sys.argv) > 1:
        android(Path(sys.argv[1]))
