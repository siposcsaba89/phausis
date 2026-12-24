"""
Download CC0 raw files of raw.pixls.us, each only once and checked against the checksum of the index.

usage: python fetch_samples.py FOLDER [--limit MB] [--format rw2] [--mode TEXT] [--all] [--dry-run] [--refresh] MODEL...

MODEL is the name in the index such as "DMC-GX9", with * as a wildcard, or the number of a file. A model gives its first
file, with --all every one. The limit counts all samples in FOLDER, also those of earlier runs. The index is kept there.
"""
import argparse
import fnmatch
import hashlib
import html
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request
from dataclasses import dataclass

SITE = "https://raw.pixls.us/"
AGENT = {"User-Agent": "Mozilla/5.0 (compatible; raw-sample-check)"}
MEGABYTE = 1 << 20
PAUSE_SECONDS = 1.0


@dataclass(frozen=True)
class Sample:
    number: str
    model: str
    mode: str
    url: str
    checksum: str
    megabytes: float

    @property
    def format(self):
        return self.url.rsplit(".", 1)[-1].lower()

    @property
    def file_name(self):
        return f"{self.number}_{re.sub(r'[^A-Za-z0-9-]+', '_', self.model)}.{self.format.upper()}"


def request(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers=AGENT), timeout=60)


def read_index(folder, refresh):
    path = os.path.join(folder, "index.json")
    if refresh or not os.path.exists(path):
        with request(SITE + "json/getrepository.php?set=all") as response:
            data = response.read()
        json.loads(data)
        with open(path, "wb") as f:
            f.write(data)
    with open(path, encoding="utf-8") as f:
        return [sample for row in json.load(f)["data"] if (sample := parse(row))]


def parse(row):
    _, model, mode, _, _, licence, _, link = row[:8]
    found = re.search(r"getfile\.php/(\d+)/nice/[^']*", link)
    checksum = re.search(r"\b[0-9a-f]{64}\b", link)
    size = re.search(r"\(([\d.]+)MB\)", link)
    if "/publicdomain/zero/1.0/" not in licence or not (found and checksum and size):
        return None
    url = SITE + urllib.parse.quote(html.unescape(found[0]))
    return Sample(found[1], html.unescape(model), html.unescape(mode), url, checksum[0], float(size[1]))


def choose(index, models, args):
    chosen = []
    for wanted in models:
        found = [s for s in index if s.number == wanted] or [
            s for s in index if fnmatch.fnmatch(s.model.lower(), wanted.lower())
            and args.format in (None, s.format) and args.mode.lower() in s.mode.lower()]
        if not found:
            print(f"{wanted}: no CC0 file", file=sys.stderr)
        first_of_model = {s.model: s for s in reversed(found)}
        chosen += found if args.all else first_of_model.values()
    return list(dict.fromkeys(chosen))


def download(sample, path):
    digest = hashlib.sha256()
    most = int((sample.megabytes + 1) * MEGABYTE)
    size = 0
    partial = path + ".part"
    try:
        with request(sample.url) as response, open(partial, "wb") as f:
            while block := response.read(MEGABYTE):
                size += len(block)
                if size > most:
                    raise IOError("larger than the index says")
                digest.update(block)
                f.write(block)
        if digest.hexdigest() != sample.checksum:
            raise IOError("wrong checksum")
        os.replace(partial, path)
    finally:
        if os.path.exists(partial):
            os.remove(partial)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("folder")
    parser.add_argument("models", nargs="+", metavar="MODEL")
    parser.add_argument("--limit", type=float, default=500, metavar="MB")
    parser.add_argument("--format", type=str.lower)
    parser.add_argument("--mode", default="", help="only files whose mode has this text, such as uncompressed")
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--refresh", action="store_true", help="read the index again")
    args = parser.parse_args()
    os.makedirs(args.folder, exist_ok=True)

    samples = choose(read_index(args.folder, args.refresh), args.models, args)
    used = sum(e.stat().st_size for e in os.scandir(args.folder) if e.is_file()) / MEGABYTE
    failed = 0
    for sample in samples:
        path = os.path.join(args.folder, sample.file_name)
        label = f"{sample.file_name}  {sample.mode}  {sample.megabytes:.0f} MB"
        if os.path.exists(path):
            print(f"{label}: already here")
            continue
        if used + sample.megabytes > args.limit:
            print(f"{label}: over the limit of {args.limit:.0f} MB", file=sys.stderr)
            failed += 1
            continue
        used += sample.megabytes
        if args.dry_run:
            print(label)
            continue
        try:
            download(sample, path)
            print(label)
        except OSError as e:
            print(f"{label}: {e}", file=sys.stderr)
            failed += 1
        time.sleep(PAUSE_SECONDS)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
