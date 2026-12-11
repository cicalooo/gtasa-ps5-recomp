#!/usr/bin/env python3
"""make_ps_buttons.py - draw the PlayStation button prompts texture pack.

usage: python3 -I tools/make_ps_buttons.py <game>/models/xbxbtns.txd [outdir]

The Xbox game draws its button prompts from the 26 textures of
models/xbxbtns.txd (A B X Y, White, Black, the triggers, the sticks with their
French, Italian and Spanish letters, the D-pad arrows). This draws a PlayStation
picture for each, at 4x their size, from shapes (nothing of the game's own
pixels), and names each PNG by the texture's key as the toolkit's texture
packs read it (nv2a_texpack.h: nv2a_texrep_hash of the level-0 bytes). The
TXD is read only for those keys: they are numbers, the PNGs are our own art.

The port reads the pack from assets/textures/ps-buttons (src/gta_texpacks.c).
Pad mapping (the toolkit's SDL layer): Cross A, Circle B, Square X,
Triangle Y, L1 Black, R1 White, L2/R2 the triggers, L3/R3 the sticks.
"""
import math
import os
import struct
import sys
import zlib

# ── the keys ────────────────────────────────────────────────────────────

SEED = 0xCBF29CE484222325
PRIME = 0x100000001B3
M64 = (1 << 64) - 1


def tex_hash(p, h=SEED):
    """nv2a_tex_hash (the toolkit's nv2a_backend_common.c)."""
    lanes = [h, h ^ 1, h ^ 2, h ^ 3]
    n, i = len(p), 0
    while i + 32 <= n:
        w = struct.unpack_from('<4Q', p, i)
        for k in range(4):
            lanes[k] = ((lanes[k] ^ w[k]) * PRIME) & M64
        i += 32
    while i < n:
        lanes[0] = ((lanes[0] ^ p[i]) * PRIME) & M64
        i += 1
    return ((lanes[0] ^ ((lanes[1] << 1) & M64) ^ ((lanes[2] << 2) & M64)
             ^ ((lanes[3] << 3) & M64)) * PRIME) & M64


def txd_textures(path):
    """{name: (w, h, level-0 bytes)} of an Xbox RenderWare texture dictionary."""
    b = open(path, 'rb').read()
    kind, size, _ = struct.unpack_from('<III', b, 0)
    if kind != 0x16:
        sys.exit(f'{path}: not a texture dictionary')
    off = 12 + 12 + struct.unpack_from('<I', b, 16)[0]
    out = {}
    while off + 12 <= len(b):
        kind, size, _ = struct.unpack_from('<III', b, off)
        if kind == 0x15:
            s0 = off + 12
            _, ssz, _ = struct.unpack_from('<III', b, s0)
            s = b[s0 + 12:s0 + 12 + ssz]
            name = s[8:40].split(b'\0')[0].decode()
            _, _, w, h, depth, levels, _, comp, total = struct.unpack_from('<IiHHBBBBi', s, 72)
            if comp or depth != 8 or levels != 1:
                sys.exit(f'{path}: {name} is not the one-level P8 texture this expects')
            out[name] = (w, h, s[len(s) - total:])
        off += 12 + size
    return out

# ── drawing: signed distances, one pixel of edge ────────────────────────


def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    l2 = dx * dx + dy * dy
    t = 0.0 if l2 == 0 else max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / l2))
    ex, ey = px - (ax + t * dx), py - (ay + t * dy)
    return math.sqrt(ex * ex + ey * ey)


class Strokes:
    """Lines of width t with round ends and joins."""

    def __init__(self, polylines, t):
        self.segs = [(a[0], a[1], b[0], b[1]) for pl in polylines for a, b in zip(pl, pl[1:])]
        self.t = t
        xs = [v for s in self.segs for v in (s[0], s[2])]
        ys = [v for s in self.segs for v in (s[1], s[3])]
        self.box = (min(xs) - t, min(ys) - t, max(xs) + t, max(ys) + t)

    def d(self, x, y):
        return min(seg_dist(x, y, *s) for s in self.segs) - self.t / 2


class RoundBox:
    def __init__(self, cx, cy, hw, hh, r):
        self.c, self.hw, self.hh, self.r = (cx, cy), hw, hh, r
        self.box = (cx - hw - 1, cy - hh - 1, cx + hw + 1, cy + hh + 1)

    def d(self, x, y):
        qx = abs(x - self.c[0]) - self.hw + self.r
        qy = abs(y - self.c[1]) - self.hh + self.r
        return (math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0)) - self.r


class Disc(RoundBox):
    def __init__(self, cx, cy, r):
        super().__init__(cx, cy, r, r, r)


class Outline:
    """The band of width t just inside a shape's edge, inset by `inset`."""

    def __init__(self, shape, t, inset):
        self.s, self.t, self.inset = shape, t, inset
        self.box = shape.box

    def d(self, x, y):
        return abs(self.s.d(x, y) + self.inset + self.t / 2) - self.t / 2


