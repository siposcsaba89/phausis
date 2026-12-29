"""Makes the pictures of the user manual again, in both languages, without a visible window:

    python tools/manual_pictures.py [folder with the photos]

The photos are the ones in the credits of manual/en.html and hu.html. Each is looked for as "<number at raw.pixls.us>_*" in the folder,
build/manual_photos when none is given, and downloaded into it when it is missing. Folders are visible in the pictures, so the photos are
copied to \\Photos and \\Fotók on the drive of the repository, which must not exist before and are deleted afterwards. On Linux bwrap shows
them there only to the program, and a display is needed (Xvfb is enough). phausis_dev has to be built (Release)."""

import json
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
IS_WINDOWS = os.name == "nt"
PROGRAM = REPOSITORY / ("build/clang-cl/clients/desktop/Release/phausis_dev.exe" if IS_WINDOWS else "build/dev-linux/clients/desktop/Release/phausis_dev")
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


def showing(folder, name):
    """The start of a command line that sees the folder directly below the root."""
    command = ["bwrap", "--tmpfs", "/"]
    for entry in sorted(Path("/").iterdir()):
        command += ["--symlink", os.readlink(entry), entry] if entry.is_symlink() else ["--dev-bind-try", entry, entry]
    return [*command, "--bind", folder, f"/{name}", "--chdir", PROGRAM.parent]


def take_pictures(language, photos, work):
    page = (REPOSITORY / f"manual/{language}.html").read_text("utf-8")
    shown = (Path(REPOSITORY.anchor) if IS_WINDOWS else work) / FOLDER[language]
    shown.mkdir()
    try:
        for name, url, number in PHOTO.findall(page):
            place = shown / unescape(name)
            place.parent.mkdir(exist_ok=True)
            shutil.copyfile(find_photo(photos, number, url), place)
        seen = shown if IS_WINDOWS else Path("/") / FOLDER[language]
        for layout in ("computer", "touch"):
            settings = work / f"{layout}.json"
            settings.write_text(json.dumps({"format_version": 1, "layout": layout}))
            subprocess.run([*([] if IS_WINDOWS else showing(shown, FOLDER[language])), PROGRAM, "--hide-window", "--language", language, "--settings", settings,
                            "--cache", work / "thumbnails.db", "--catalogue", work / "catalogue.db",
                            "--manual-pictures", REPOSITORY / "manual/pictures" / language, seen],
                           check=True, env=os.environ | {name: str(work / "data") for name in ("LOCALAPPDATA", "XDG_DATA_HOME", "XDG_CACHE_HOME")})
    finally:
        shutil.rmtree(shown)


only = os.environ.get("MANUAL_LANGUAGE")
photos = Path(sys.argv[1]) if len(sys.argv) > 1 else REPOSITORY / "build/manual_photos"
photos.mkdir(parents=True, exist_ok=True)
for language in [only] if only else FOLDER:
    with tempfile.TemporaryDirectory(dir=REPOSITORY / "build") as work:
        take_pictures(language, photos, Path(work))
