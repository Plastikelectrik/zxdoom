#!/usr/bin/env python3
"""Generate the ZX DOOM loading / title screen as a native Spectrum .SCR (6912 bytes).

Original artwork: beveled metal "ZX DOOM" lettering (not the DOOM logo), credits
and a static frame of the fire effect the menu animates.

Usage: python3 tools/title.py build/title.scr [preview.png]
"""
import random
import sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from font import glyph  # noqa: E402

FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
MONO = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf'
SPECCY = [(0, 0, 0), (0, 0, 215), (215, 0, 0), (215, 0, 215), (0, 215, 0), (0, 215, 215), (215, 215, 0), (215, 215, 215),
          (0, 0, 0), (0, 0, 255), (255, 0, 0), (255, 0, 255), (0, 255, 0), (0, 255, 255), (255, 255, 0), (255, 255, 255)]
FIRE_TOP = 9          # first character row of the fire area (must match main.c)
# heat level -> (colour, bright)
FIRE_PAL = [(0, 0), (2, 0), (2, 1), (6, 0), (6, 1), (7, 1)]


def logo_bitmap(text, W, H, size=200, squash=1.0, thick=0):
    """Chunky beveled metal letters, W x H px, returns (ink mask, shade map)."""
    big = Image.new('L', (W * 4, H * 4), 0)
    f = ImageFont.truetype(FONT, size)
    d = ImageDraw.Draw(big)
    bbox = d.textbbox((0, 0), text, font=f)
    tw = bbox[2] - bbox[0]
    th = bbox[3] - bbox[1]
    tmp = Image.new('L', (tw + 40, th + 40), 0)
    ImageDraw.Draw(tmp).text((20 - bbox[0], 20 - bbox[1]), text, font=f, fill=255)
    tw4 = int((W * 4 - 16) * squash)
    tmp = tmp.resize((tw4, H * 4 - 8), Image.LANCZOS)
    big.paste(tmp, ((W * 4 - tw4) // 2, 4))
    if thick:
        big = big.filter(ImageFilter.MaxFilter(thick))
    blur = big.filter(ImageFilter.GaussianBlur(max(3, H // 6)))
    small = big.resize((W, H), Image.LANCZOS)
    bl = blur.resize((W, H), Image.LANCZOS)
    mask = [[small.getpixel((x, y)) > 110 for x in range(W)] for y in range(H)]
    shade = [[0] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            if not mask[y][x]:
                continue
            a = bl.getpixel((max(0, x - 1), max(0, y - 1)))
            b = bl.getpixel((min(W - 1, x + 1), min(H - 1, y + 1)))
            g = (a - b) / 255.0                       # >0 on top-left edges
            base = 0.7 + 0.3 * (1 - y / H)              # brighter at the top
            stripe = 0.12 if (y // 3) % 2 else 0         # brushed metal bands
            shade[y][x] = max(0.0, min(1.0, base + g * 2.2 - stripe))
    return mask, shade


BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def build():
    pix = [[0] * 256 for _ in range(192)]
    attr = [[0x00] * 32 for _ in range(24)]

    # --- small "ZX" (rows 0-1) above a big "DOOM" (rows 2-7)
    def stamp(mask, shade, x0, y0):
        for y in range(len(mask)):
            for x in range(len(mask[0])):
                if mask[y][x] and shade[y][x] * 16 > BAYER[y & 3][x & 3] + 0.5:
                    pix[y0 + y][x0 + x] = 1
    zm, zs = logo_bitmap('ZX', 72, 16, thick=9)
    stamp(zm, zs, 92, 0)
    dm, ds = logo_bitmap('DOOM', 240, 48)
    stamp(dm, ds, 8, 16)
    for c in range(32):
        attr[0][c] = 0x45
        attr[1][c] = 0x05
    rowcol = [0x47, 0x46, 0x46, 0x06, 0x42, 0x02]
    for r in range(6):
        for c in range(32):
            attr[2 + r][c] = rowcol[r]

    def text(col, row, s, a):
        for i, ch in enumerate(s):
            g = glyph(ch)
            for y in range(8):
                for x in range(8):
                    pix[row * 8 + y][(col + i) * 8 + x] = 1 if g[y] & (0x80 >> x) else 0
            attr[row][col + i] = a

    text(28, 0, 'V1.0', 0x45)
    text(1, 8, 'PORTED BY PLASTIKELECTRIK 2026', 0x46)

    # --- static frame of the fire (rows FIRE_TOP..23), two heat cells per char cell
    random.seed(666)
    FH = (24 - FIRE_TOP) * 2
    heat = [[0] * 32 for _ in range(FH)]
    for x in range(32):
        heat[FH - 1][x] = 5
    for _ in range(60):
        for y in range(FH - 1):
            for x in range(32):
                src = heat[y + 1][x]
                r = random.randint(0, 3)
                nx = min(31, max(0, x - (r & 1) + (r >> 1)))
                heat[y][nx] = max(0, src - (random.random() < 0.38))
    for r in range(FIRE_TOP, 24):
        for c in range(32):
            top = heat[(r - FIRE_TOP) * 2][c]
            bot = heat[(r - FIRE_TOP) * 2 + 1][c]
            ti, tb = FIRE_PAL[top]
            pi, pb = FIRE_PAL[bot]
            attr[r][c] = (pi << 3) | ti | (0x40 if (tb or pb) else 0)
            for y in range(4):
                for x in range(8):
                    pix[r * 8 + y][c * 8 + x] = 1
    # "loading" plate in the middle of the fire (menu replaces it)
    for r in range(13, 16):
        for c in range(9, 23):
            attr[r][c] = 0x00
            for y in range(8):
                for x in range(8):
                    pix[r * 8 + y][c * 8 + x] = 0
    text(11, 14, 'LOADING...', 0x47)
    return pix, attr


def to_scr(pix, attr):
    out = bytearray(6912)
    for y in range(192):
        a = ((y & 0xC0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2)
        for bx in range(32):
            v = 0
            for b in range(8):
                v |= pix[y][bx * 8 + b] << (7 - b)
            out[a + bx] = v
    for r in range(24):
        for c in range(32):
            out[6144 + r * 32 + c] = attr[r][c]
    return out


def preview(scr, path):
    im = Image.new('RGB', (256, 192))
    for y in range(192):
        a = ((y & 0xC0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2)
        for x in range(256):
            at = scr[6144 + (y // 8) * 32 + x // 8]
            br = 8 if at & 0x40 else 0
            on = scr[a + x // 8] & (0x80 >> (x & 7))
            im.putpixel((x, y), SPECCY[(at & 7 if on else (at >> 3) & 7) + br])
    im.resize((768, 576), Image.NEAREST).save(path)


if __name__ == '__main__':
    p, a = build()
    scr = to_scr(p, a)
    open(sys.argv[1], 'wb').write(scr)
    if len(sys.argv) > 2:
        preview(scr, sys.argv[2])
