#!/usr/bin/env python3
"""ZX DOOM asset converter.

Reads freedoom1.wad and writes src/assets.h with:
  * the E1M1 map rasterised to a 64x64 tile grid
  * 5 wall textures (16x16, 4 shades, column-major)
  * zombieman sprites (16x32, 4 shades + transparency, column-major)
  * pistol / muzzle-flash overlay (1-bit hi-res with mask)
  * status-bar faces (24x24 1-bit)
  * an 8x8 font

Usage: python3 tools/convert.py path/to/freedoom1.wad src/assets.h
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw, ImageFont  # noqa: E402
from wad import Wad  # noqa: E402
from mapconv import convert as convert_map  # noqa: E402
from font import font_bytes  # noqa: E402

BAYER4 = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def lum(rgb):
    r, g, b = rgb
    return 0.299 * r + 0.587 * g + 0.114 * b


def to_image(w, h, px, pal):
    """Paletted pixel rows -> RGBA PIL image (None = transparent)."""
    im = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    for y in range(h):
        for x in range(w):
            v = px[y][x]
            if v is not None:
                im.putpixel((x, y), pal[v] + (255,))
    return im


def shades(im, tw, th, transparent=False):
    """Resize to tw x th and quantise to 4 contrast-stretched shades.
    Returns column-major list; with transparent=True values are 0=clear, 1..4=shade+1."""
    im = im.resize((tw, th), Image.BOX)
    vals = []
    for x in range(tw):
        for y in range(th):
            r, g, b, a = im.getpixel((x, y))
            vals.append(None if a < 128 else lum((r, g, b)))
    solid = sorted(v for v in vals if v is not None)
    lo = solid[len(solid) // 20]
    hi = solid[len(solid) * 19 // 20]
    out = []
    for v in vals:
        if v is None:
            out.append(0)
            continue
        s = int((v - lo) * 4 / max(1, hi - lo))
        s = max(0, min(3, s))
        out.append(s + 1 if transparent else s)
    return out


def bitmap(im, tw, th, gain=1.0):
    """Resize to tw x th and convert to 1-bit with a readable look: contrast stretch,
    3-level posterise (black / 50% checker / white) and a black outline at the
    silhouette edge. Returns (pixels, mask) row-major bytes."""
    im = im.resize((tw, th), Image.LANCZOS)
    a = [[im.getpixel((x, y))[3] >= 128 for x in range(tw)] for y in range(th)]
    lv = [[lum(im.getpixel((x, y))[:3]) for x in range(tw)] for y in range(th)]
    vals = sorted(lv[y][x] for y in range(th) for x in range(tw) if a[y][x])
    lo = vals[len(vals) // 10] if vals else 0
    hi = vals[len(vals) * 9 // 10] if vals else 255
    pix, msk = [], []
    for y in range(th):
        for bx in range(tw // 8):
            p = m = 0
            for b in range(8):
                x = bx * 8 + b
                if not a[y][x]:
                    continue
                m |= 0x80 >> b
                edge = any(not (0 <= x + dx < tw and 0 <= y + dy < th and a[y + dy][x + dx])
                           for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
                if edge:
                    continue                      # outline stays black
                v = min(1.0, max(0.0, (lv[y][x] - lo) / max(1, hi - lo) * gain))
                if v > 0.6 or (v > 0.3 and (x + y) & 1):
                    p |= 0x80 >> b
            pix.append(p)
            msk.append(m)
    return pix, msk


def font8():
    f = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf', 9)
    out = []
    for c in range(32, 96):
        im = Image.new('L', (8, 8), 0)
        ImageDraw.Draw(im).text((1, -1), chr(c), font=f, fill=255)
        for y in range(8):
            out.append(sum(0x80 >> x for x in range(8) if im.getpixel((x, y)) > 110))
    return out


def ink_for(im):
    """Pick a Spectrum ink colour (1..7) that best represents a texture's hue."""
    r = g = b = n = 0
    for (pr, pg, pb, pa) in im.convert('RGBA').resize((16, 16)).get_flattened_data():
        r += pr; g += pg; b += pb; n += 1
    r, g, b = r / n, g / n, b / n
    mx = max(r, g, b, 1)
    sat = (mx - min(r, g, b)) / mx
    if sat < 0.25:
        return 7 if mx > 70 else 5                       # grey -> white / cyan-ish steel
    best, bd = 7, 1e9
    for ink, (cr, cg, cb) in ((1, (0, 0, 1)), (2, (1, 0, 0)), (3, (1, 0, 1)), (4, (0, 1, 0)),
                              (5, (0, 1, 1)), (6, (1, 0.8, 0)), (7, (1, 1, 1))):
        d = (r / mx - cr) ** 2 + (g / mx - cg) ** 2 + (b / mx - cb) ** 2
        if d < bd:
            best, bd = ink, d
    return best


def carr(name, ctype, data, per_line=16):
    s = f'const {ctype} {name}[{len(data)}] = {{\n'
    for i in range(0, len(data), per_line):
        s += '  ' + ','.join(str(v) for v in data[i:i + per_line]) + ',\n'
    return s + '};\n'


