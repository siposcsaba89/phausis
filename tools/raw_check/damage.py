"""
Run a raw reader on cut and changed copies of real files. It may refuse them, but not crash, hang or read outside memory.

usage: python damage.py READER FILE... [--copies 300] [--folder FOLDER] [--seed N]

READER is rawdecode_info, best built with AddressSanitizer (see "Raw files: checking readers" in
docs/implementation-notes.md). One copy of each file is changed in place. A copy that fails is kept in FOLDER.
"""
import argparse
import os
import random
import shutil
import subprocess
import sys

SECONDS = 10
HEADER = 64 * 1024
REPORTS = ("AddressSanitizer", "runtime error")


def problem(reader, path):
    try:
        run = subprocess.run([reader, path], capture_output=True, text=True, errors="replace", timeout=SECONDS)
    except subprocess.TimeoutExpired:
        return f"longer than {SECONDS} s"
    report = next((line for line in run.stderr.splitlines() if any(name in line for name in REPORTS)), None)
    return report or (None if run.returncode in (0, 1) else f"exit code {run.returncode & 0xFFFFFFFF:#x}")


def change(random_source, path, size):
    """Changes some bytes, more often those of the header, and returns the old ones."""
    old = []
    with open(path, "r+b") as f:
        for _ in range(random_source.randint(1, 6)):
            at = random_source.randrange(min(size, HEADER) if random_source.random() < 0.7 else size)
            f.seek(at)
            old.append((at, f.read(1)))
            f.seek(at)
            f.write(bytes([random_source.choice((0, 0xFF, random_source.randrange(256)))]))
    return old


def restore(path, old):
    with open(path, "r+b") as f:
        for at, byte in reversed(old):
            f.seek(at)
            f.write(byte)


def check(reader, source, args):
    random_source = random.Random(f"{args.seed} {os.path.basename(source)}")
    name, extension = os.path.splitext(os.path.basename(source))
    copy = os.path.join(args.folder, f"{name}_damaged{extension}")
    shutil.copyfile(source, copy)
    size = os.path.getsize(copy)
    failures = []

    def run(number, what):
        if found := problem(args.reader, copy):
            kept = os.path.join(args.folder, f"{name}_{number}{extension}")
            shutil.copyfile(copy, kept)
            failures.append(f"{kept} ({what}): {found}")

    cuts = args.copies // 3
    for number in range(args.copies - cuts):
        old = change(random_source, copy, size)
        run(number, "changed")
        restore(copy, old)
    lengths = sorted((int(size * random_source.random() ** 2) for _ in range(cuts)), reverse=True)
    for number, length in enumerate(lengths, args.copies - cuts):
        os.truncate(copy, length)
        run(number, f"cut to {length} bytes")
    os.remove(copy)
    print(f"{os.path.basename(source)}: {args.copies} copies, {len(failures)} failures", flush=True)
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("reader", metavar="READER", type=os.path.abspath)
    parser.add_argument("files", nargs="+", metavar="FILE")
    parser.add_argument("--copies", type=int, default=300)
    parser.add_argument("--folder", default="damaged")
    parser.add_argument("--seed", type=int, default=1)
    args = parser.parse_args()
    os.makedirs(args.folder, exist_ok=True)
    failures = [failure for source in args.files for failure in check(args.reader, source, args)]
    print("\n".join(failures))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
