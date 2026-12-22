"""
Collect freely licensed raw photos per camera and build PixelLight camera looks from them.

usage: python collect.py survey <db_dir> [--seconds N]            index PlayRaw threads (resumable)
       python collect.py list <db_dir> [--min N]                  usable threads per camera
       python collect.py fetch <db_dir> [--max N] CAMERA...       download photos with their credits
       python collect.py build <db_dir> <looks_dir> [--max N] [-j N] CAMERA...
                                                                  fetch, filter, fit, test, export
CAMERA is the EXIF model, for example "ILCE-7M3" or "Canon EOS 700D".
"""
import argparse
import collections
import hashlib
import json
import os
import random
import re
import struct
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from concurrent.futures import ThreadPoolExecutor

FORUM = "https://discuss.pixls.us"
AGENT = {"User-Agent": "Mozilla/5.0 (compatible; raw-sample-survey)"}
RAW = r"(?:cr2|cr3|crw|nef|nrw|arw|sr2|raf|rw2|rwl|orf|ori|pef|dng|srw|3fr|iiq|x3f)"
USABLE = ("CC0", "BY", "BY-SA")
CONNECTIONS = 3
PROBE_BYTES = 262144
MIN_PHOTOS, MIN_PLAIN_PHOTOS = 3, 5


def get(url, limit=None, timeout=60):
    headers = dict(AGENT, **({"Range": f"bytes=0-{limit - 1}"} if limit else {}))
    with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=timeout) as r:
        want, data = int(r.headers.get("Content-Length") or 0), r.read(limit) if limit else r.read()
    if not limit and want and want != len(data):
        raise IOError("truncated download")
    return data


def retry(function, *args, attempts=4):
    for i in range(attempts):
        try:
            return function(*args)
        except Exception as e:
            if i == attempts - 1:
                raise
            limited = isinstance(e, urllib.error.HTTPError) and e.code == 429
            time.sleep(int(e.headers.get("Retry-After") or 30) if limited else 3 * (i + 1))


def licence(text):
    t = text.lower().replace("\u2011", "-")
    if re.search(r"non-?\s?commercial|by-nc|cc[ -]nc", t):
        return "NC"
    if re.search(r"by-nd|no-?\s?deriv", t):
        return "ND"
    if re.search(r"share-?\s?alike|by[- ]sa", t):
        return "BY-SA"
    if re.search(r"cc-?\s?0|public domain|publicdomain", t):
        return "CC0"
    if re.search(r"creative commons|cc[- ]by|licenses/by/", t):
        return "BY"
    return "none found"


def licence_lines(text):
    return [line.strip()[:250] for line in text.splitlines()
            if re.search(r"licen[sc]e|creative ?commons|\bcc[- ]?(0|by)", line, re.I) and licence(line) in USABLE]


class Tiff:
    SIZES = {1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 6: 1, 7: 1, 8: 2, 9: 4, 10: 8, 13: 4}

    def __init__(self, data, base=0, order=None):
        self.data, self.base = data, base
        self.order = order or ("<" if data[base:base + 2] == b"II" else ">")

    def directory(self, offset):
        tags, start = {}, self.base + offset
        for i in range(struct.unpack_from(self.order + "H", self.data, start)[0]):
            entry = start + 2 + 12 * i
            tag, kind, count, value = struct.unpack_from(self.order + "HHII", self.data, entry)
            size = self.SIZES.get(kind, 1) * count
            tags[tag] = (kind, count, self.base + value if size > 4 else entry + 8)
        return tags

    def text(self, entry):
        return self.data[entry[2]:entry[2] + entry[1]].split(b"\0")[0].decode("latin1").strip()

    def shorts(self, entry):
        return struct.unpack_from(f"{self.order}{entry[1]}H", self.data, entry[2])

    def long(self, entry):
        return struct.unpack_from(self.order + ("H" if entry[0] == 3 else "I"), self.data, entry[2])[0]


def exif_model(data):
    if data[:8] == b"FUJIFILM":
        return data[0x1C:0x3C].split(b"\0")[0].decode("latin1").strip()
    if data[4:8] == b"ftyp":
        m = re.search(rb"Canon (?:EOS|PowerShot)[ -~]+", data)
        return m.group().decode() if m else None
    if data[:2] not in (b"II", b"MM"):
        return None
    tiff = Tiff(data)
    tags = tiff.directory(tiff.long((4, 1, 4)))
    return tiff.text(tags[0x110]) if 0x110 in tags else None


CANON_STYLES = {0x81: "Standard", 0x82: "Portrait", 0x83: "Landscape", 0x84: "Neutral", 0x85: "Faithful",
                0x86: "Monochrome", 0x87: "Auto"}
OLYMPUS_MODES = {1: "Vivid", 2: "Natural", 3: "Muted", 4: "Portrait", 5: "i-Enhance"}
DEFAULT_STYLES = ("Standard", "Auto", "Natural")
CANON_OPTIMIZER_OFF = 3


