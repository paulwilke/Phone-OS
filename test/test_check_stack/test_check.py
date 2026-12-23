#!/usr/bin/env python3
"""Counter-checks of scripts/check_stack.py: a frame over the limit, a frame of run-time size and a missing build
each fail; frames within the limit, those outside src/apps/reader/ and those of library headers pass. Runs the
script on small trees and builds made on the fly (--root, --build).

    python3 test/test_check_stack/test_check.py
"""
import os
import subprocess
import sys
import tempfile

SCRIPT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "scripts", "check_stack.py")


def run(files, limit=1024):
    with tempfile.TemporaryDirectory() as root:
        build = os.path.join(root, "build")
        for name in ("Zip.cpp", "Epub.cpp", "Layout.cpp", "Inflate.h"):
            path = os.path.join(root, "src", "apps", "reader", name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, "w").close()
        for rel, text in files.items():
            path = os.path.join(build, rel)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
        p = subprocess.run([sys.executable, SCRIPT, "--root", root, "--build", build, "--limit", str(limit)],
                           capture_output=True, text=True)
        return p.returncode, p.stdout


SMALL = "Zip.cpp:23:12:Zip::open(ByteSource&)\t192\tstatic\n"
CASES = [
    ("small frames pass", {"src/apps/reader/Zip.su": SMALL}, 0, "no findings"),
    ("a frame at the limit passes", {"src/apps/reader/Zip.su": "Zip.cpp:1:1:f()\t1024\tstatic\n"}, 0, "1024 bytes"),
    ("a frame over the limit fails", {"src/apps/reader/Epub.su": SMALL + "Epub.cpp:272:13:Epub::step()\t2912\tstatic\n"}, 1,
     "Epub::step(): 2912 bytes of stack"),
    ("a frame of run-time size fails", {"src/apps/reader/Layout.su": "Layout.cpp:9:1:g(int)\t64\tdynamic\n"}, 1, "known only at run time"),
    ("a frame in a reader header counts", {"src/apps/reader/Zip.su": SMALL + "Inflate.h:70:5:h()\t1100\tstatic\n"}, 1,
     "h(): 1100 bytes"),
    ("a library function used by the reader is not the reader's",
     {"src/apps/reader/Zip.su": SMALL + "string_conversions.h:99:5:) [with _String = std::string]\t80\tdynamic\n"}, 0,
     "no findings"),
    ("a bounded dynamic frame passes", {"src/apps/reader/Layout.su": "Layout.cpp:9:1:g(int)\t64\tdynamic,bounded\n"}, 0, "no findings"),
    ("frames outside the reader are not looked at",
     {"src/apps/reader/Zip.su": SMALL, "src/at/AtParser.su": "AtParser.cpp:1:1:p()\t1680\tstatic\n"}, 0, "no findings"),
    ("without a build it fails", {"src/apps/other/A.su": SMALL}, 1, "build the firmware first"),
]


def main():
    failed = 0
    for name, files, code, text in CASES:
        got, out = run(files)
        if got != code or text not in out:
            failed += 1
            print(f"FAIL {name}: exit {got}, output: {out.strip()}")
        else:
            print(f"ok   {name}")
    got, out = run({"src/apps/reader/Zip.su": SMALL}, limit=100)
    if got != 1 or "more than 100" not in out:
        failed += 1
        print(f"FAIL the limit is taken from --limit: exit {got}, output: {out.strip()}")
    else:
        print("ok   the limit is taken from --limit")
    print(f"{len(CASES) + 1 - failed} of {len(CASES) + 1} cases pass")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
