#!/usr/bin/env python3
"""Fetch the voice recorder's recordings (D-77) from the device to this computer.

  python3 scripts/memos.py list
  python3 scripts/memos.py pull [--to <folder>] [--delete]

The recordings are fetched through the parents' page and its password, the same way as every other file
(/api/files, /api/file with from=): over the home Wi-Fi or the device's access point, or over the USB cable
with scripts/webbridge.py running (its default address is the default here). They never go out over the mobile
network: the device has no way to send a file there.

  --url <address>    the parents' page (default http://localhost:8081, the USB bridge)
  --to <folder>      where pull writes (default ./memos); a recording already there with the same size is skipped
  --delete           after a recording has arrived whole, delete it on the device

The password is asked for; PHONE_OS_PASSWORD in the environment spares the question (a script of the parents).
"""

import argparse
import base64
import getpass
import json
import os
import sys
import urllib.error
import urllib.parse
import urllib.request

FOLDER = "/memos"


class Device:
    def __init__(self, url, password, opener=None):
        self.url = url.rstrip("/")
        self.auth = "Basic " + base64.b64encode((":" + password).encode("utf-8")).decode("ascii")
        self.open = opener or urllib.request.urlopen

    def request(self, method, path, query):
        url = self.url + path + "?" + urllib.parse.urlencode(query)
        req = urllib.request.Request(url, method=method)
        req.add_header("Authorization", self.auth)
        req.add_header("X-Phone-OS", "1")
        try:
            with self.open(req) as answer:
                return answer.status, dict(answer.headers), answer.read()
        except urllib.error.HTTPError as e:
            return e.code, dict(e.headers), e.read()

    def memos(self):
        """The recordings on the card: (name, size), oldest first (the names are their times)."""
        status, _, body = self.request("GET", "/api/files", {"path": FOLDER})
        if status == 404:
            return []
        if status != 200:
            raise SystemExit(f"Listing {FOLDER} failed: {status} {body[:200].decode('utf-8', 'replace')}")
        entries = json.loads(body.decode("utf-8"))["entries"]
        return sorted((e["name"], e["size"]) for e in entries if not e["dir"] and e["name"].endswith(".wav"))

    def fetch(self, name, size):
        """The whole file, piece by piece; the device answers at most about 12 KB at a time."""
        data = b""
        while len(data) < size:
            status, headers, body = self.request("GET", "/api/file", {"path": f"{FOLDER}/{name}", "from": len(data)})
            if status != 200:
                raise SystemExit(f"Reading {name} failed at byte {len(data)}: {status}")
            if not body:
                break
            data += body
        return data

    def delete(self, name):
        status, _, body = self.request("DELETE", "/api/file", {"path": f"{FOLDER}/{name}"})
        return status == 200


def main(argv=None, device=None, out=sys.stdout):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("command", choices=("list", "pull"))
    ap.add_argument("--url", default="http://localhost:8081")
    ap.add_argument("--to", default="memos")
    ap.add_argument("--delete", action="store_true")
    args = ap.parse_args(argv)

    if device is None:
        password = os.environ.get("PHONE_OS_PASSWORD") or getpass.getpass("Password of the parents' page: ")
        device = Device(args.url, password)
    memos = device.memos()

    if args.command == "list":
        for name, size in memos:
            print(f"{name}  {size / 32000:6.0f} s  {size:>10} bytes", file=out)
        print(f"{len(memos)} recordings", file=out)
        return 0

    os.makedirs(args.to, exist_ok=True)
    fetched = skipped = 0
    for name, size in memos:
        target = os.path.join(args.to, name)
        if os.path.exists(target) and os.path.getsize(target) == size:
            skipped += 1
        else:
            data = device.fetch(name, size)
            if len(data) != size:
                print(f"{name}: only {len(data)} of {size} bytes arrived; not deleted", file=out)
                continue
            with open(target + ".part", "wb") as f:
                f.write(data)
            os.replace(target + ".part", target)
            fetched += 1
            print(f"{name}: {size} bytes", file=out)
        if args.delete and not device.delete(name):
            print(f"{name}: could not be deleted on the device", file=out)
    print(f"{fetched} fetched, {skipped} already here", file=out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