def rendering(data):
    """(picture style, True when no adaptive or custom tone setting was active), or None when unknown."""
    try:
        tiff = Tiff(data)
        root = tiff.directory(tiff.long((4, 1, 4)))
        maker = tiff.text(root[0x10F]).upper()
        note = tiff.directory(tiff.long(root[0x8769]))[0x927C][2]
        if maker.startswith(("OLYMPUS", "OM DIGITAL")):
            inner = Tiff(data, note, tiff.order)
            header = 12 if data[note:note + 8] == b"OLYMPUS\0" else 16
            tags = inner.directory(inner.long(inner.directory(header)[0x2020]))
            mode = inner.shorts(tags[0x520])[0]
            normal_gradation = inner.shorts(tags[0x50F])[:3] == (0, 0xFFFF, 1)
            unchanged = all(inner.shorts(tags[t])[0] == 0 for t in (0x503, 0x505) if t in tags)
            return OLYMPUS_MODES.get(mode, f"mode {mode}"), normal_gradation and unchanged
        if maker.startswith("CANON"):
            tags = tiff.directory(note)
            style = tiff.shorts(tags[0xA0])[10]
            lighting = struct.unpack_from(f"{tiff.order}4i", data, tags[0x4018][2])
            return (CANON_STYLES.get(style, f"style {style:#x}"),
                    lighting[2] == CANON_OPTIMIZER_OFF and lighting[3] == 0)
        if maker.startswith("SONY"):
            tags = tiff.directory(note + (12 if data[note:note + 4] in (b"SONY", b"VHAB") else 0))
            adjusted = [tiff.long(tags[t]) for t in (0xB025, 0x2004, 0x2005) if t in tags]
            return tiff.text(tags[0xB020]), not any(adjusted)
    except (KeyError, IndexError, struct.error):
        pass
    return None


def picture_style(path):
    found = rendering(open(path, "rb").read())
    return found[0] if found else None


def load(path, default):
    return json.load(open(path, encoding="utf8")) if os.path.exists(path) else default


def save(path, value):
    with open(path + ".tmp", "w", encoding="utf8") as f:
        json.dump(value, f, indent=1)
    os.replace(path + ".tmp", path)


def topics(db_dir):
    path = os.path.join(db_dir, "topics.json")
    known = load(path, [])
    if known:
        return known
    page, url = 0, f"{FORUM}/c/playraw.json"
    while True:
        part = json.loads(retry(get, f"{url}?page={page}"))["topic_list"]
        known += [t["id"] for t in part["topics"]]
        if not part.get("more_topics_url"):
            break
        page += 1
    save(path, sorted(set(known)))
    return sorted(set(known))


def survey(db_dir, seconds):
    index_path = os.path.join(db_dir, "index.json")
    index, lock, stop = load(index_path, {}), threading.Lock(), time.time() + seconds

    def work(topic):
        if time.time() > stop:
            return
        try:
            post = retry(get, f"{FORUM}/raw/{topic}/1", 65536).decode("utf8", "replace")
        except Exception as e:
            print("skipped", topic, repr(e)[:80])
            return
        links = [f"{FORUM}/uploads/short-url/{u}" for u in
                 re.findall(rf"\]\(upload://([^)\s]+\.{RAW})\)", post, re.I)]
        links += re.findall(rf"https?://[^\s)\]\"<>]+\.{RAW}\b(?!\.)", post, re.I)
        files = []
        for url in list(dict.fromkeys(links))[:4]:
            try:
                files.append([url, exif_model(retry(get, url, 8192))])
            except Exception:
                files.append([url, None])
        with lock:
            index[str(topic)] = {"licence": licence(post), "files": files}

    todo = [t for t in topics(db_dir) if str(t) not in index]
    random.Random(1).shuffle(todo)
    with ThreadPoolExecutor(CONNECTIONS) as pool:
        list(pool.map(work, todo))
    save(index_path, index)
    print(f"{len(index)} threads indexed, {len(todo) - sum(str(t) in index for t in todo)} left")


def candidates(db_dir):
    found = collections.defaultdict(list)
    for topic, entry in load(os.path.join(db_dir, "index.json"), {}).items():
        if entry["licence"] in USABLE:
            for model in {m for _, m in entry["files"] if m}:
                found[model].append((int(topic), next(u for u, m in entry["files"] if m == model)))
    return {model: sorted(threads, reverse=True) for model, threads in found.items()}


def camera_dir(db_dir, camera):
    return os.path.join(db_dir, "raw", camera.replace(" ", "_"))


def fetch_one(directory, camera, topic, url):
    name = f"{camera.replace(' ', '_')}__pr{topic}{os.path.splitext(url)[1].lower()}"
    path = os.path.join(directory, name)
    first = json.loads(retry(get, f"{FORUM}/t/{topic}.json"))
    post = retry(get, f"{FORUM}/raw/{topic}/1").decode("utf8", "replace")
    lines = licence_lines(post)
    if licence(post) not in USABLE or not lines:
        return {"topic": topic, "rejected": "no clear licence statement"}
    if not os.path.exists(path):
        data = retry(get, url)
        if exif_model(data) != camera:
            return {"topic": topic, "rejected": "different camera"}
        with open(path + ".part", "wb") as f:
            f.write(data)
        os.replace(path + ".part", path)
    return {"file": name, "author": first["post_stream"]["posts"][0]["username"], "thread": f"{FORUM}/t/{topic}",
            "licence": licence(post), "licence_text": lines, "download": url,
            "sha256": hashlib.sha256(open(path, "rb").read()).hexdigest()}


