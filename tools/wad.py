"""Minimal WAD reader (Doom format) for the ZX Spectrum port converter."""
import struct

class Wad:
    def __init__(self, path):
        self.data = open(path, 'rb').read()
        ident, n, off = struct.unpack_from('<4sii', self.data, 0)
        self.lumps = []
        for i in range(n):
            lo, sz, name = struct.unpack_from('<ii8s', self.data, off + 16 * i)
            self.lumps.append((name.rstrip(b'\0').decode('ascii', 'replace'), lo, sz))

    def index(self, name, start=0):
        for i in range(start, len(self.lumps)):
            if self.lumps[i][0] == name:
                return i
        raise KeyError(name)

    def lump(self, name_or_idx):
        i = self.index(name_or_idx) if isinstance(name_or_idx, str) else name_or_idx
        _, lo, sz = self.lumps[i]
        return self.data[lo:lo + sz]

    def map(self, name):
        i = self.index(name)
        m = {}
        for j in range(i + 1, i + 11):
            m[self.lumps[j][0]] = self.lump(j)
        return {
            'things': [struct.unpack_from('<hhhhh', m['THINGS'], k) for k in range(0, len(m['THINGS']), 10)],
            'lines': [struct.unpack_from('<hhhhhhh', m['LINEDEFS'], k) for k in range(0, len(m['LINEDEFS']), 14)],
            'sides': [(*struct.unpack_from('<hh', m['SIDEDEFS'], k),
                       *(m['SIDEDEFS'][k + o:k + o + 8].rstrip(b'\0').decode().upper() for o in (4, 12, 20)),
                       struct.unpack_from('<h', m['SIDEDEFS'], k + 28)[0])
                      for k in range(0, len(m['SIDEDEFS']), 30)],
            'verts': [struct.unpack_from('<hh', m['VERTEXES'], k) for k in range(0, len(m['VERTEXES']), 4)],
            'segs': [struct.unpack_from('<hhhhhh', m['SEGS'], k) for k in range(0, len(m['SEGS']), 12)],
            'ssectors': [struct.unpack_from('<hh', m['SSECTORS'], k) for k in range(0, len(m['SSECTORS']), 4)],
            'nodes': [struct.unpack_from('<hhhh8h2H', m['NODES'], k) for k in range(0, len(m['NODES']), 28)],
            'sectors': [(*struct.unpack_from('<hh', m['SECTORS'], k),
                         m['SECTORS'][k + 4:k + 12].rstrip(b'\0').decode().upper(),
                         m['SECTORS'][k + 12:k + 20].rstrip(b'\0').decode().upper(),
                         *struct.unpack_from('<hhh', m['SECTORS'], k + 20))
                        for k in range(0, len(m['SECTORS']), 26)],
        }

    def palette(self):
        p = self.lump('PLAYPAL')[:768]
        return [tuple(p[i * 3:i * 3 + 3]) for i in range(256)]

    def patch(self, data):
        """Decode a Doom picture -> (w, h, pixels) with None = transparent."""
        w, h, lx, ty = struct.unpack_from('<hhhh', data, 0)
        px = [[None] * w for _ in range(h)]
        for x in range(w):
            p = struct.unpack_from('<I', data, 8 + 4 * x)[0]
            while data[p] != 255:
                top, n = data[p], data[p + 1]
                for k in range(n):
                    if 0 <= top + k < h:
                        px[top + k][x] = data[p + 3 + k]
                p += n + 4
        return w, h, px, lx, ty

    def texture(self, name):
        """Compose a wall texture from TEXTURE1 + PNAMES."""
        pn = self.lump('PNAMES')
        pnames = [pn[4 + 8 * i:12 + 8 * i].rstrip(b'\0').decode().upper() for i in range(struct.unpack_from('<i', pn)[0])]
        for tl in ('TEXTURE1', 'TEXTURE2'):
            try:
                t = self.lump(tl)
            except KeyError:
                continue
            n = struct.unpack_from('<i', t)[0]
            for i in range(n):
                o = struct.unpack_from('<i', t, 4 + 4 * i)[0]
                tn = t[o:o + 8].rstrip(b'\0').decode().upper()
                if tn != name:
                    continue
                w, h, np_ = struct.unpack_from('<hh', t, o + 12)[0], struct.unpack_from('<h', t, o + 14)[0], struct.unpack_from('<h', t, o + 20)[0]
                img = [[0] * w for _ in range(h)]
                for k in range(np_):
                    ox, oy, pi = struct.unpack_from('<hhh', t, o + 22 + 10 * k)
                    pw, ph, ppx, _, _ = self.patch(self.lump(self.find_patch(pnames[pi])))
                    for y in range(ph):
                        for x in range(pw):
                            v = ppx[y][x]
                            if v is not None and 0 <= x + ox < w and 0 <= y + oy < h:
                                img[y + oy][x + ox] = v
                return w, h, img
        raise KeyError(name)

    def find_patch(self, name):
        for i in range(len(self.lumps) - 1, -1, -1):
            if self.lumps[i][0].upper() == name:
                return i
        raise KeyError(name)
