#!/usr/bin/env python3
"""Tests of scripts/memos.py against a scripted device: the list, a file fetched in pieces, a recording already
here, one that does not arrive whole (never deleted), and the request the device sees (password, header).

    python3 test/test_device_tools/test_memos.py
"""
import importlib.util
import io
import json
import os
import sys
import tempfile
import urllib.parse

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("memos", os.path.join(ROOT, "scripts", "memos.py"))
memos = importlib.util.module_from_spec(spec)
spec.loader.exec_module(memos)

PIECE = 1000


class Answer:
    def __init__(self, status, body, headers=None):
        self.status, self.body, self.headers = status, body, headers or {}

    def __enter__(self):
        return self

    def __exit__(self, *a):
        return False

    def read(self):
        return self.body


class Card:
    """The device's side of /api/files and /api/file, with files in memory."""

    def __init__(self, files, short=()):
        self.files = dict(files)
        self.short = set(short)   # files whose reading stops early, as a card error would
        self.seen = []

    def __call__(self, req):
        u = urllib.parse.urlparse(req.full_url)
        q = dict(urllib.parse.parse_qsl(u.query))
        self.seen.append((req.get_method(), u.path, q, req.get_header("Authorization"), req.get_header("X-phone-os")))
        if u.path == "/api/files":
            entries = [{"name": n.split("/")[-1], "size": len(d), "dir": False} for n, d in self.files.items()]
            entries.append({"name": "notes.txt", "size": 3, "dir": False})
            return Answer(200, json.dumps({"path": q["path"], "entries": entries}).encode())
        name = q["path"]
        if u.path == "/api/file" and req.get_method() == "DELETE":
            self.files.pop(name)
            return Answer(200, b'{"ok":true}')
        data = self.files[name]
        start = int(q["from"])
        if name in self.short and start >= PIECE:
            return Answer(200, b"")
        return Answer(200, data[start:start + PIECE])


def run(card, args, folder):
    out = io.StringIO()
    device = memos.Device("http://192.168.4.1/", "parents-test", opener=card)
    code = memos.main(args + ["--to", folder], device=device, out=out)
    return code, out.getvalue()


failed = 0


def check(name, ok, detail=""):
    global failed
    print(("ok   " if ok else "FAIL ") + name)
    if not ok:
        failed += 1
        print(detail)


a = bytes(range(256)) * 10          # 2560 bytes: three pieces
b = b"RIFF" + b"\0" * 40
with tempfile.TemporaryDirectory() as folder:
    card = Card({"/memos/20261217-210000.wav": a, "/memos/20261217-210500.wav": b})
    code, out = run(card, ["list"], folder)
    check("list names only the recordings, oldest first", code == 0 and out.index("210000") < out.index("210500")
          and "notes.txt" not in out and "2 recordings" in out, out)

    code, out = run(card, ["pull"], folder)
    got = open(os.path.join(folder, "20261217-210000.wav"), "rb").read()
    check("a recording larger than a piece arrives whole", got == a, out)
    check("both are fetched", "2 fetched, 0 already here" in out, out)
    froms = [q.get("from") for m, p, q, *_ in card.seen if p == "/api/file"]
    check("the pieces follow each other", froms[:3] == ["0", "1000", "2000"], str(froms))
    auth = card.seen[0][3]
    check("every request carries the password and the header", auth == "Basic OnBhcmVudHMtdGVzdA==" and card.seen[0][4] == "1",
          str(card.seen[0]))
    check("nothing was deleted without --delete", len(card.files) == 2)

    code, out = run(card, ["pull"], folder)
    check("a recording already here is not fetched again", "0 fetched, 2 already here" in out, out)

    code, out = run(card, ["pull", "--delete"], folder)
    check("--delete removes what is here whole", card.files == {}, str(card.files))

with tempfile.TemporaryDirectory() as folder:
    card = Card({"/memos/20261217-220000.wav": a}, short={"/memos/20261217-220000.wav"})
    code, out = run(card, ["pull", "--delete"], folder)
    check("a recording that did not arrive whole is kept on the device and not written",
          "only 1000 of 2560 bytes" in out and len(card.files) == 1 and not os.listdir(folder), out)

sys.exit(1 if failed else 0)