class Union:
    def __init__(self, *shapes):
        self.shapes = shapes
        self.box = (min(s.box[0] for s in shapes), min(s.box[1] for s in shapes),
                    max(s.box[2] for s in shapes), max(s.box[3] for s in shapes))

    def d(self, x, y):
        return min(s.d(x, y) for s in self.shapes)


class Polygon:
    """A filled convex polygon (any winding)."""

    def __init__(self, *pts):
        self.p = pts
        self.box = (min(v[0] for v in pts) - 1, min(v[1] for v in pts) - 1,
                    max(v[0] for v in pts) + 1, max(v[1] for v in pts) + 1)
        (ax, ay), (bx, by), (cx, cy) = pts[:3]
        self.sign = 1 if (bx - ax) * (cy - ay) - (by - ay) * (cx - ax) > 0 else -1

    def d(self, x, y):
        p, n = self.p, len(self.p)
        dist = min(seg_dist(x, y, *p[i], *p[(i + 1) % n]) for i in range(n))
        inside = all(self.sign * ((p[(i + 1) % n][0] - p[i][0]) * (y - p[i][1])
                                  - (p[(i + 1) % n][1] - p[i][1]) * (x - p[i][0])) >= 0
                     for i in range(n))
        return -dist if inside else dist


class Canvas:
    def __init__(self, w, h, under=(22, 22, 26)):
        self.w, self.h = w, h
        # straight alpha; under transparent texels a dark colour, so the
        # sampler's filtering at the edges darkens rather than glows
        self.px = [[under[0], under[1], under[2], 0.0] for _ in range(w * h)]

    def fill(self, shape, rgb, opacity=1.0):
        x0, y0, x1, y1 = shape.box
        for y in range(max(0, int(y0) - 1), min(self.h, int(math.ceil(y1)) + 2)):
            for x in range(max(0, int(x0) - 1), min(self.w, int(math.ceil(x1)) + 2)):
                cov = max(0.0, min(1.0, 0.5 - shape.d(x + 0.5, y + 0.5))) * opacity
                if cov <= 0:
                    continue
                p = self.px[y * self.w + x]
                a = cov + p[3] * (1 - cov)
                for k in range(3):
                    p[k] = (rgb[k] * cov + p[k] * p[3] * (1 - cov)) / a
                p[3] = a

    def png(self, path):
        raw = bytearray()
        for y in range(self.h):
            raw.append(0)
            for x in range(self.w):
                r, g, b, a = self.px[y * self.w + x]
                raw += bytes((round(r), round(g), round(b), round(a * 255)))

        def chunk(kind, data):
            return (struct.pack('>I', len(data)) + kind + data
                    + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff))
        with open(path, 'wb') as f:
            f.write(b'\x89PNG\r\n\x1a\n')
            f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', self.w, self.h, 8, 6, 0, 0, 0)))
            f.write(chunk(b'IDAT', zlib.compress(bytes(raw), 9)))
            f.write(chunk(b'IEND', b''))

# ── the letters: strokes in a box one cap high (y down) ─────────────────


def arc(cx, cy, r, a0, a1, n=14):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


GLYPHS = {
    'L': (0.56, [[(0, 0), (0, 1), (0.56, 1)]]),
    'R': (0.62, [[(0, 1), (0, 0), (0.3, 0)] + arc(0.3, 0.26, 0.26, -90, 90)[1:] + [(0, 0.52)],
                 [(0.26, 0.52), (0.62, 1)]]),
    '1': (0.40, [[(0.04, 0.24), (0.34, 0), (0.34, 1)]]),
    '2': (0.62, [arc(0.30, 0.29, 0.29, 195, 400) + [(0, 1), (0.62, 1)]]),
}


def text(s, cx, cy, cap, t):
    gap = 0.30
    width = sum(GLYPHS[c][0] for c in s) + gap * (len(s) - 1)
    x = cx - width * cap / 2
    lines = []
    for c in s:
        adv, pls = GLYPHS[c]
        for pl in pls:
            lines.append([(x + u * cap, cy - cap / 2 + v * cap) for u, v in pl])
        x += (adv + gap) * cap
    return Strokes(lines, t)

# ── the buttons ─────────────────────────────────────────────────────────


DARK = (22, 22, 26)
RIM = (104, 104, 112)
WHITE = (236, 236, 236)
CROSS = (124, 178, 232)
CIRCLE = (255, 102, 102)
SQUARE = (232, 142, 204)
TRIANGLE = (64, 224, 176)
S = 128          # 4x the game's 32


def disc(c):
    d = Disc(S / 2, S / 2, S / 2 - 2)
    c.fill(d, DARK)
    c.fill(Outline(d, 3.5, 3), RIM)


