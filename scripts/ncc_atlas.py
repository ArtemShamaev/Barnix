"""Builds apps/ncc_atlas.bin for NoCubeCraft: 32x32 RGBA tiles from NoCubeCraft's own
terrain textures (downscaled, cell seams baked in), then 16x16 RGBA item sprites.

    python3 scripts/ncc_atlas.py [NCC/assets/textures/terrain] [apps/ncc_atlas.bin]
Tile and sprite order must match the enums in apps/ncc_data.inc."""
import math
import random
import sys
from PIL import Image

SRC = sys.argv[1] if len(sys.argv) > 1 else '/home/artem/Barnocraft-WE/assets/textures/terrain'
OUT = sys.argv[2] if len(sys.argv) > 2 else 'apps/ncc_atlas.bin'
N = 32


def load(name, tint=(1, 1, 1), gain=1.0):
    im = Image.open(f'{SRC}/{name}_color.jpg').convert('RGB').resize((N, N), Image.LANCZOS)
    px = im.load()
    out = [[None] * N for _ in range(N)]
    for y in range(N):
        for x in range(N):
            r, g, b = px[x, y]
            out[y][x] = [min(255, int(c * t * gain)) for c, t in zip((r, g, b), tint)] + [255]
    return out


def solid(rgb):
    return [[list(rgb) + [255] for _ in range(N)] for _ in range(N)]


def ore(base, color, seed):
    rnd = random.Random(seed)
    t = [[p[:] for p in row] for row in base]
    for _ in range(7):
        cx, cy = rnd.randrange(3, N - 3), rnd.randrange(3, N - 3)
        for dy in range(-2, 3):
            for dx in range(-2, 3):
                if dx * dx + dy * dy <= 3 + rnd.randrange(2):
                    t[(cy + dy) % N][(cx + dx) % N] = [min(255, max(0, c + rnd.randrange(-14, 15))) for c in color] + [255]
    return t


def rings(base):
    t = [[p[:] for p in row] for row in base]
    for y in range(N):
        for x in range(N):
            d = math.hypot(x - 15.5, y - 15.5)
            k = 0.72 + 0.28 * (math.sin(d * 1.3) * 0.5 + 0.5)
            t[y][x] = [int(c * k) for c in t[y][x][:3]] + [255]
    return t


def table_top(planks):
    t = [[p[:] for p in row] for row in planks]
    for i in range(N):
        for k in (0, 10, 21, 31):
            for a, b in ((i, k), (k, i)):
                t[a][b] = [int(c * 0.45) for c in t[a][b][:3]] + [255]
    return t


def table_side(planks):
    t = [[p[:] for p in row] for row in planks]
    for y in range(N):
        for x in range(N):
            if y < 4 or y > 27:
                t[y][x] = [int(c * 0.55) for c in t[y][x][:3]] + [255]
    return t


def furnace_front(cobble):
    t = [[p[:] for p in row] for row in cobble]
    for y in range(12, 26):
        for x in range(8, 24):
            t[y][x] = [28, 26, 26, 255]
    return t


def seams(tile):
    """A darker line along each 25 cm cell (8 texels), so merged faces still read as blocks."""
    for y in range(N):
        for x in range(N):
            if x % 8 == 0 or y % 8 == 0:
                tile[y][x] = [int(c * 0.86) for c in tile[y][x][:3]] + [255]
    return tile


def water():
    rnd = random.Random(9)
    return [[[int(46 + rnd.randrange(8)), int(100 + rnd.randrange(10)), int(176 + rnd.randrange(10)), 255] for _ in range(N)] for _ in range(N)]


def bedrock():
    rnd = random.Random(3)
    return [[[(v := 30 + rnd.randrange(34)), v, v + 2, 255] for _ in range(N)] for _ in range(N)]


# ---- tiles (the order is the TX_* enum in ncc_data.inc)
grass = load('grass', (0.9, 1.1, 0.72), 1.3)
dirt = load('dirt')
stone = load('stone', gain=1.15)
sand = load('sand', gain=1.05)
planks = load('planks', gain=1.7)
bark = load('bark', gain=1.1)
cobble = load('gravel', (0.7, 0.72, 0.78), 0.95)
tiles = [
    grass, dirt, stone, sand, planks, bark, load('leaves', gain=1.1), load('snow'), load('bricks', (1.25, 0.95, 0.85), 1.2),
    load('sandstone', (1.6, 1.2, 0.75), 1.35), load('gravel'), load('clay'), load('ice', (1.2, 1.5, 1.6), 1.6), load('cactus', gain=1.2),
    ore(stone, (24, 24, 26), 1), ore(stone, (214, 168, 138), 2), ore(stone, (92, 232, 224), 3), bedrock(), cobble, water(),
    rings(bark), table_top(planks), table_side(planks), furnace_front(cobble),
]
tiles = [seams(t) if i != 19 else t for i, t in enumerate(tiles)]