def preference(found):
    if not found:
        return 4
    style, plain = found
    return (0 if plain else 1) if style in DEFAULT_STYLES else (2 if plain else 3)


def probe(db_dir, urls):
    path = os.path.join(db_dir, "renderings.json")
    known = load(path, {})

    def work(url):
        try:
            return url, rendering(retry(get, url, PROBE_BYTES))
        except Exception:
            return None

    with ThreadPoolExecutor(CONNECTIONS) as pool:
        known.update(r for r in pool.map(work, [u for u in urls if u not in known]) if r)
    save(path, known)
    return known


def fetch(db_dir, cameras, limit):
    known, jobs = candidates(db_dir), []
    probed = probe(db_dir, [u for c in cameras for _, u in known.get(c, [])])
    for camera in cameras:
        directory = camera_dir(db_dir, camera)
        os.makedirs(directory, exist_ok=True)
        have = {r["thread"] for r in load(os.path.join(directory, "ATTRIBUTION.json"), [])
                if os.path.exists(os.path.join(directory, r["file"]))}
        ranked = sorted(known.get(camera, []), key=lambda job: preference(probed.get(job[1])))
        jobs += [(camera, t, u) for t, u in ranked[:limit] if f"{FORUM}/t/{t}" not in have]

    def work(job):
        camera, topic, url = job
        try:
            record = fetch_one(camera_dir(db_dir, camera), camera, topic, url)
        except Exception as e:
            record = {"topic": topic, "rejected": repr(e)[:120]}
        print(camera, topic, record.get("licence", ""), record.get("rejected", "ok"), flush=True)
        return camera, record

    records = collections.defaultdict(dict)
    with ThreadPoolExecutor(CONNECTIONS) as pool:
        for camera, record in pool.map(work, jobs):
            if "file" in record:
                records[camera][record["file"]] = record
    for camera, new in records.items():
        path = os.path.join(camera_dir(db_dir, camera), "ATTRIBUTION.json")
        merged = {r["file"]: r for r in load(path, [])}
        merged.update(new)
        save(path, list(merged.values()))


def select_photos(directory):
    """One picture style only, preferably a default one. Photos with adaptive tone settings are worse examples,
    but on the 77D leaving them out made the profile worse when that left only three scenes."""
    files = [r["file"] for r in load(os.path.join(directory, "ATTRIBUTION.json"), [])]
    found = {f: rendering(open(os.path.join(directory, f), "rb").read()) for f in files}
    found = {f: r for f, r in found.items() if r}
    print("  photos by (style, plain)", dict(collections.Counter(found.values())), flush=True)
    for defaults_only, plain_only, enough in ((True, True, MIN_PLAIN_PHOTOS), (True, False, MIN_PHOTOS),
                                              (False, True, MIN_PLAIN_PHOTOS), (False, False, 0)):
        groups = collections.defaultdict(list)
        for f, (style, plain) in found.items():
            if (plain or not plain_only) and (style in DEFAULT_STYLES or not defaults_only):
                groups[style].append(f)
        best = max(groups.values(), key=len, default=[])
        if len(best) >= enough:
            return best


def build(db_dir, looks_dir, cameras, limit, workers):
    fetch(db_dir, cameras, limit)
    here = os.path.dirname(os.path.abspath(__file__))
    for camera in cameras:
        directory = camera_dir(db_dir, camera)
        print(camera, flush=True)
        files = select_photos(directory)
        if not files:
            print("  no usable photos")
            continue
        listing = os.path.join(directory, "selected.txt")
        with open(listing, "w", encoding="utf8") as f:
            f.write("\n".join(files))
        subprocess.run([sys.executable, os.path.join(here, "multi_fit.py"), directory, directory,
                        os.path.join(db_dir, "fit", camera.replace(" ", "_")), "--files", listing,
                        "--looks", looks_dir, "--samples", "3000", "-j", str(workers)], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("survey", "list", "fetch", "build"))
    parser.add_argument("db_dir")
    parser.add_argument("rest", nargs="*")
    parser.add_argument("--seconds", type=float, default=600)
    parser.add_argument("--min", type=int, default=3)
    parser.add_argument("--max", type=int, default=10, help="photos per camera")
    parser.add_argument("-j", "--workers", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    a = parser.parse_intermixed_args()
    os.makedirs(a.db_dir, exist_ok=True)
    if a.command == "survey":
        survey(a.db_dir, a.seconds)
    elif a.command == "list":
        for model, threads in sorted(candidates(a.db_dir).items(), key=lambda x: -len(x[1])):
            if len(threads) >= a.min:
                print(f"{len(threads):4d}  {model}")
    elif a.command == "fetch":
        fetch(a.db_dir, a.rest, a.max)
    else:
        build(a.db_dir, a.rest[0], a.rest[1:], a.max, a.workers)


if __name__ == "__main__":
    main()
