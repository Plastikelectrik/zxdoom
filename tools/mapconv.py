"""Rasterise a Doom vector map into a 64x64 tile grid for the Spectrum raycaster."""
from collections import Counter, deque

CELL = 64          # Doom units per grid cell
GRID = 64
DOOR_SPECIALS = {1, 26, 27, 28, 31, 32, 33, 34, 117, 118, 63, 61, 103, 2, 62, 88, 23}
MONSTERS = {3004, 9, 3001, 3002, 58, 3006}
EXIT_SPECIALS = {11, 51, 52, 124}

def segx(p1, p2, q1, q2):
    def o(a, b, c):
        v = (b[0]-a[0])*(c[1]-a[1]) - (b[1]-a[1])*(c[0]-a[0])
        return (v > 0) - (v < 0)
    return o(p1, p2, q1) * o(p1, p2, q2) < 0 and o(q1, q2, p1) * o(q1, q2, p2) < 0

def convert(m, ntex=4):
    verts, lines, sides, sectors = m['verts'], m['lines'], m['sides'], m['sectors']
    xs = [v[0] for v in verts]; ys = [v[1] for v in verts]
    ox = min(xs) - CELL; oy = max(ys) + CELL      # grid row 0 = top (max y)
    W = (max(xs) - min(xs)) // CELL + 3
    H = (max(ys) - min(ys)) // CELL + 3
    assert W <= GRID and H <= GRID, (W, H)

    def centre(cx, cy):
        # small irrational-ish offset so centre lines never pass exactly through a vertex
        return (ox + cx * CELL + CELL / 2 + 0.37, oy - cy * CELL - CELL / 2 - 0.29)

    # door sectors: back sector of door linedefs, or tagged sectors of remote door lines
    door_sec = set()
    for l in lines:
        if l[3] in DOOR_SPECIALS:
            if l[6] >= 0:
                door_sec.add(sides[l[6]][5])
            if l[4]:
                door_sec.update(i for i, s in enumerate(sectors) if s[6] == l[4])

    def open_sec(si):
        s = sectors[si]
        return si in door_sec or s[1] - s[0] >= 56

    # pick wall texture palette
    tc = Counter()
    for l in lines:
        s = sides[l[5]]
        t = s[4] if s[4] != '-' else (s[2] if s[2] != '-' else s[3])
        if t != '-' and not t.startswith('SW') and t != 'DOORTRAK':
            tc[t] += 1
    texnames = [t for t, _ in tc.most_common(ntex)]

    def line_tex(l):
        s = sides[l[5]]
        for t in (s[4], s[2], s[3]):
            if t in texnames:
                return texnames.index(t) + 1
        return (hash(s[4] + s[2]) % ntex) + 1

    blocking = []
    for l in lines:
        v1, v2 = verts[l[0]], verts[l[1]]
        if l[6] < 0 or (l[2] & 1):
            blocking.append((v1, v2, l))
        else:
            if not (open_sec(sides[l[5]][5]) and open_sec(sides[l[6]][5])):
                blocking.append((v1, v2, l))
    # bucket lines by cell for speed
    buckets = {}
    for b in blocking:
        (x1, y1), (x2, y2) = b[0], b[1]
        cx1, cx2 = sorted(((x1 - ox) // CELL, (x2 - ox) // CELL))
        cy1, cy2 = sorted(((oy - y1) // CELL, (oy - y2) // CELL))
        for cx in range(cx1 - 1, cx2 + 2):
            for cy in range(cy1 - 1, cy2 + 2):
                buckets.setdefault((cx, cy), []).append(b)

    def blocked(a, b):
        pa, pb = centre(*a), centre(*b)
        for (v1, v2, l) in buckets.get(a, []):
            if segx(pa, pb, v1, v2):
                return l
        return None

    start = next(t for t in m['things'] if t[3] == 1)
    sc = ((start[0] - ox) // CELL, (oy - start[1]) // CELL)
    walk = {sc}
    q = deque([sc])
    walltex = {}
    while q:
        c = q.popleft()
        for d in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            n = (c[0] + d[0], c[1] + d[1])
            if not (0 < n[0] < W - 1 and 0 < n[1] < H - 1) or n in walk:
                continue
            l = blocked(c, n)
            if l is None:
                walk.add(n); q.append(n)
            else:
                if l[3] in EXIT_SPECIALS:
                    walltex[n] = 5
                elif n not in walltex:
                    walltex[n] = line_tex(l)
    grid = [[0] * GRID for _ in range(GRID)]
    for y in range(GRID):
        for x in range(GRID):
            if (x, y) in walk:
                grid[y][x] = 0
            else:
                grid[y][x] = walltex.get((x, y), 1)
    # cells both walkable and marked wall (thin walls) -> walkable wins. Exit wall may be
    # inside the walk set if reached elsewhere; force it solid.
    for c, t in walltex.items():
        if t == 5:
            grid[c[1]][c[0]] = 5
    # make sure the exit switch exists: mark the solid cell just behind each exit line
    for l in lines:
        if l[3] in EXIT_SPECIALS:
            (x1, y1), (x2, y2) = verts[l[0]], verts[l[1]]
            mx, my = (x1 + x2) / 2, (y1 + y2) / 2
            dx, dy = x2 - x1, y2 - y1
            ln = (dx * dx + dy * dy) ** 0.5
            nx, ny = -dy / ln, dx / ln          # left-hand normal = back side of the line
            for d in (8, 40, 72, 104):
                cx = int((mx + nx * d - ox) // CELL); cy = int((oy - (my + ny * d)) // CELL)
                if (cx, cy) not in walk:
                    grid[cy][cx] = 5
                    break
    ang = start[2]
    monsters = []
    for t in m['things']:
        if t[3] in MONSTERS and (t[4] & 2) and not (t[4] & 16):
            c = ((t[0] - ox) // CELL, (oy - t[1]) // CELL)
            if c in walk and grid[c[1]][c[0]] == 0:
                fx = ((t[0] - ox) % CELL) * 256 // CELL
                fy = ((oy - t[1]) % CELL) * 256 // CELL
                monsters.append((c[0] * 256 + fx, c[1] * 256 + fy))
    px = (start[0] - ox) * 256 // CELL
    py = (oy - start[1]) * 256 // CELL
    return grid, (px, py, ang), monsters, texnames, (W, H)
