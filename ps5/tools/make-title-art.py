#!/usr/bin/env python3
"""GTA San Andreas (Xbox recomp) for the PlayStation 5 - the title's home-screen art.

    make-title-art.py OUT_DIR

Writes OUT_DIR/icon0.png (512x512 RGBA, the tile) and OUT_DIR/pic0.dds and
pic1.dds (3840x2160 BC7, the backgrounds), as the console's other titles
carry them in sce_sys/. ShadowMountPlus refuses to register a folder title
without icon0.png. Original artwork: a sunset gradient, hills and the
title's name; no game art.

The backgrounds are BC7 (DXGI 98, a DX10 header), encoded plainly: each
4x4 block is mode 6 with both endpoints the block's mean and every index 0,
one flat colour per block, which a soft gradient does not show.

Needs Pillow. SPDX-License-Identifier: MIT
"""
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

FONT_BOLD = "/usr/share/fonts/noto/NotoSans-Bold.ttf"
FONT = "/usr/share/fonts/noto/NotoSans-Regular.ttf"
TOP = (38, 18, 66)       # dusk purple
MID = (214, 82, 64)      # sunset red
LOW = (250, 178, 84)     # horizon orange
HILLS = (24, 14, 32)


def lerp(a, b, t):
    return tuple(int(round(x + (y - x) * t)) for x, y in zip(a, b))


def scene(w, h, title_px, sub_px, text_y):
    img = Image.new("RGB", (w, h))
    px = img.load()
    for y in range(h):
        t = y / (h - 1)
        c = lerp(TOP, MID, t / 0.6) if t < 0.6 else lerp(MID, LOW, (t - 0.6) / 0.4)
        for x in range(w):
            px[x, y] = c
    d = ImageDraw.Draw(img)
    # the sun, low on the horizon
    r = h * 0.16
    cx, cy = w * 0.68, h * 0.70
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(255, 214, 120))
    # two ranges of hills
    import math
    for amp, base, freq, phase, col in ((0.07, 0.74, 2.3, 0.6, (60, 26, 52)),
                                        (0.05, 0.82, 3.1, 2.0, HILLS)):
        pts = [(0, h)]
        for i in range(0, 201):
            x = w * i / 200
            y = h * (base - amp * (0.6 * math.sin(freq * 6.283 * i / 200 + phase)
                                   + 0.4 * math.sin(2.7 * freq * 6.283 * i / 200)))
            pts.append((x, y))
        pts.append((w, h))
        d.polygon(pts, fill=col)
    bold = ImageFont.truetype(FONT_BOLD, title_px)
    reg = ImageFont.truetype(FONT, sub_px)
    for text, font, y in (("SAN ANDREAS", bold, text_y), ("XBOX RECOMP", reg, text_y + title_px * 1.15)):
        tw = d.textlength(text, font=font)
        x = (w - tw) / 2
        d.text((x + title_px * 0.04, y + title_px * 0.04), text, font=font, fill=(0, 0, 0))
        d.text((x, y), text, font=font, fill=(255, 255, 255))
    return img


def bc7_flat_blocks(img):
    """Mode 6, endpoint 0 = the block's mean (p-bit 1), indices 0."""
    w, h = img.size
    means = img.convert("RGBA").resize((w // 4, h // 4), Image.BOX)
    out = bytearray()
    pixels = means.get_flattened_data() if hasattr(means, "get_flattened_data") else means.getdata()
    for r, g, b, a in pixels:
        v = 1 << 6                       # mode 6
        v |= (r >> 1) << 7
        v |= (r >> 1) << 14
        v |= (g >> 1) << 21
        v |= (g >> 1) << 28
        v |= (b >> 1) << 35
        v |= (b >> 1) << 42
        v |= (a >> 1) << 49
        v |= (a >> 1) << 56
        v |= 1 << 63                     # p-bits: endpoint low bits 1
        v |= 1 << 64
        out += v.to_bytes(16, "little")
    return bytes(out)


def write_dds_bc7(path, img):
    w, h = img.size
    data = bc7_flat_blocks(img)
    header = struct.pack("<4s7I44x", b"DDS ", 124, 0x81007, h, w, len(data), 0, 1)
    header += struct.pack("<2I4s5I", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    header += struct.pack("<4I4x", 0x1000, 0, 0, 0)
    header += struct.pack("<5I", 98, 3, 0, 1, 0)
    assert len(header) == 148
    with open(path, "wb") as f:
        f.write(header)
        f.write(data)


def main():
    out = sys.argv[1]
    icon = scene(512, 512, 64, 30, 120).convert("RGBA")
    icon.save(f"{out}/icon0.png", optimize=True)
    bg = scene(3840, 2160, 220, 96, 640)
    write_dds_bc7(f"{out}/pic0.dds", bg)
    write_dds_bc7(f"{out}/pic1.dds", bg)
    print(f"{out}: icon0.png, pic0.dds, pic1.dds")


if __name__ == "__main__":
    main()
