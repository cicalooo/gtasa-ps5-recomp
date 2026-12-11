#!/usr/bin/env python3
"""Pack a title folder into the archive the bundle payload carries.

    python3 -I make_bundle.py TITLE_DIR OUT.bin --version VERSION

TITLE_DIR is the title folder as players install it (package.sh stages it).
The bundle payload (ps5/payload/bundle/bundle.c) writes it back out on the
console. Files are raw deflate (level 9); a file that is a byte-for-byte slice
of an earlier one (code.bin is the code inside eboot.bin) is stored as that
slice. Never a game file: any .xbe, .iso, .xiso, env.txt or args.txt is refused.

Format, little-endian:
  header   8 magic "GTSABND1", 4 entry count, 2 version length, the version,
           32 id (SHA-256 of all the entries)
  entry    1 kind (1 file, deflated; 2 file, a slice of an earlier one; 3 folder),
           2 path length, the path (relative, '/'), 4 mode, 8 size, 4 CRC-32,
           kind 1: 8 packed length, the raw deflate stream
           kind 2: 4 the earlier entry's index, 8 the offset in it

SPDX-License-Identifier: MIT
"""
import argparse
import hashlib
import os
import struct
import sys
import zlib

MAGIC = b"GTSABND1"
FILE, SLICE, FOLDER = 1, 2, 3
EXECUTABLE = 0o777
PLAIN = 0o666
REFUSED_SUFFIXES = (".xbe", ".iso", ".xiso")
REFUSED_NAMES = ("env.txt", "args.txt")
SLICE_MIN = 1 << 20


def executable(rel):
    return rel == "eboot.bin" or rel.startswith(("sce_module/", "payloads/"))


def walk(root):
    folders, files = [], []
    for here, dirs, names in os.walk(root):
        dirs.sort()
        rel_here = os.path.relpath(here, root)
        if rel_here != ".":
            folders.append(rel_here.replace(os.sep, "/"))
        for name in sorted(names):
            rel = os.path.join(rel_here, name) if rel_here != "." else name
            rel = rel.replace(os.sep, "/")
            if name.lower().endswith(REFUSED_SUFFIXES) or name.lower() in REFUSED_NAMES:
                sys.exit(f"make_bundle.py: {rel}: a game or test file is not packed")
            if os.path.islink(os.path.join(root, rel)):
                sys.exit(f"make_bundle.py: {rel}: a link")
            files.append(rel)
    # eboot.bin first: the slices are taken from it
    files.sort(key=lambda r: (r != "eboot.bin", r))
    return folders, files


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("title_dir")
    ap.add_argument("out")
    ap.add_argument("--version", required=True)
    a = ap.parse_args()
    folders, files = walk(a.title_dir)
    if "eboot.bin" not in files or "sce_sys/param.json" not in files:
        sys.exit("make_bundle.py: not a title folder (no eboot.bin or sce_sys/param.json)")

    entries = []
    contents = []          # (index, bytes) of files so far, for slices
    for rel in folders:
        path = rel.encode()
        entries.append(struct.pack("<BH", FOLDER, len(path)) + path + struct.pack("<IQI", EXECUTABLE, 0, 0))
    for rel in files:
        data = open(os.path.join(a.title_dir, rel), "rb").read()
        path = rel.encode()
        mode = EXECUTABLE if executable(rel) else PLAIN
        head = struct.pack("<H", len(path)) + path + struct.pack("<IQI", mode, len(data), zlib.crc32(data))
        source = None
        if len(data) >= SLICE_MIN:
            for index, earlier in contents:
                at = earlier.find(data[:4096])
                if at >= 0 and earlier[at:at + len(data)] == data:
                    source = (index, at)
                    break
        if source:
            entries.append(bytes([SLICE]) + head + struct.pack("<IQ", *source))
            print(f"  {rel}: {len(data)} bytes, a slice of entry {source[0]} at {source[1]}")
        else:
            c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
            packed = c.compress(data) + c.flush()
            entries.append(bytes([FILE]) + head + struct.pack("<Q", len(packed)) + packed)
        contents.append((len(entries) - 1, data))
    body = b"".join(entries)
    version = a.version.encode()
    header = MAGIC + struct.pack("<IH", len(entries), len(version)) + version + hashlib.sha256(body).digest()
    with open(a.out, "wb") as f:
        f.write(header + body)
    total = sum(len(d) for _, d in contents)
    print(f"==> {a.out}: {len(folders)} folders, {len(files)} files, {total} bytes -> {len(header) + len(body)}")


if __name__ == "__main__":
    main()
