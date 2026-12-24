"""Makes the pictures of the user manual again, in both languages, without a visible window:

    python tools/manual_pictures.py [folder with the photos]

The photos are the ones in the credits of manual/en.html and hu.html. Each is looked for as "<number at raw.pixls.us>_*" in the folder,
build/manual_photos when none is given, and downloaded into it when it is missing. Folders are visible in the pictures, so the photos are
copied to \\Photos and \\Fotók on the drive of the repository, which must not exist before and are deleted afterwards. pixellight_dev has to
be built (Release)."""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from html import unescape
from pathlib import Path

REPOSITORY = Path(__file__).resolve().parent.parent
PROGRAM = REPOSITORY / "build/clang-cl/clients/desktop/Release/pixellight_dev.exe"
PHOTO = re.compile(r'<li data-photo="([^"]+)">.*?href="(https://raw\.pixls\.us/getfile\.php/(\d+)/[^"]+)"', re.S)
FOLDER = {"en": "Photos", "hu": "Fotók"}


def find_photo(folder, number, url):
    found = next(folder.glob(f"{number}_*"), None)
    if found:
        return found
    print("downloading", unescape(url))
    file = folder / f"{number}_{Path(url).suffix[1:]}"
    request = urllib.request.Request(unescape(url), headers={"User-Agent": "Mozilla/5.0"})
    with urllib.request.urlopen(request) as answer, open(file, "wb") as copy:
        shutil.copyfileobj(answer, copy)
    return file


def take_pictures(language, photos, work):
    page = (REPOSITORY / f"manual/{language}.html").read_text("utf-8")
    shown = Path(REPOSITORY.anchor) / FOLDER[language]
    shown.mkdir()
    try:
        for name, url, number in PHOTO.findall(page):
            place = shown / unescape(name)
            place.parent.mkdir(exist_ok=True)
            shutil.copyfile(find_photo(photos, number, url), place)
        subprocess.run([PROGRAM, "--hide-window", "--language", language, "--settings", work / "settings.json",
                        "--cache", work / "thumbnails.db", "--catalogue", work / "catalogue.db",
                        "--manual-pictures", REPOSITORY / "manual/pictures" / language, shown],
                       check=True, env=os.environ | {"LOCALAPPDATA": str(work / "data")})
    finally:
        shutil.rmtree(shown)


photos = Path(sys.argv[1]) if len(sys.argv) > 1 else REPOSITORY / "build/manual_photos"
photos.mkdir(parents=True, exist_ok=True)
for language in FOLDER:
    with tempfile.TemporaryDirectory(dir=REPOSITORY / "build") as work:
        take_pictures(language, photos, Path(work))
