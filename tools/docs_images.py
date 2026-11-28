#!/usr/bin/env python3
"""Generate the concept figures used in README.md (docs/img/*.png).

Usage: python3 tools/docs_images.py src/assets.h build/shots docs/img
"""
import math
import os
import re
import shutil
import sys
from PIL import Image, ImageDraw, ImageFont

SPECCY = [(0, 0, 0), (0, 0, 215), (215, 0, 0), (215, 0, 215), (0, 215, 0), (0, 215, 215), (215, 215, 0), (215, 215, 215),
          (0, 0, 0), (0, 0, 255), (255, 0, 0), (255, 0, 255), (0, 255, 0), (0, 255, 255), (255, 255, 0), (255, 255, 255)]
BG = (18, 18, 22)
FG = (235, 235, 235)
MUTED = (150, 150, 160)
ACC = (255, 200, 0)
RED = (225, 40, 30)
F = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
FM = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'


def font(sz, mono=False):
    return ImageFont.truetype(FM if mono else F, sz)


def arr(src, name):
    m = re.search(r'%s\[\d+\] = \{([^}]*)\}' % name, src)
    return [int(v) for v in m.group(1).replace('\n', '').split(',') if v.strip()]


def title(d, text, w):
    d.text((w // 2, 28), text, font=font(30), fill=FG, anchor='mm')


def pipeline(out):
    W, H = 1400, 420
    im = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(im)
    title(d, 'From Freedoom to a Spectrum tape', W)
    boxes = [
        ('freedoom1.wad', 'E1M1 map, textures,\nsprites, HUD faces', (60, 60, 60)),
        ('tools/convert.py', 'rasterise map 64x64\n4-shade textures\n1-bit weapons + mask', (90, 60, 20)),
        ('src/assets.h', 'C arrays: map, tex,\nsprites, trig tables,\ncompressed title', (30, 70, 90)),
        ('z88dk  zcc +zx', 'C engine + Z80 asm\nraycaster, IM2 timer\nAY / beeper sound', (90, 25, 25)),
        ('TAP / TZX / Z80', 'BASIC loader\nloading screen\n32 KB code at 0x6000', (40, 90, 40)),
    ]
    bw, gap = 230, 42
    x = (W - (len(boxes) * bw + (len(boxes) - 1) * gap)) // 2
    for i, (head, body, col) in enumerate(boxes):
        d.rounded_rectangle((x, 110, x + bw, 330), 18, fill=col, outline=(200, 200, 200), width=2)
        d.text((x + bw // 2, 145), head, font=font(21), fill=ACC, anchor='mm')
        d.multiline_text((x + bw // 2, 245), body, font=font(18, True), fill=FG, anchor='mm', align='center', spacing=8)
        if i < len(boxes) - 1:
            ax = x + bw + 6
            d.line((ax, 220, ax + gap - 12, 220), fill=ACC, width=5)
            d.polygon([(ax + gap - 6, 220), (ax + gap - 18, 211), (ax + gap - 18, 229)], fill=ACC)
        x += bw + gap
    d.text((W // 2, 380), 'tools/title.py draws the original title screen; tools/emu.py runs headless tests',
           font=font(18), fill=MUTED, anchor='mm')
    im.save(out)


def mapimg(src, out):
    g = arr(src, 'map_grid')
    ink = arr(src, 'tex_ink')
    mons = arr(src, 'monster_start')
    sx = int(re.search(r'#define START_X (\d+)', src).group(1))
    sy = int(re.search(r'#define START_Y (\d+)', src).group(1))
    S = 12
    W, H = 64 * S + 360, 56 * S + 90
    im = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(im)
    d.text((W // 2, 30), 'E1M1 rasterised to a 64 x 56 tile grid (1 tile = 64 Doom units)', font=font(24), fill=FG, anchor='mm')
    ox, oy = 20, 60
    for y in range(56):
        for x in range(64):
            t = g[y * 64 + x]
            if t == 0:
                c = (40, 34, 30)
            elif t == 5:
                c = SPECCY[12]
            else:
                c = SPECCY[ink[t - 1]]
                # only draw walls that touch the floor; hide solid rock
                near = any(0 <= x + dx < 64 and 0 <= y + dy < 56 and g[(y + dy) * 64 + x + dx] == 0
                           for dx in (-1, 0, 1) for dy in (-1, 0, 1))
                if not near:
                    c = (12, 12, 14)
            d.rectangle((ox + x * S, oy + y * S, ox + x * S + S - 1, oy + y * S + S - 1), fill=c)
    for i in range(0, len(mons), 2):
        cx, cy = ox + mons[i] * S // 256, oy + mons[i + 1] * S // 256
        d.ellipse((cx - 4, cy - 4, cx + 4, cy + 4), fill=(80, 255, 80), outline=(0, 0, 0))
    cx, cy = ox + sx * S // 256, oy + sy * S // 256
    d.ellipse((cx - 7, cy - 7, cx + 7, cy + 7), fill=ACC, outline=(0, 0, 0), width=2)
    d.line((cx, cy, cx + 18, cy), fill=ACC, width=3)
    lx = ox + 64 * S + 30
    items = [((40, 34, 30), 'floor (walkable)'), (SPECCY[ink[0]], 'wall: MC17'), (SPECCY[ink[1]], 'wall: BASE2'),
             (SPECCY[ink[2]], 'wall: STEPTOP'), (SPECCY[ink[3]], 'wall: DOORSTOP'), (SPECCY[12], 'exit switch'),
             ((80, 255, 80), 'zombie (29)'), (ACC, 'player start')]
    for i, (c, t) in enumerate(items):
        y = oy + 20 + i * 42
        d.rectangle((lx, y, lx + 26, y + 26), fill=c, outline=(200, 200, 200))
        d.text((lx + 40, y + 13), t, font=font(19), fill=FG, anchor='lm')
    d.multiline_text((lx, oy + 380), 'Sectors are flood-filled\nfrom the player start;\nclosed doors become\nopen floor.',
                     font=font(17), fill=MUTED, spacing=6)
    im.save(out)


def assets(src, out):
    tex = arr(src, 'wall_tex')
    ink = arr(src, 'tex_ink')
    spr = arr(src, 'zombie_spr')
    faces = arr(src, 'faces')
    W, H = 1400, 640
    im = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(im)
    title(d, 'Converted assets (from Freedoom, BSD licence)', W)
    nib = [[0, 0], [8, 2], [10, 5], [15, 15]]

    def dither(shade, x, y):
        return (nib[shade][y & 1] >> (3 - (x & 3))) & 1

    # textures 16x16 texels, each texel = 4x1 Spectrum pixels; scale 3
    d.text((60, 80), 'Wall textures  16 x 16 texels, 4 shades, dithered', font=font(20), fill=ACC)
    names = ['MC17', 'BASE2', 'STEPTOP', 'DOORSTOP', 'EXIT']
    for k in range(5):
        x0, y0 = 60 + k * 255, 120
        col = SPECCY[(4 if k == 4 else ink[k]) + 8]
        for tx in range(16):
            for ty in range(16):
                sh = tex[k * 256 + tx * 16 + ty]
                for py in range(4):          # each texel 4 px wide x 4 px tall here
                    for px in range(4):
                        on = dither(sh, px, ty * 4 + py)
                        d.rectangle((x0 + (tx * 4 + px) * 3, y0 + (ty * 4 + py) * 3,
                                     x0 + (tx * 4 + px) * 3 + 2, y0 + (ty * 4 + py) * 3 + 2), fill=col if on else (0, 0, 0))
        d.text((x0 + 96, y0 + 205), names[k], font=font(17), fill=FG, anchor='mm')
    # zombie frames 16 cols x 32 rows
    d.text((60, 360), 'Zombie frames  16 x 32, transparency', font=font(20), fill=ACC)
    labels = ['walk', 'attack', 'pain', 'dead']
    for f in range(4):
        x0, y0 = 60 + f * 130, 395
        for tx in range(16):
            for ty in range(32):
                v = spr[f * 512 + tx * 32 + ty]
                if v == 0:
                    continue
                for px in range(4):
                    for py in range(2):
                        on = dither(v - 1, px, ty * 2 + py)
                        c = SPECCY[12] if f < 3 else SPECCY[2]
                        d.rectangle((x0 + (tx * 4 + px) * 1.6, y0 + (ty * 2 + py) * 2.6,
                                     x0 + (tx * 4 + px) * 1.6 + 1, y0 + (ty * 2 + py) * 2.6 + 2), fill=c if on else (0, 0, 0))
        d.text((x0 + 52, y0 + 185), labels[f], font=font(17), fill=FG, anchor='mm')
    # weapons
    d.text((620, 360), 'Weapons  64 x 40, 1-bit + mask', font=font(20), fill=ACC)
    for w in range(2):
        p = arr(src, 'gun%d_pix' % w)
        m = arr(src, 'gun%d_msk' % w)
        x0, y0 = 620 + w * 230, 400
        for y in range(40):
            for bx in range(8):
                for b in range(8):
                    if m[y * 8 + bx] & (0x80 >> b):
                        on = p[y * 8 + bx] & (0x80 >> b)
                        d.rectangle((x0 + (bx * 8 + b) * 3, y0 + y * 3, x0 + (bx * 8 + b) * 3 + 2, y0 + y * 3 + 2),
                                    fill=FG if on else (0, 0, 0))
        d.text((x0 + 96, y0 + 140), ['pistol', 'shotgun'][w], font=font(17), fill=FG, anchor='mm')
    # faces
    d.text((1100, 360), 'HUD faces 24 x 24', font=font(20), fill=ACC)
    for k in range(4):
        x0, y0 = 1100 + (k % 2) * 110, 400 + (k // 2) * 110
        for y in range(24):
            for bx in range(3):
                for b in range(8):
                    on = faces[k * 72 + y * 3 + bx] & (0x80 >> b)
                    d.rectangle((x0 + (bx * 8 + b) * 4, y0 + y * 4, x0 + (bx * 8 + b) * 4 + 3, y0 + y * 4 + 3),
                                fill=SPECCY[14] if on else (0, 0, 0))
    im.save(out)


def raycast(src, out):
    g = arr(src, 'map_grid')
    sx = int(re.search(r'#define START_X (\d+)', src).group(1)) / 256
    sy = int(re.search(r'#define START_Y (\d+)', src).group(1)) / 256
    ink = arr(src, 'tex_ink')
    W, H = 1400, 620
    im = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(im)
    title(d, 'How a frame is drawn: 64 rays, one per 4-pixel column', W)
    # left: top-down grid window around a view point
    vx, vy, ang = sx + 18, sy - 1.5, math.radians(-15)
    S = 22
    x0c, y0c = int(vx) - 14, int(vy) - 11
    ox, oy = 40, 70
    for y in range(22):
        for x in range(28):
            gx, gy = x0c + x, y0c + y
            t = g[gy * 64 + gx] if 0 <= gx < 64 and 0 <= gy < 56 else 1
            c = (40, 34, 30) if t == 0 else (SPECCY[12] if t == 5 else SPECCY[ink[t - 1]])
            d.rectangle((ox + x * S, oy + y * S, ox + x * S + S - 2, oy + y * S + S - 2), fill=c)
    px, py = ox + (vx - x0c) * S, oy + (vy - y0c) * S
    hits = []
    for c in range(64):
        a = ang + math.atan((c - 31.5) / 32 * math.tan(math.radians(30)))
        dx, dy = math.cos(a), math.sin(a)
        t = 0
        while t < 40:
            t += 0.02
            gx, gy = vx + dx * t, vy + dy * t
            if g[int(gy) * 64 + int(gx)]:
                break
        hits.append((t * math.cos(a - ang), g[int(gy) * 64 + int(gx)]))
        if c % 3 == 0:
            d.line((px, py, px + dx * t * S, py + dy * t * S), fill=ACC if c != 33 else RED, width=1)
    d.ellipse((px - 7, py - 7, px + 7, py + 7), fill=FG, outline=(0, 0, 0), width=2)
    d.text((ox, oy + 22 * S + 10), 'DDA through the 64x64 grid (self-modifying Z80 loop)', font=font(17), fill=MUTED)
    # right: resulting columns
    rx, ry, cw = 720, 110, 10
    d.rectangle((rx - 2, ry - 2, rx + 64 * cw + 2, ry + 256 + 2), outline=(120, 120, 120))
    d.rectangle((rx, ry + 128, rx + 64 * cw, ry + 256), fill=(70, 10, 10))
    for c, (dist, t) in enumerate(hits):
        h = min(256, 2.0 * 65535 / 256 / max(dist, 0.16) / 2)
        col = SPECCY[12] if t == 5 else SPECCY[ink[t - 1] + (8 if dist < 2.5 else 0)]
        d.rectangle((rx + c * cw, ry + 128 - h / 2, rx + c * cw + cw - 2, ry + 128 + h / 2), fill=col)
    d.text((rx + 320, ry + 285), 'height = 65535 / distance  (table lookup)', font=font(18), fill=FG, anchor='mm')
    notes = ['1  cast ray, find wall + texture column', '2  draw 4-px textured column (asm, dither)',
             '3  colour 8x8 cells by nearest wall', '4  draw zombies with depth test, weapon, HUD']
    for i, n in enumerate(notes):
        d.text((rx, ry + 320 + i * 34), n, font=font(19), fill=ACC if i == 0 else FG)
    im.save(out)


def memory(out):
    W, H = 1400, 300
    im = Image.new('RGB', (W, H), BG)
    d = ImageDraw.Draw(im)
    title(d, 'Memory map (48K / 128K bank 0)', W)
    regions = [(0x4000, 0x5B00, 'screen', (60, 60, 140)), (0x5B00, 0x6000, 'height\ntable', (120, 80, 30)),
               (0x6000, 0xDD10, 'code + data (31.5 KB)', (150, 30, 30)), (0xDD10, 0xE000, 'free', (40, 40, 40)),
               (0xE000, 0xF000, 'back\nbuffer', (30, 110, 60)), (0xF000, 0xFA00, 'tables\nfire', (30, 90, 110)),
               (0xFA00, 0xFDF0, 'stack', (90, 90, 90)), (0xFDF0, 0x10000, 'IM2', (110, 30, 110))]
    x0, x1 = 40, W - 40
    for a, b, name, col in regions:
        xa = x0 + (a - 0x4000) * (x1 - x0) / 0xC000
        xb = x0 + (b - 0x4000) * (x1 - x0) / 0xC000
        d.rectangle((xa, 90, xb - 2, 200), fill=col)
        d.multiline_text(((xa + xb) / 2, 145), name, font=font(16), fill=FG, anchor='mm', align='center')
        d.text((xa, 215), '%04X' % a, font=font(15, True), fill=MUTED)
    im.save(out)


def main():
    src = open(sys.argv[1]).read()
    shots, out = sys.argv[2], sys.argv[3]
    os.makedirs(out, exist_ok=True)
    pipeline(os.path.join(out, 'pipeline.png'))
    mapimg(src, os.path.join(out, 'map.png'))
    assets(src, os.path.join(out, 'assets.png'))
    raycast(src, os.path.join(out, 'raycast.png'))
    memory(os.path.join(out, 'memory.png'))
    for a, b in (('01_menu', 'menu'), ('03_walk', 'gameplay1'), ('05_fire', 'gameplay2'), ('06_shotgun', 'gameplay3')):
        p = os.path.join(shots, a + '.png')
        if os.path.exists(p):
            shutil.copy(p, os.path.join(out, b + '.png'))


if __name__ == '__main__':
    main()