def face(kind):
    c = Canvas(S, S)
    disc(c)
    m, t = S / 2, 10.5
    if kind == 'cross':
        k = 21
        c.fill(Strokes([[(m - k, m - k), (m + k, m + k)], [(m - k, m + k), (m + k, m - k)]], t), CROSS)
    elif kind == 'circle':
        c.fill(Outline(Disc(m, m, 25 + t / 2), t, 0), CIRCLE)
    elif kind == 'square':
        k = 21
        c.fill(Strokes([[(m - k, m - k), (m + k, m - k), (m + k, m + k), (m - k, m + k), (m - k, m - k)]], t),
               SQUARE)
    else:
        r, cy = 27, m + 4
        v = [(m + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))) for a in (-90, 30, 150)]
        c.fill(Strokes([v + [v[0]]], t), TRIANGLE)
    return c


def bumper(label):
    c = Canvas(S, S)
    b = RoundBox(S / 2, S / 2, S / 2 - 3, 36, 18)
    c.fill(b, DARK)
    c.fill(Outline(b, 3.5, 3), RIM)
    c.fill(text(label, S / 2, S / 2, 36, 8.5), WHITE)
    return c


def trigger(label):
    c = Canvas(S, S // 2)
    b = RoundBox(S / 2, S / 4, S / 2 - 3, S / 4 - 3, 14)
    c.fill(b, DARK)
    c.fill(Outline(b, 3.5, 3), RIM)
    c.fill(text(label, S / 2, S / 4, 32, 7.5), WHITE)
    return c


def stick(label):
    c = Canvas(S, S)
    disc(c)
    c.fill(Outline(Disc(S / 2, S / 2, 42), 4, 0), (78, 78, 86))
    c.fill(text(label, S / 2, S / 2, 44, 10), WHITE)
    return c


def dpad(way):
    """One button of the D-pad, as the pad has it: a pentagon whose point
    faces the pad's centre, an arrow on it. The game puts the four side by
    side for "any direction", so each must read alone and in a row."""
    c = Canvas(S, S)
    m = S / 2
    turn = math.radians({'up': 0, 'right': 90, 'down': 180, 'left': 270}[way])

    def rot(pts):
        return [(m + (x - m) * math.cos(turn) - (y - m) * math.sin(turn),
                 m + (x - m) * math.sin(turn) + (y - m) * math.cos(turn)) for x, y in pts]
    key = Polygon(*rot([(36, 6), (92, 6), (92, 80), (64, 116), (36, 80)]))
    c.fill(key, WHITE)
    c.fill(Outline(key, 5, 0), DARK)
    c.fill(Polygon(*rot([(64, 20), (82, 50), (46, 50)])), DARK)
    return c


PICTURES = {
    'A': lambda: face('cross'), 'B': lambda: face('circle'),
    'X': lambda: face('square'), 'Y': lambda: face('triangle'),
    'BLACK': lambda: bumper('L1'), 'WHITE': lambda: bumper('R1'),
    'up': lambda: dpad('up'), 'down': lambda: dpad('down'),
    'left': lambda: dpad('left'), 'right': lambda: dpad('right'),
}
# the triggers and sticks under each language's letters: L/R (English,
# German), G/D (French), S/D and Sx/Dx (Italian), I/D (Spanish)
for left in ('', 'G', 'S', 'Sx', 'I'):
    PICTURES[(left or 'L') + 'LONG' if left else 'L'] = lambda: trigger('L2')
    PICTURES[left + 'STICK' if left else 'LSTICK'] = lambda: stick('L')
for right in ('', 'D', 'Dx'):
    PICTURES[(right or 'R') + 'LONG' if right else 'R'] = lambda: trigger('R2')
    PICTURES[right + 'STICK' if right else 'RSTICK'] = lambda: stick('R')


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    tex = txd_textures(sys.argv[1])
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'textures', 'ps-buttons')
    os.makedirs(out, exist_ok=True)
    missing = sorted(set(tex) ^ set(PICTURES))
    if missing:
        sys.exit(f'the TXD and this script disagree about: {missing}')
    keys = {name: tex_hash(data) for name, (w, h, data) in tex.items()}
    if len(set(keys.values())) != len(keys):
        sys.exit('two textures share a key')
    for f in os.listdir(out):
        if f.endswith('.png'):
            os.remove(os.path.join(out, f))
    lines = []
    for name in sorted(tex, key=str.lower):
        w, h, _ = tex[name]
        pic = PICTURES[name]()
        if (pic.w, pic.h) != (4 * w, 4 * h):
            sys.exit(f'{name}: drawn {pic.w}x{pic.h}, the game\'s is {w}x{h}')
        pic.png(os.path.join(out, f'{keys[name]:016x}.png'))
        lines.append(f'{keys[name]:016x}.png  {name}  ({w}x{h} -> {pic.w}x{pic.h})')
    with open(os.path.join(out, 'textures.txt'), 'w') as f:
        f.write('# PlayStation button prompts: the game\'s models/xbxbtns.txd texture each PNG\n'
                '# replaces (made by tools/make_ps_buttons.py; our own art)\n')
        f.write('\n'.join(lines) + '\n')
    print(f'{len(lines)} pictures in {out}')


if __name__ == '__main__':
    main()