# ---- sprites: items that are not blocks (the order is the SP_* enum)
S = 16


def canvas():
    return [[(0, 0, 0, 0)] * S for _ in range(S)]


def line(c, a, b, color, w=1):
    n = max(abs(b[0] - a[0]), abs(b[1] - a[1])) * 2 + 1
    for i in range(n + 1):
        x = a[0] + (b[0] - a[0]) * i / n
        y = a[1] + (b[1] - a[1]) * i / n
        for dy in range(w):
            for dx in range(w):
                px, py = int(x) + dx, int(y) + dy
                if 0 <= px < S and 0 <= py < S:
                    c[py][px] = color + (255,)


def dot(c, x, y, color):
    if 0 <= x < S and 0 <= y < S:
        c[y][x] = color + (255,)


STICK = (110, 78, 42)
TIERS = [(160, 120, 70), (128, 128, 130), (216, 216, 220), (80, 226, 214)]


def tool(kind, m):
    c = canvas()
    dark = tuple(int(v * 0.7) for v in m)
    line(c, (2, 14), (11, 5), STICK)
    if kind == 0:   # pickaxe: a bar across the handle's end, bent down at both sides
        line(c, (6, 3), (13, 10), m, 2)
        line(c, (5, 4), (6, 6), dark)
        line(c, (12, 11), (14, 10), dark)
    elif kind == 1:   # axe
        for y in range(2, 9):
            for x in range(8, 15):
                if (x - 8) + (y - 2) <= 9 and (x - 8) >= (y - 2) - 1 and (x - 8) + (y - 2) >= 4:
                    dot(c, x, y, m)
        line(c, (13, 3), (14, 8), dark)
    elif kind == 2:   # shovel
        for y in range(2, 8):
            for x in range(8, 14):
                if (x - 10.5) ** 2 + (y - 4.5) ** 2 <= 7:
                    dot(c, x, y, m)
    else:   # sword
        c = canvas()
        line(c, (13, 2), (5, 10), m, 2)
        line(c, (14, 1), (14, 3), dark)
        line(c, (3, 8), (7, 12), STICK, 2)
        line(c, (3, 13), (1, 15), STICK)
    return c


def stick():
    c = canvas()
    line(c, (3, 13), (12, 4), STICK, 2)
    return c


def coal():
    c = canvas()
    for y in range(4, 12):
        for x in range(4, 12):
            if (x - 7.5) ** 2 + (y - 7.5) ** 2 <= 12:
                dot(c, x, y, (28 + (x * 7 + y * 3) % 16, 28, 30))
    return c


def ingot():
    c = canvas()
    for y in range(6, 11):
        for x in range(3, 13):
            k = 255 - (y - 6) * 18 - (x % 2) * 8
            dot(c, x, y, (k, k - 20, k - 30) if y < 9 else (k - 40, k - 55, k - 60))
    return c


def diamond():
    c = canvas()
    for y in range(3, 13):
        w = 6 - abs(y - 7.5) * 1.2
        for x in range(16):
            if abs(x - 7.5) <= w / 1.1:
                dot(c, x, y, (90 + (x * 9) % 40, 235 - y * 6, 228))
    return c


sprites = [stick(), coal(), ingot(), diamond()]
for kind in range(4):
    for tier in range(4):
        sprites.append(tool(kind, TIERS[tier]))

with open(OUT, 'wb') as f:
    for t in tiles:
        for row in t:
            for p in row:
                f.write(bytes(p))
    for s in sprites:
        for row in s:
            for p in row:
                f.write(bytes(p))
print(f'{len(tiles)} tiles, {len(sprites)} sprites -> {OUT}')
if len(sys.argv) > 3:
    sheet = Image.new('RGBA', (N * 8, N * 3 + S * 3))
    for i, t in enumerate(tiles):
        im = Image.new('RGBA', (N, N))
        im.putdata([tuple(p) for row in t for p in row])
        sheet.paste(im, ((i % 8) * N, (i // 8) * N))
    for i, s in enumerate(sprites):
        im = Image.new('RGBA', (S, S))
        im.putdata([tuple(p) for row in s for p in row])
        sheet.paste(im, ((i % 16) * S, N * 3 + (i // 16) * S))
    sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST).save(sys.argv[3])
