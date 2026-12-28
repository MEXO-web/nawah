#!/usr/bin/env python3
"""Recover the .glb each atlas *-b64.mjs module wraps, from the published site.

The module is the only surviving copy of those bytes: the .glb it names exists
neither on the site nor in this repository. For the generated modules the header
records the size and sha256 of the file that was packed, so the recovery can be
checked instead of trusted; this script checks it, and refuses to write anything
unless every module agrees with the manifest.

    python3 tools/recover-atlas-glb.py --site https://mexo-web.github.io/isla-web/nawah --out .
    python3 tools/recover-atlas-glb.py --site ... --out . --check-only

Exit 0: every module decoded to the bytes the manifest names, and every file was
written (or, with --check-only, would be).
Exit 1: something did not match. Nothing was written.

Two things the header is not: it names the file that was packed, not the path the
module serves (b10-shopfix-b64.mjs serves scenes/packed/models/b10-plaster.glb
and its header says b10-shopfix-one.glb), and one module can wrap more than one
model (actor-blob-b64.mjs carries B64 and B64_CAR). So the header is checked
against the bytes, and the bytes are checked against the manifest, by path.
"""
import argparse
import base64
import hashlib
import json
import os
import re
import sys
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
MANIFEST = os.path.join(HERE, "atlas-glb-manifest.json")
HEADER = re.compile(r"^ \* Source (\S+), (\d+) bytes, sha256 ([0-9a-f]{64})", re.M)
PATH_VAR = re.compile(r"const (PATH[A-Z0-9_]*) = '([^']+)'")
B64_VAR = re.compile(r"const (B64[A-Z0-9_]*) = `\n?([A-Za-z0-9+/=\s]+)`")


def fetch(url, cache_buster):
    separator = "&" if "?" in url else "?"
    request = urllib.request.Request(f"{url}{separator}cb={cache_buster}", headers={"cache-control": "no-cache"})
    with urllib.request.urlopen(request, timeout=60) as response:
        return response.read().decode("utf-8", "replace")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--site", default="https://mexo-web.github.io/isla-web/nawah")
    parser.add_argument("--out", default=".")
    parser.add_argument("--check-only", action="store_true")
    parser.add_argument("--cache-buster", default="atlas-glb-1")
    args = parser.parse_args()

    manifest = json.load(open(MANIFEST))
    expected = {entry["path"]: entry for entry in manifest["entries"]}
    modules = sorted({entry["module"] for entry in manifest["entries"]})

    problems = []
    recovered = []
    seen_paths = set()

    for module in modules:
        try:
            body = fetch(f"{args.site}/{module}", args.cache_buster)
        except Exception as error:  # noqa: BLE001
            problems.append(f"{module}: could not be fetched ({error})")
            continue
        paths = dict(PATH_VAR.findall(body))
        blobs = B64_VAR.findall(body)
        if not blobs:
            problems.append(f"{module}: no base64 in the module")
            continue
        for var, payload in blobs:
            suffix = var[len("B64"):]
            path = paths.get("PATH" + suffix) or paths.get("PATH")
            if not path:
                problems.append(f"{module}: {var} has no PATH to serve")
                continue
            if path not in expected:
                problems.append(f"{module}: serves {path}, which the manifest does not name")
                continue
            entry = expected[path]
            try:
                data = base64.b64decode("".join(payload.split()))
            except Exception as error:  # noqa: BLE001
                problems.append(f"{module}: {var} did not decode ({error})")
                continue
            digest = hashlib.sha256(data).hexdigest()
            if len(data) != entry["bytes"] or digest != entry["sha256"]:
                problems.append(
                    f"{path}: decoded {len(data)} bytes sha256 {digest}, "
                    f"the manifest says {entry['bytes']} bytes sha256 {entry['sha256']}"
                )
                continue
            header = HEADER.search(body)
            if header:
                if int(header.group(2)) != len(data) or header.group(3) != digest:
                    problems.append(f"{module}: the module's own header disagrees with the bytes it carries")
                    continue
            elif entry["header_verified"] is not None:
                problems.append(f"{module}: the manifest says this module records a header hash, and it does not")
                continue

            # An entry with save_as is written under a different name, because a
            # file the repository already holds sits on its own path and neither
            # one is allowed to replace the other.
            target = os.path.join(args.out, entry.get("save_as") or path)
            if os.path.exists(target):
                with open(target, "rb") as f:
                    if hashlib.sha256(f.read()).hexdigest() != digest:
                        problems.append(f"{path}: already in the tree with different bytes; refusing to overwrite")
                        continue
                recovered.append((entry, data, "already present"))
            else:
                recovered.append((entry, data, "to write" + (" (as " + entry["save_as"] + ")" if entry.get("save_as") else "")))
            seen_paths.add(path)

    for path, entry in expected.items():
        if path not in seen_paths:
            problems.append(f"{path}: in the manifest and no module served it")

    print(f"modules in the manifest: {len(modules)}")
    print(f"models recovered: {len(recovered)} of {len(expected)}")
    print(f"problems: {len(problems)}")
    print(f"bytes: {sum(len(data) for _, data, _ in recovered):,}")
    for entry, data, state in recovered:
        print(f"  {state:14s} {len(data):>10,}  {hashlib.sha256(data).hexdigest()}  {entry['path']}")

    if problems:
        print("\nnothing was written:", file=sys.stderr)
        for problem in problems:
            print(f"  {problem}", file=sys.stderr)
        return 1

    if args.check_only:
        print("\ncheck only: nothing written")
        return 0

    written = 0
    write_failures = 0
    for entry, data, state in recovered:
        if state == "already present":
            continue
        target = os.path.join(args.out, entry.get("save_as") or entry["path"])
        try:
            os.makedirs(os.path.dirname(target) or ".", exist_ok=True)
            with open(target, "wb") as f:
                f.write(data)
        except OSError as error:
            # Say which file and why, and keep going to the end, so one run
            # names every file that could not be written instead of the first.
            print(f"could not write {target}: {error}", file=sys.stderr)
            write_failures += 1
            continue
        written += 1
    print(f"\nwritten: {written} file(s), failed: {write_failures}")
    return 0 if write_failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
