#!/usr/bin/env python3
"""Write PNG files of every kind texpack_host.c reads, each with the BGRA8
bytes it must decode to (NAME.png, NAME.bgra) and cases.txt (NAME, whether it
has alpha). usage: texpack_pngs.py OUTDIR"""
import os
import random
import struct
import sys
import zlib

ADAM7 = [(0, 8, 0, 8), (4, 8, 0, 8), (0, 4, 4, 8), (2, 4, 0, 4), (0, 2, 2, 4), (1, 2, 0, 2), (0, 1, 1, 2)]


def chunk(k, d):
    return struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d) & 0xffffffff)


def pack_row(samples, depth):
    if depth == 16:
        return b''.join(struct.pack('>H', s) for s in samples)
    if depth == 8:
        return bytes(samples)
    out, acc, n = bytearray(), 0, 0
    for s in samples:
        acc = (acc << depth) | s
        n += depth
        if n == 8:
            out.append(acc)
            acc = n = 0
    if n:
        out.append(acc << (8 - n))
    return bytes(out)


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else b if pb <= pc else c


def filt(rows, bpp):
    out, prev = bytearray(), None
    for i, r in enumerate(rows):
        ft = i % 5
        up = prev or bytes(len(r))
        f = bytearray()
        for j, v in enumerate(r):
            a = r[j - bpp] if j >= bpp else 0
            b = up[j]
            c = up[j - bpp] if j >= bpp else 0
            f.append((v - (0, a, b, (a + b) >> 1, paeth(a, b, c))[ft]) & 255)
        out += bytes((ft,)) + f
        prev = r
    return bytes(out)


def png(path, w, h, depth, ctype, pix, extra=b'', interlace=0):
    """pix[y][x]: a tuple of the channel samples."""
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    bpp = max(1, ch * depth // 8)
    raw = bytearray()
    passes = ADAM7 if interlace else [(0, 1, 0, 1)]
    for x0, xs, y0, ys in passes:
        rows = []
        for y in range(y0, h, ys):
            rows.append(pack_row([s for x in range(x0, w, xs) for s in pix[y][x]], depth))
        if rows and rows[0]:
            raw += filt(rows, bpp)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, depth, ctype, 0, 0, interlace))
                + extra + chunk(b'IDAT', zlib.compress(bytes(raw))) + chunk(b'IEND', b''))


def main():
    out = sys.argv[1]
    rnd = random.Random(7)
    cases = []

    def case(name, w, h, depth, ctype, gen, to_bgra, extra=b'', interlace=0):
        alpha = int(ctype in (4, 6) or b'tRNS' in extra)
        pix = [[gen(x, y) for x in range(w)] for y in range(h)]
        png(os.path.join(out, name + '.png'), w, h, depth, ctype, pix, extra, interlace)
        with open(os.path.join(out, name + '.bgra'), 'wb') as f:
            f.write(bytes(v for y in range(h) for x in range(w) for v in to_bgra(pix[y][x])))
        cases.append(f'{name} {alpha}')

    r8 = lambda: rnd.randrange(256)
    case('rgba8', 13, 7, 8, 6, lambda x, y: (r8(), r8(), r8(), r8()), lambda p: (p[2], p[1], p[0], p[3]))
    case('rgb8', 9, 11, 8, 2, lambda x, y: (r8(), r8(), r8()), lambda p: (p[2], p[1], p[0], 255))
    case('rgba16', 5, 6, 16, 6, lambda x, y: tuple(rnd.randrange(65536) for _ in range(4)),
         lambda p: (p[2] >> 8, p[1] >> 8, p[0] >> 8, p[3] >> 8))
    case('ga8', 7, 5, 8, 4, lambda x, y: (r8(), r8()), lambda p: (p[0], p[0], p[0], p[1]))
    case('gray1', 11, 4, 1, 0, lambda x, y: (rnd.randrange(2),), lambda p: (p[0] * 255,) * 3 + (255,))
    case('gray4', 7, 3, 4, 0, lambda x, y: (rnd.randrange(16),), lambda p: (p[0] * 17,) * 3 + (255,))
    key = 1234
    case('gray16t', 6, 6, 16, 0, lambda x, y: (key if (x + y) % 3 == 0 else rnd.randrange(65536),),
         lambda p: (p[0] >> 8,) * 3 + (0 if p[0] == key else 255,),
         extra=chunk(b'tRNS', struct.pack('>H', key)))
    case('rgb8t', 5, 5, 8, 2, lambda x, y: (10, 20, 30) if x == y else (r8(), r8(), r8()),
         lambda p: (p[2], p[1], p[0], 0 if p == (10, 20, 30) else 255),
         extra=chunk(b'tRNS', struct.pack('>HHH', 10, 20, 30)))
    pal = [(r8(), r8(), r8()) for _ in range(16)]
    trns = bytes(r8() for _ in range(10))     # entries 10.. keep 255
    case('pal4t', 9, 7, 4, 3, lambda x, y: (rnd.randrange(16),),
         lambda p: (pal[p[0]][2], pal[p[0]][1], pal[p[0]][0], trns[p[0]] if p[0] < 10 else 255),
         extra=chunk(b'PLTE', bytes(v for c in pal for v in c)) + chunk(b'tRNS', trns))
    case('adam7', 19, 13, 8, 6, lambda x, y: (r8(), r8(), r8(), r8()), lambda p: (p[2], p[1], p[0], p[3]),
         interlace=1)
    case('adam7small', 3, 2, 8, 2, lambda x, y: (r8(), r8(), r8()), lambda p: (p[2], p[1], p[0], 255),
         interlace=1)
    with open(os.path.join(out, 'cases.txt'), 'w') as f:
        f.write('\n'.join(cases) + '\n')


if __name__ == '__main__':
    main()
