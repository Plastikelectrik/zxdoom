#!/usr/bin/env python3
"""Make TZX and Z80 versions of ZX DOOM.

  tzx: wraps every TAP block as a TZX "standard speed data" block (ID 0x10)
  z80: version 1 48K snapshot, uncompressed, started at the program entry
       with the loading screen already in video memory

Usage: python3 tools/mkformats.py zxdoom.tap zxdoom.bin title.scr ORG out.tzx out.z80
"""
import struct
import sys


def tap_blocks(data):
    i = 0
    while i + 2 <= len(data):
        n = struct.unpack_from('<H', data, i)[0]
        yield data[i + 2:i + 2 + n]
        i += 2 + n


def make_tzx(tap, path):
    out = bytearray(b'ZXTape!\x1a\x01\x14')
    # text description block (0x30)
    desc = b'ZX DOOM v1.0 - ported by Plastikelectrik 2026'
    out += bytes([0x30, len(desc)]) + desc
    for blk in tap_blocks(tap):
        out += bytes([0x10]) + struct.pack('<HH', 1000, len(blk)) + blk
    open(path, 'wb').write(out)


def make_z80(binary, scr, org, path):
    mem = bytearray(49152)                      # 0x4000-0xFFFF
    mem[0:6912] = scr
    mem[org - 0x4000:org - 0x4000 + len(binary)] = binary
    hdr = bytearray(30)
    # A F C B L H, PC, SP, I, R, flags, E D, BC' DE' HL', A' F', IY, IX, IFF1, IFF2, mode
    struct.pack_into('<BBHH', hdr, 0, 0, 0, 0, 0)
    struct.pack_into('<H', hdr, 6, org)         # PC
    struct.pack_into('<H', hdr, 8, 0xFDF0)      # SP
    hdr[10] = 0x3F                              # I
    hdr[11] = 0
    hdr[12] = (0 << 1) | 0                      # border black, not compressed
    struct.pack_into('<H', hdr, 23, 0x5C3A)     # IY as the ROM expects
    hdr[27] = 0                                 # interrupts disabled (the game sets IM2)
    hdr[28] = 0
    hdr[29] = 1                                 # IM 1
    open(path, 'wb').write(bytes(hdr) + bytes(mem))


if __name__ == '__main__':
    tap = open(sys.argv[1], 'rb').read()
    binary = open(sys.argv[2], 'rb').read()
    scr = open(sys.argv[3], 'rb').read()
    org = int(sys.argv[4], 0)
    make_tzx(tap, sys.argv[5])
    make_z80(binary, scr, org, sys.argv[6])
    print('wrote', sys.argv[5], sys.argv[6])
