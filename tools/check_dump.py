#!/usr/bin/env python3
"""Check that your game is the version this port needs, before copying it to the PS5.

    python3 check_dump.py PATH

PATH is your disc image (.iso or .xiso: an Xbox file system image or a full
disc dump), the folder with your disc's files (default.xbe at its top or one
folder down), or default.xbe itself. Nothing is written.

The port runs only Grand Theft Auto: San Andreas for the Original Xbox, USA
release (title ID 54540082), because its code was translated from that
release's default.xbe. This makes the check the PS5 title makes at every
start (ps5/src/install.c): the title ID, then a SHA-256 over the code and data
sections in header order. The header is left out, since dumps of the same
disc differ there (region and media flags), and the code does not.

SPDX-License-Identifier: MIT
"""
import hashlib
import os
import struct
import sys

TITLE_ID = 0x54540082
SECTIONS_SHA256 = "e8b4f02d1a6caeb22b9f1dc4a1a453d851ba5f0bce3249d7b4defbed77f24646"
SECTOR = 2048
# Where the Xbox file system starts: a plain image, then full dumps (XGD1, XGD2, XGD3)
BASES = (0, 0x18300000, 0x0FD90000, 0x02080000)
MAGIC = b"MICROSOFT*XBOX*MEDIA"


def check_xbe(data):
    """(ok, why): the release's default.xbe or not."""
    if len(data) < 0x178 or data[:4] != b"XBEH":
        return False, "this is not an Xbox program (no XBEH header)"
    base, = struct.unpack_from("<I", data, 0x104)
    cert, = struct.unpack_from("<I", data, 0x118)
    count, headers = struct.unpack_from("<II", data, 0x11C)
    c = cert - base
    if c < 0 or c + 12 > len(data):
        return False, "its header is damaged"
    title, = struct.unpack_from("<I", data, c + 8)
    if title != TITLE_ID:
        return False, f"title ID {title:08X}: not San Andreas for the Xbox (54540082)"
    h = headers - base
    if count == 0 or count > 64 or h < 0 or h + count * 56 > len(data):
        return False, "its section table is damaged"
    sha = hashlib.sha256()
    for i in range(count):
        raw, size = struct.unpack_from("<II", data, h + 56 * i + 12)
        if raw + size > len(data):
            return False, "it is cut short"
        sha.update(data[raw:raw + size])
    if sha.hexdigest() != SECTIONS_SHA256:
        return False, ("San Andreas for the Xbox, but not the USA release this port is built from "
                       "(another region or printing, or modified code)")
    return True, "the USA Original Xbox release (54540082): this port runs it"


def xbe_from_image(path):
    """default.xbe's bytes from an Xbox disc image, or (None, why)."""
    with open(path, "rb") as f:
        for base in BASES:
            f.seek(base + 32 * SECTOR)
            vd = f.read(SECTOR)
            if len(vd) == SECTOR and vd[:20] == MAGIC and vd[0x7EC:0x7EC + 20] == MAGIC:
                root_sector, root_size = struct.unpack_from("<II", vd, 0x14)
                f.seek(base + root_sector * SECTOR)
                table = f.read(root_size)
                found = find_entry(table, 0, 0)
                if not found:
                    return None, "no default.xbe at the top of the image"
                sector, size = found
                f.seek(base + sector * SECTOR)
                return f.read(size), None
    return None, "not an Xbox disc image (no XDVDFS volume found)"


def find_entry(table, at, depth):
    """The root's default.xbe in a directory table (a binary tree): (sector, size)."""
    o = at * 4
    if depth > 1024 or o + 14 > len(table):
        return None
    left, right, sector, size, attrs, n = struct.unpack_from("<HHIIBB", table, o)
    if left == 0xFFFF and right == 0xFFFF:
        return None
    name = table[o + 14:o + 14 + n].decode("latin-1")
    if name.lower() == "default.xbe" and not attrs & 0x10:
        return sector, size
    for sub in (left, right):
        if sub:
            r = find_entry(table, sub, depth + 1)
            if r:
                return r
    return None


def main():
    if len(sys.argv) != 2:
        print(__doc__.split("\n\n")[1])
        return 2
    path = sys.argv[1]
    if os.path.isdir(path):
        xbe = os.path.join(path, "default.xbe")
        if not os.path.isfile(xbe):
            subs = [os.path.join(path, d, "default.xbe") for d in sorted(os.listdir(path))]
            subs = [s for s in subs if os.path.isfile(s)]
            if not subs:
                print("NO: no default.xbe in that folder or one folder down")
                return 1
            xbe = subs[0]
        data, why = open(xbe, "rb").read(), None
    elif path.lower().endswith((".iso", ".xiso")):
        data, why = xbe_from_image(path)
    else:
        data, why = open(path, "rb").read(), None
    if data is None:
        print(f"NO: {why}")
        return 1
    ok, why = check_xbe(data)
    print(f"{'YES' if ok else 'NO'}: {why}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
