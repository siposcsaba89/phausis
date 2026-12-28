"""Makes the icon of the app from pixellight.ico: make_icon.py. Needs Pillow."""
from pathlib import Path
from PIL import Image

SIZE = 192
DRAWING = 128

here = Path(__file__).parent
drawing = Image.open(here / "../desktop/icon/pixellight.ico").convert("RGBA").resize((DRAWING, DRAWING), Image.Resampling.LANCZOS)
icon = Image.new("RGBA", (SIZE, SIZE), "#101011")
icon.alpha_composite(drawing, ((SIZE - DRAWING) // 2, (SIZE - DRAWING) // 2))
icon.convert("RGB").save(here / "app/res/mipmap-xxxhdpi/icon.png")
