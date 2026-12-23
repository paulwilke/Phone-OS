#!/usr/bin/env python3
"""Checks the stack frames of the book reader in the firmware build: no function written in a file of
src/apps/reader/ takes more than LIMIT bytes of the loop task's stack, and none takes an amount that is only known
at run time (a variable-length array, alloca). Functions of the standard library that a reader file uses (their
frames are in the same .su files, under the library header's name) are not the reader's. The reader runs on the loop task, whose 16 KB the card's file system shares:
large objects (a book, its archive, a stream, its Huffman codes, a block of the card) belong on the heap
(D-83: a stack overflow at the shelf's scan on the device, 2026-12-22).

    pio run -e device && python3 scripts/check_stack.py          # from the repository root
    python3 scripts/check_stack.py --root <dir> --build <dir> --limit <bytes>   # another tree and build (its tests)

The compiler writes the frames with -fstack-usage (platformio.ini, env:device) beside each object, one line a
function: "file:line:column:name<TAB>bytes<TAB>static|dynamic|dynamic,bounded".
"""
import argparse
import os
import sys

LIMIT = 1024
WATCHED = os.path.join("src", "apps", "reader")


def sources(root):
    names = set()
    for _, _, files in os.walk(os.path.join(root, WATCHED)):
        names.update(files)
    return names


def frames(build, own):
    found = []
    top = os.path.join(build, WATCHED)
    for folder, _, files in os.walk(top):
        for name in sorted(files):
            if not name.endswith(".su"):
                continue
            with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
                for line in f:
                    parts = line.rstrip("\n").split("\t")
                    if len(parts) == 3 and parts[1].isdigit() and parts[0].split(":", 1)[0] in own:
                        found.append((parts[0], int(parts[1]), parts[2]))
    return found


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", default=".")
    parser.add_argument("--build", default=os.path.join(".pio", "build", "device"))
    parser.add_argument("--limit", type=int, default=LIMIT)
    args = parser.parse_args()
    found = frames(args.build, sources(args.root))
    if not found:
        print(f"check_stack: no stack usage of {WATCHED} in {args.build}: build the firmware first (pio run -e device)")
        return 1
    problems = []
    for where, size, kind in found:
        if size > args.limit:
            problems.append(f"{where}: {size} bytes of stack, more than {args.limit}")
        if kind.startswith("dynamic") and kind != "dynamic,bounded":
            problems.append(f"{where}: a stack frame whose size is known only at run time")
    for p in problems:
        print(p)
    largest = max(found, key=lambda f: f[1])
    if problems:
        return 1
    print(f"check_stack: no findings ({len(found)} functions, the largest frame {largest[1]} bytes: {largest[0]})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