def main(wadpath, outpath, title_zx0=None):
    w = Wad(wadpath)
    pal = w.palette()
    grid, start, monsters, texnames, (gw, gh) = convert_map(w.map('E1M1'))
    monsters = monsters[:32]

    out = ['/* Generated by tools/convert.py from Freedoom (BSD licence). Do not edit. */\n',
           '#ifndef ASSETS_H\n#define ASSETS_H\n\n']
    out.append(f'#define START_X {start[0]}u\n#define START_Y {start[1]}u\n')
    # Doom angles are counter-clockwise with y up; our grid has y down
    out.append(f'#define START_ANG {(-start[2] * 1024 // 360) % 1024}\n')
    out.append(f'#define NUM_MONSTERS {len(monsters)}\n\n')
    flat = [v for row in grid for v in row]
    out.append(carr('map_grid', 'unsigned char', flat, 64))
    out.append(carr('monster_start', 'unsigned int', [c for m in monsters for c in m]))

    # textures: 4 map textures + exit switch
    tex = []
    tex_ink = []
    for name in texnames + ['SW1GRAY']:
        tw, th, img = w.texture(name)
        im = to_image(tw, th, img, pal)
        side = min(tw, th, 64)
        im = im.crop((0, 0, side, side))
        tex += shades(im, 16, 16)
        tex_ink.append(4 if name == 'SW1GRAY' else ink_for(im))
    out.append(f'/* textures: {", ".join(texnames)}, SW1GRAY */\n')
    out.append(carr('wall_tex', 'unsigned char', tex))

    spr = []
    for name in ('POSSA1', 'POSSF1', 'POSSG1', 'POSSL0'):
        sw, sh, px, lx, ty = w.patch(w.lump(name))
        im = to_image(sw, sh, px, pal)
        # place on a common canvas: feet at bottom, centred on the sprite's x offset
        canvas = Image.new('RGBA', (64, 64), (0, 0, 0, 0))
        canvas.paste(im, (32 - lx, 64 - sh if name == 'POSSL0' else 60 - ty), im)
        canvas = canvas.crop((8, 0, 56, 64))     # 48x64 -> 16x32 (aspect 3:4 in 4px cols)
        spr += shades(canvas, 16, 32, transparent=True)
    out.append(carr('zombie_spr', 'unsigned char', spr))

    # weapons: pistol, shotgun. 64x40 1-bit + mask, muzzle flash 64x24
    for wi, (gname, fname, gain) in enumerate((('PISGA0', 'PISFA0', 1.4), ('SHTGA0', 'SHTFA0', 1.3))):
        for name, var, hgt in ((gname, 'gun', 40), (fname, 'flash', 24)):
            sw, sh, px, lx, ty = w.patch(w.lump(name))
            im = to_image(sw, sh, px, pal)
            im = im.resize((max(1, int(sw * 0.8)), max(1, int(sh * 0.66))), Image.LANCZOS)
            canvas = Image.new('RGBA', (64, hgt), (0, 0, 0, 0))
            canvas.paste(im, ((64 - im.width) // 2, 0 if var == 'gun' else hgt - im.height), im)
            p, m = bitmap(canvas, 64, hgt, gain)
            out.append(carr(f'{var}{wi}_pix', 'unsigned char', p))
            out.append(carr(f'{var}{wi}_msk', 'unsigned char', m))

    faces = []
    for name in ('STFST01', 'STFST21', 'STFST41', 'STFDEAD0'):
        sw, sh, px, lx, ty = w.patch(w.lump(name))
        im = to_image(sw, sh, px, pal)
        p, _ = bitmap(im, 24, 24, 1.0)
        faces += p
    out.append(carr('faces', 'unsigned char', faces))
    out.append(carr('font', 'unsigned char', font_bytes()))
    # trig tables, quarter wave (257 entries), 1024 angle units per turn, 8.8 fixed point
    sinq = [int(round(math.sin(i * 2 * math.pi / 1024) * 256)) for i in range(257)]
    invq = []
    for i in range(257):
        c = abs(math.cos(i * 2 * math.pi / 1024))
        invq.append(16384 if c < 1 / 64 else min(16384, int(round(256 / c))))
    half = math.tan(math.radians(30))
    cang = [int(round(math.atan((c - 31.5) / 32 * half) * 1024 / (2 * math.pi))) for c in range(64)]
    ccos = [min(255, int(round(math.cos(a * 2 * math.pi / 1024) * 256))) for a in cang]
    out.append(carr('sinq', 'int', sinq))
    out.append(carr('invq', 'unsigned int', invq))
    out.append(carr('colang', 'int', cang))
    out.append(carr('colcos', 'unsigned char', ccos))
    # keep wall colours distinct so areas are easy to tell apart
    used, pref = set(), [6, 7, 5, 2, 3, 1]
    for i in range(len(tex_ink) - 1):
        if tex_ink[i] in used:
            tex_ink[i] = next(c for c in pref if c not in used)
        used.add(tex_ink[i])
    out.append(carr('tex_ink', 'unsigned char', tex_ink))
    if title_zx0:
        out.append(carr('title_zx0', 'unsigned char', list(open(title_zx0, 'rb').read())))
    out.append('\n#endif\n')
    open(outpath, 'w').write(''.join(out))
    print(f'map {gw}x{gh}, {len(monsters)} monsters, textures {texnames} -> {outpath}')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
