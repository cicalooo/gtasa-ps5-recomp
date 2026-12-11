"""Write an Xbox disc image (XDVDFS) from a folder, for the install test.

Usage: python3 -I make_xiso.py SOURCE_DIR OUT.iso [--offset BYTES]

--offset places the file system where a full disc dump has its game
partition (0x18300000 for XGD1), with nothing before it (a sparse file).
Directory tables are balanced binary trees, entries in pre-order so the
root is at offset 0, none crossing a sector, 0xFF padding (as ps5/src/install.c
expects them).
"""
import os
import struct
import sys

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"


def sectors(n):
    return (n + SECTOR - 1) // SECTOR


class Node:
    def __init__(self, name, path, is_dir):
        self.name, self.path, self.is_dir = name, path, is_dir
        self.left = self.right = None
        self.offset = 0
        self.sector = 0
        self.size = 0


def tree(nodes):
    if not nodes:
        return None
    mid = len(nodes) // 2
    root = nodes[mid]
    root.left = tree(nodes[:mid])
    root.right = tree(nodes[mid + 1:])
    return root


def preorder(n):
    if n:
        yield n
        yield from preorder(n.left)
        yield from preorder(n.right)


def entry_len(n):
    return (14 + len(n.name.encode()) + 3) & ~3


class Image:
    def __init__(self):
        self.next_sector = 33          # after the volume descriptor
        self.writes = []               # (sector, bytes or path)

    def alloc(self, nbytes):
        s = self.next_sector
        self.next_sector += max(1, sectors(nbytes))
        return s

    def directory(self, path):
        """Lay out a directory; returns (sector, size)."""
        names = sorted(os.listdir(path), key=lambda s: s.upper())
        nodes = [Node(n, os.path.join(path, n), os.path.isdir(os.path.join(path, n))) for n in names]
        if not nodes:
            return 0, 0
        root = tree(nodes)
        order = list(preorder(root))
        off = 0
        for n in order:
            ln = entry_len(n)
            if off // SECTOR != (off + ln - 1) // SECTOR:
                off = (off // SECTOR + 1) * SECTOR
            n.offset = off
            off += ln
        size = off
        table_sector = self.alloc(size)
        for n in order:                # children first need their sectors
            if n.is_dir:
                n.sector, n.size = self.directory(n.path)
            else:
                n.size = os.path.getsize(n.path)
                n.sector = self.alloc(n.size) if n.size else 0
                if n.size:
                    self.writes.append((n.sector, n.path))
        table = bytearray(b"\xff" * (sectors(size) * SECTOR))
        for n in order:
            name = n.name.encode()
            e = struct.pack("<HHIIBB", n.left.offset // 4 if n.left else 0,
                            n.right.offset // 4 if n.right else 0,
                            n.sector, n.size, 0x10 if n.is_dir else 0x20, len(name)) + name
            e += b"\xff" * (entry_len(n) - len(e))
            table[n.offset:n.offset + len(e)] = e
        self.writes.append((table_sector, bytes(table[:size])))
        return table_sector, size


def main():
    src, out = sys.argv[1], sys.argv[2]
    base = int(sys.argv[4], 0) if len(sys.argv) > 4 and sys.argv[3] == "--offset" else 0
    img = Image()
    root_sector, root_size = img.directory(src)
    vd = bytearray(SECTOR)
    vd[0:20] = MAGIC
    vd[0x14:0x1C] = struct.pack("<II", root_sector, root_size)
    vd[0x7EC:0x800] = MAGIC
    with open(out, "wb") as f:
        f.seek(base + 32 * SECTOR)
        f.write(vd)
        for sector, data in img.writes:
            f.seek(base + sector * SECTOR)
            if isinstance(data, bytes):
                f.write(data)
            else:
                with open(data, "rb") as s:
                    while True:
                        chunk = s.read(1 << 20)
                        if not chunk:
                            break
                        f.write(chunk)
        f.truncate(base + img.next_sector * SECTOR)


if __name__ == "__main__":
    main()
