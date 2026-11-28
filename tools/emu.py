#!/usr/bin/env python3
"""Tiny headless ZX Spectrum harness for testing ZX DOOM.

Loads the raw binary at its origin, runs it with 50 Hz interrupts, feeds a
scripted keyboard and saves screenshots. Not a full Spectrum emulator: no ROM,
no contention, no tape - just enough to exercise the game code.

Usage: python3 tools/emu.py build/zxdoom.bin build/zxdoom.map script.txt outdir
Script lines:  <frames> [KEY ...]   (hold keys for N frames)
               shot NAME            (save NAME.png)
               fps                  (print measured game frames per second)
"""
import re
import sys
import z80
from PIL import Image

T_FRAME = 69888
SPECCY = [(0, 0, 0), (0, 0, 215), (215, 0, 0), (215, 0, 215), (0, 215, 0), (0, 215, 215), (215, 215, 0), (215, 215, 215),
          (0, 0, 0), (0, 0, 255), (255, 0, 0), (255, 0, 255), (0, 255, 0), (0, 255, 255), (255, 255, 0), (255, 255, 255)]
KEYMAP = {}
_rows = [['CAPS', 'Z', 'X', 'C', 'V'], ['A', 'S', 'D', 'F', 'G'], ['Q', 'W', 'E', 'R', 'T'], ['1', '2', '3', '4', '5'],
         ['0', '9', '8', '7', '6'], ['P', 'O', 'I', 'U', 'Y'], ['ENTER', 'L', 'K', 'J', 'H'], ['SPACE', 'SYM', 'M', 'N', 'B']]
for r, names in enumerate(_rows):
    for b, n in enumerate(names):
        KEYMAP[n] = (r, b)


class Speccy:
    def __init__(self, binpath, mappath):
        self.m = z80.Z80Machine()
        syms = {}
        for line in open(mappath):
            mm = re.match(r'(\S+)\s+= \$([0-9A-F]+)', line)
            if mm:
                syms[mm.group(1)] = int(mm.group(2), 16)
        self.syms = syms
        org = syms.get('__head', 0x6000)
        data = open(binpath, 'rb').read()
        self.m.set_memory_block(0, bytes([0xFF]) * 0x4000)
        self.m.set_memory_block(org, data)
        self.m.pc = org
        self.m.sp = 0x5FF0
        self.pressed = set()
        self.m.set_input_callback(self.on_in)
        self.m.set_output_callback(self.on_out)
        self.m.set_get_int_vector_callback(lambda: 0xFF)
        self.border = 0
        self.frames = 0

    def on_in(self, port):
        if (port & 1) == 0:
            v = 0xFF
            hi = port >> 8
            for (r, b) in self.pressed:
                if not hi & (1 << r):
                    v &= ~(1 << b)
            return v & 0xFF
        return 0xFF

    def on_out(self, port, value):
        if (port & 1) == 0:
            self.border = value & 7

    def frame(self):
        self.m.ticks_to_stop = T_FRAME
        while True:
            ev = self.m.run()
            if ev & self.m._TICKS_LIMIT_HIT:
                break
        self.m.on_handle_active_int()
        self.frames += 1

    def profile(self, func, n, keys):
        addr = self.syms['_' + func]
        self.pressed = keys
        self.m.set_breakpoint(addr)
        total, hits, last, since = 0, 0, None, 0
        start_frames = self.frames
        while hits <= n and self.frames - start_frames < 3000:
            self.m.ticks_to_stop = T_FRAME - since
            ev = self.m.run()
            used = (T_FRAME - since) - self.m.ticks_to_stop
            since += used
            total += used
            if ev & self.m._BREAKPOINT_HIT:
                if last is not None:
                    hits += 1
                else:
                    hits = 1
                    total = 0
                last = total
                self.m.step_over_breakpoint()
            if since >= T_FRAME:
                since = 0
                self.m.on_handle_active_int()
                self.frames += 1
        self.m.clear_breakpoint(addr)
        per = total / max(1, hits - 1)
        return 'avg %d T between calls = %.1f fps' % (per, 3500000 / per)

    def word(self, name):
        a = self.syms['_' + name]
        return self.m.memory[a] | (self.m.memory[a + 1] << 8)

    def screenshot(self, path, scale=2):
        mem = self.m.memory
        im = Image.new('RGB', (256 + 32, 192 + 32), SPECCY[self.border])
        for y in range(192):
            a = 0x4000 | ((y & 0xC0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2)
            for x in range(256):
                at = mem[0x5800 + (y // 8) * 32 + x // 8]
                br = 8 if at & 0x40 else 0
                on = mem[a + x // 8] & (0x80 >> (x & 7))
                im.putpixel((x + 16, y + 16), SPECCY[(at & 7 if on else (at >> 3) & 7) + br])
        im.resize(((256 + 32) * scale, (192 + 32) * scale), Image.NEAREST).save(path)


def main():
    s = Speccy(sys.argv[1], sys.argv[2])
    out = sys.argv[4]
    for line in open(sys.argv[3]):
        parts = line.split()
        if not parts or parts[0].startswith('#'):
            continue
        if parts[0] == 'shot':
            s.screenshot(f'{out}/{parts[1]}.png')
        elif parts[0] == 'prof':
            # prof FUNC N : average T-states between N successive calls of FUNC
            print(parts[1], s.profile(parts[1], int(parts[2]), {KEYMAP[k] for k in parts[3:]}))
        else:
            n = int(parts[0])
            s.pressed = {KEYMAP[k] for k in parts[1:]}
            for _ in range(n):
                s.frame()
    print('done, pc=%04X frames=%d' % (s.m.pc, s.frames))


if __name__ == '__main__':
    main()


def breakdown(s, funcs, frames=3):
    """Print T-states spent from each function entry to the next in the list."""
    addrs = [s.syms['_' + f] for f in funcs]
    for a in addrs:
        s.m.set_breakpoint(a)
    total = {f: 0 for f in funcs}
    t = 0
    since = 0
    last = None
    seen = 0
    while seen < frames * len(funcs):
        s.m.ticks_to_stop = T_FRAME - since
        ev = s.m.run()
        used = (T_FRAME - since) - s.m.ticks_to_stop
        since += used
        t += used
        if ev & s.m._BREAKPOINT_HIT:
            f = funcs[addrs.index(s.m.pc)]
            if last is not None:
                total[last] += t
            t = 0
            last = f
            seen += 1
            s.m.step_over_breakpoint()
        if since >= T_FRAME:
            since = 0
            s.m.on_handle_active_int()
    for a in addrs:
        s.m.clear_breakpoint(a)
    for f in funcs:
        print('%-16s %8d T' % (f, total[f] // frames))
