#!/usr/bin/env python3
"""
Forge Craft procedural pixel-art texture atlas & bitmap font generator.
Produces 100% original pixel art deterministically:
  - assets/textures/atlas.tga (256x256 RGBA, 16x16 tiles of 16x16 px)
  - assets/fonts/font.tga     (128x64 RGBA, 16x8 glyphs of 8x8 px)
  - docs/atlas_preview.png    (4x nearest preview)
  - docs/font_preview.png     (4x nearest preview)
"""
import math
import os
import random
import struct
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))


def write_tga_rgba(path, img: Image.Image):
    """Uncompressed Truecolor 32-bit BGRA TGA with top-left origin (descriptor 0x28)."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    rgba = img.convert("RGBA")
    w, h = rgba.size
    raw = rgba.tobytes()
    bgra = bytearray(len(raw))
    bgra[0::4] = raw[2::4]  # B
    bgra[1::4] = raw[1::4]  # G
    bgra[2::4] = raw[0::4]  # R
    bgra[3::4] = raw[3::4]  # A
    header = struct.pack("<BBBHHBHHHHBB", 0, 0, 2, 0, 0, 0, 0, 0, w, h, 32, 0x28)
    with open(path, "wb") as f:
        f.write(header)
        f.write(bgra)


def clamp8(v):
    return max(0, min(255, int(round(v))))


def shade(rgb, factor, alpha=255):
    return (clamp8(rgb[0] * factor), clamp8(rgb[1] * factor), clamp8(rgb[2] * factor), alpha)


def make_tile():
    return [[(0, 0, 0, 0) for _ in range(16)] for _ in range(16)]


def put_tile(atlas: Image.Image, idx: int, grid):
    tx = (idx % 16) * 16
    ty = (idx // 16) * 16
    px = atlas.load()
    for y in range(16):
        for x in range(16):
            px[tx + x, ty + y] = grid[y][x]


def noisy_fill(seed, base_rgb, variance=14, alpha=255, checker=4):
    rng = random.Random(seed)
    g = make_tile()
    for y in range(16):
        for x in range(16):
            d = rng.randint(-variance, variance)
            c = ((x + y) % 2) * checker - checker // 2
            g[y][x] = (
                clamp8(base_rgb[0] + d + c),
                clamp8(base_rgb[1] + d + c),
                clamp8(base_rgb[2] + d + c),
                alpha,
            )
    return g


def draw_ore(seed, base_grid, ore_rgb, hi_rgb):
    rng = random.Random(seed)
    g = [row[:] for row in base_grid]
    spots = [(4, 4), (10, 5), (6, 10), (11, 11), (3, 12)]
    for sx, sy in spots:
        ox = sx + rng.randint(-1, 1)
        oy = sy + rng.randint(-1, 1)
        for dx, dy in [(0, 0), (1, 0), (0, 1), (-1, 0)]:
            x, y = (ox + dx) % 16, (oy + dy) % 16
            if 1 <= x <= 14 and 1 <= y <= 14:
                col = hi_rgb if (dx == 0 and dy == 0) else ore_rgb
                g[y][x] = (*col, 255)
    return g


def draw_planks(seed, base_rgb):
    rng = random.Random(seed)
    g = make_tile()
    for y in range(16):
        plank_row = y // 4
        seam_x = (plank_row * 7 + 5) % 16
        for x in range(16):
            if y % 4 == 3 or x == seam_x:
                g[y][x] = shade(base_rgb, 0.68)
            else:
                grain = math.sin((x * 0.6) + plank_row * 2.1) * 7 + rng.randint(-5, 5)
                f = 1.06 if (y % 4 == 0) else 1.0
                g[y][x] = (
                    clamp8(base_rgb[0] * f + grain),
                    clamp8(base_rgb[1] * f + grain * 0.8),
                    clamp8(base_rgb[2] * f + grain * 0.6),
                    255,
                )
    return g


def draw_bricks(seed, brick_rgb, mortar_rgb, row_h=4):
    rng = random.Random(seed)
    g = make_tile()
    for y in range(16):
        r = y // row_h
        off = (r % 2) * 8
        for x in range(16):
            if y % row_h == row_h - 1 or (x + off) % 8 == 7:
                d = rng.randint(-6, 6)
                g[y][x] = (clamp8(mortar_rgb[0] + d), clamp8(mortar_rgb[1] + d), clamp8(mortar_rgb[2] + d), 255)
            else:
                d = rng.randint(-10, 10) + ((r * 3 + (x + off) // 8) % 3 - 1) * 6
                hi = 7 if (y % row_h == 0) else 0
                g[y][x] = (
                    clamp8(brick_rgb[0] + d + hi),
                    clamp8(brick_rgb[1] + d + hi),
                    clamp8(brick_rgb[2] + d + hi),
                    255,
                )
    return g


def draw_sprite(rows, palette):
    """rows: list of 16 strings of len 16; palette maps char -> RGBA ('.' = transparent)."""
    g = make_tile()
    for y, line in enumerate(rows[:16]):
        for x, ch in enumerate(line[:16]):
            if ch != "." and ch in palette:
                g[y][x] = palette[ch]
    return g


def outline_tile(g, outline=(28, 22, 18, 255)):
    out = [row[:] for row in g]
    for y in range(16):
        for x in range(16):
            if g[y][x][3] == 0:
                for dx, dy in [(-1, 0), (1, 0), (0, -1), (0, 1)]:
                    nx, ny = x + dx, y + dy
                    if 0 <= nx < 16 and 0 <= ny < 16 and g[ny][nx][3] > 0:
                        out[y][x] = outline
                        break
    return out


def make_tool(kind, head_hi, head_mid, head_dk):
    pal = {
        "h": (146, 98, 52, 255),
        "s": (104, 68, 34, 255),
        "H": (*head_hi, 255),
        "M": (*head_mid, 255),
        "D": (*head_dk, 255),
    }
    if kind == "pick":
        rows = [
            "......MMMMD.....",
            ".....MHHHHMMD...",
            "....MHHMMMHHMD..",
            "...MD.....sHMM..",
            "...D.....sh.HM..",
            "........sh...MD.",
            ".......sh....MD.",
            "......sh......D.",
            ".....sh.........",
            "....sh..........",
            "...sh...........",
            "..sh............",
            ".sh.............",
            ".s..............",
            "................",
            "................",
        ]
    elif kind == "axe":
        rows = [
            ".......MMM......",
            "......MHHHM.....",
            ".....MHHHHMD....",
            ".....MHHHshD....",
            ".....MHHsh......",
            "......MDsh......",
            ".......sh.......",
            "......sh........",
            ".....sh.........",
            "....sh..........",
            "...sh...........",
            "..sh............",
            ".sh.............",
            ".s..............",
            "................",
            "................",
        ]
    elif kind == "shovel":
        rows = [
            "..........MMM...",
            ".........MHHHM..",
            ".........MHHHM..",
            ".........MHHMD..",
            ".........shMD...",
            "........sh......",
            ".......sh.......",
            "......sh........",
            ".....sh.........",
            "....sh..........",
            "...sh...........",
            "..sh............",
            ".sh.............",
            ".s..............",
            "................",
            "................",
        ]
    else:  # sword
        rows = [
            ".............HM.",
            "............HHM.",
            "...........HHMD.",
            "..........HHMD..",
            ".........HHMD...",
            "........HHMD....",
            "...D...HHMD.....",
            "...MD.HHMD......",
            "....MHHMD.......",
            ".....MMD........",
            "....shMD........",
            "...sh..D........",
            "..sh............",
            ".DD.............",
            ".D..............",
            "................",
        ]
    return outline_tile(draw_sprite(rows, pal))


def build_atlas():
    atlas = Image.new("RGBA", (256, 256), (0, 0, 0, 0))

    # 0 GRASS_TOP
    grass_top = noisy_fill(101, (92, 168, 62), variance=14, checker=5)
    rng = random.Random(102)
    for _ in range(28):
        x, y = rng.randrange(16), rng.randrange(16)
        grass_top[y][x] = (115, 192, 74, 255)
    put_tile(atlas, 0, grass_top)

    # 2 DIRT
    dirt = noisy_fill(103, (134, 94, 60), variance=15, checker=4)
    for x, y in [(3, 5), (11, 9), (7, 13), (13, 3)]:
        dirt[y][x] = (98, 68, 44, 255)
    put_tile(atlas, 2, dirt)

    # 1 GRASS_SIDE & 21 GRASS_SIDE_SNOW
    gside = [row[:] for row in dirt]
    gside_snow = [row[:] for row in dirt]
    fringe = [3, 4, 3, 2, 4, 5, 3, 2, 3, 4, 3, 2, 4, 3, 2, 3]
    for x in range(16):
        h = fringe[x]
        for y in range(h):
            gside[y][x] = grass_top[y][x]
            gside_snow[y][x] = (240, 246, 252, 255) if y < h - 1 else (196, 212, 226, 255)
        gside[h][x] = shade(dirt[h][x][:3], 0.78)
        gside_snow[h][x] = shade(dirt[h][x][:3], 0.82)
    put_tile(atlas, 1, gside)
    put_tile(atlas, 21, gside_snow)

    # 3 STONE
    stone = noisy_fill(104, (126, 128, 134), variance=11, checker=3)
    for y in range(0, 16, 4):
        for x in range(16):
            if (x + y * 3) % 7 < 3:
                stone[y][x] = shade(stone[y][x][:3], 0.86)
    put_tile(atlas, 3, stone)

    # 4 COBBLESTONE & 54 MOSSY_COBBLE
    cobble = draw_bricks(105, (118, 120, 124), (76, 78, 82), row_h=4)
    put_tile(atlas, 4, cobble)
    mossy = [row[:] for row in cobble]
    rng = random.Random(155)
    for y in range(16):
        for x in range(16):
            if rng.random() < 0.28:
                mossy[y][x] = (76 + rng.randint(-8, 12), 132 + rng.randint(-10, 14), 56, 255)
    put_tile(atlas, 54, mossy)

    # 5 SAND
    sand = noisy_fill(106, (222, 204, 148), variance=10, checker=3)
    for y in range(16):
        for x in range(16):
            w = int(math.sin((x + y * 2) * 0.45) * 6)
            r, gg, b, _ = sand[y][x]
            sand[y][x] = (clamp8(r + w), clamp8(gg + w), clamp8(b + w), 255)
    put_tile(atlas, 5, sand)

    # 6 WATER (translucent)
    water = make_tile()
    for y in range(16):
        for x in range(16):
            wave = math.sin(x * 0.55 + y * 0.35) + math.cos(y * 0.7 - x * 0.25)
            hi = int(wave * 14)
            water[y][x] = (clamp8(38 + hi), clamp8(116 + hi), clamp8(212 + hi), 172)
    put_tile(atlas, 6, water)

    # 7 LOG_SIDE, 8 LOG_TOP, 48 BIRCH_LOG_SIDE
    log_side = make_tile()
    birch_side = make_tile()
    rng = random.Random(107)
    for y in range(16):
        for x in range(16):
            stripe = int(math.sin(x * 1.15) * 14) + rng.randint(-6, 6)
            log_side[y][x] = (clamp8(102 + stripe), clamp8(74 + stripe * 0.7), clamp8(44 + stripe * 0.5), 255)
            birch_side[y][x] = (clamp8(226 + rng.randint(-7, 7)), clamp8(222 + rng.randint(-7, 7)), clamp8(210 + rng.randint(-7, 7)), 255)
    for bx, by in [(2, 3), (3, 3), (4, 3), (10, 8), (11, 8), (12, 8), (5, 13), (6, 13)]:
        birch_side[by][bx] = (64, 60, 54, 255)
    put_tile(atlas, 7, log_side)
    put_tile(atlas, 48, birch_side)

    log_top = make_tile()
    for y in range(16):
        for x in range(16):
            d = max(abs(x - 7.5), abs(y - 7.5))
            if d >= 6.5:
                log_top[y][x] = (96, 68, 40, 255)
            elif int(d) % 2 == 0:
                log_top[y][x] = (182, 146, 94, 255)
            else:
                log_top[y][x] = (156, 120, 74, 255)
    put_tile(atlas, 8, log_top)

    # 9 LEAVES & 49 BIRCH_LEAVES (cutout alpha 0 holes)
    for tid, base, seed in [(9, (56, 138, 46), 109), (49, (92, 160, 62), 149)]:
        lv = make_tile()
        rng = random.Random(seed)
        for y in range(16):
            for x in range(16):
                if rng.random() < 0.16 and not (x in (0, 15) and y in (0, 15)):
                    lv[y][x] = (0, 0, 0, 0)
                else:
                    d = rng.randint(-18, 20)
                    lv[y][x] = (clamp8(base[0] + d), clamp8(base[1] + d), clamp8(base[2] + d), 255)
        put_tile(atlas, tid, lv)

    # 10..13 ORES
    put_tile(atlas, 10, draw_ore(110, stone, (30, 30, 34), (54, 54, 60)))
    put_tile(atlas, 11, draw_ore(111, stone, (196, 150, 118), (232, 192, 162)))
    put_tile(atlas, 12, draw_ore(112, stone, (232, 190, 44), (255, 236, 112)))
    put_tile(atlas, 13, draw_ore(113, stone, (58, 214, 224), (156, 250, 255)))

    # 14 GLASS (cutout frame + glints)
    glass = make_tile()
    for i in range(16):
        for c in [(0, i), (15, i), (i, 0), (i, 15)]:
            glass[c[1]][c[0]] = (205, 236, 248, 255)
    for gx, gy in [(3, 3), (4, 3), (3, 4), (11, 10), (12, 11)]:
        glass[gy][gx] = (232, 250, 255, 255)
    put_tile(atlas, 14, glass)

    # 15 PLANKS, 16 BRICKS, 17 STONE_BRICKS, 18 GRAVEL, 19 BEDROCK, 20 SNOW
    planks = draw_planks(115, (172, 132, 80))
    put_tile(atlas, 15, planks)
    put_tile(atlas, 16, draw_bricks(116, (168, 76, 60), (204, 198, 188), row_h=4))
    put_tile(atlas, 17, draw_bricks(117, (132, 134, 140), (84, 86, 92), row_h=8))
    put_tile(atlas, 18, noisy_fill(118, (132, 126, 124), variance=24, checker=6))
    put_tile(atlas, 19, noisy_fill(119, (54, 54, 58), variance=26, checker=8))
    put_tile(atlas, 20, noisy_fill(120, (240, 246, 252), variance=7, checker=2))

    # 22 CACTUS_SIDE, 23 CACTUS_TOP
    cac = noisy_fill(122, (52, 132, 48), variance=10)
    for y in range(16):
        for rx in (3, 7, 11, 14):
            cac[y][rx] = (36, 98, 34, 255)
    for sx, sy in [(2, 4), (8, 9), (12, 5), (6, 13)]:
        cac[sy][sx] = (224, 218, 176, 255)
    put_tile(atlas, 22, cac)
    put_tile(atlas, 23, noisy_fill(123, (68, 148, 58), variance=12))

    # 24 SANDSTONE_SIDE, 25 SANDSTONE_TOP
    sstone = [row[:] for row in sand]
    for y in range(4, 16):
        for x in range(16):
            f = 0.94 if (y // 3) % 2 == 0 else 0.88
            sstone[y][x] = shade(sand[y][x][:3], f)
    put_tile(atlas, 24, sstone)
    put_tile(atlas, 25, noisy_fill(125, (218, 200, 142), variance=7))

    # 26..28 CRAFTING TABLE
    ct_top = [row[:] for row in planks]
    for i in range(16):
        for b in (0, 15):
            ct_top[b][i] = (92, 62, 34, 255)
            ct_top[i][b] = (92, 62, 34, 255)
    for gline in (5, 10):
        for i in range(2, 14):
            ct_top[gline][i] = (82, 54, 28, 255)
            ct_top[i][gline] = (82, 54, 28, 255)
    put_tile(atlas, 26, ct_top)

    ct_side = [row[:] for row in planks]
    for y in range(3):
        for x in range(16):
            ct_side[y][x] = (112, 74, 42, 255)
    for y in range(6, 12):
        for x in (4, 5, 10, 11):
            ct_side[y][x] = (74, 78, 86, 255)
    put_tile(atlas, 27, ct_side)
    ct_front = [row[:] for row in ct_side]
    for y in range(5, 12):
        for x in range(5, 11):
            if x in (5, 10) or y in (5, 11):
                ct_front[y][x] = (182, 186, 196, 255)
    put_tile(atlas, 28, ct_front)

    # 29..31, 52 FURNACE
    f_side = draw_bricks(130, (112, 114, 120), (74, 76, 80), row_h=4)
    f_top = noisy_fill(131, (108, 110, 116), variance=9)
    for i in range(2, 14):
        f_top[2][i] = f_top[13][i] = f_top[i][2] = f_top[i][13] = (72, 74, 78, 255)
    put_tile(atlas, 30, f_side)
    put_tile(atlas, 31, f_top)
    for tid, lit in [(29, False), (52, True)]:
        ff = [row[:] for row in f_side]
        for y in range(4, 9):
            for x in range(4, 12):
                ff[y][x] = (34, 34, 38, 255)
        for y in range(10, 14):
            for x in range(4, 12):
                if lit:
                    ff[y][x] = (255, 168 + ((x + y) % 3) * 24, 38, 255)
                else:
                    ff[y][x] = (28, 26, 28, 255)
        put_tile(atlas, tid, ff)

    # 32 TORCH
    torch = make_tile()
    for y in range(6, 16):
        torch[y][7] = (146, 100, 52, 255)
        torch[y][8] = (114, 76, 38, 255)
    torch[4][7] = torch[4][8] = (255, 244, 170, 255)
    torch[5][7] = (255, 196, 62, 255)
    torch[5][8] = (246, 140, 32, 255)
    torch[3][7] = (255, 214, 92, 220)
    put_tile(atlas, 32, torch)

    # 33 LAMP
    lamp = make_tile()
    for y in range(16):
        for x in range(16):
            if x in (0, 15) or y in (0, 15) or x == y or x == 15 - y:
                lamp[y][x] = (104, 72, 38, 255)
            else:
                d = max(abs(x - 7.5), abs(y - 7.5))
                lamp[y][x] = (255, clamp8(236 - d * 9), clamp8(168 - d * 14), 255)
    put_tile(atlas, 33, lamp)

    # 34..39 WOOL
    wools = [
        (34, (235, 235, 238)),
        (35, (196, 52, 48)),
        (36, (52, 92, 198)),
        (37, (62, 154, 58)),
        (38, (232, 200, 48)),
        (39, (38, 38, 44)),
    ]
    for tid, rgb in wools:
        put_tile(atlas, tid, noisy_fill(200 + tid, rgb, variance=11, checker=5))

    # 40 TALL_GRASS, 41 FLOWER_RED, 42 FLOWER_YELLOW, 55 DEAD_BUSH
    tg = make_tile()
    rng = random.Random(140)
    for bx in [2, 4, 6, 8, 10, 12, 13]:
        h = rng.randint(5, 13)
        for y in range(16 - h, 16):
            ox = bx + (1 if y < 10 and bx % 2 == 0 else 0)
            if 0 <= ox < 16:
                tg[y][ox] = (74 + (16 - y) * 3, 158 + (16 - y) * 2, 50, 255)
    put_tile(atlas, 40, tg)

    for tid, petal in [(41, (224, 48, 52, 255)), (42, (248, 216, 48, 255))]:
        fl = make_tile()
        for y in range(8, 16):
            fl[y][7] = (58, 142, 46, 255)
        fl[11][6] = fl[12][8] = (74, 164, 54, 255)
        for dx, dy in [(-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, -1), (-1, 1), (1, 1)]:
            fl[6 + dy][7 + dx] = petal
        fl[6][7] = (255, 240, 120, 255)
        put_tile(atlas, tid, fl)

    db = make_tile()
    for px, py in [(7, 15), (7, 14), (7, 13), (6, 12), (8, 12), (5, 11), (9, 11), (4, 10), (10, 10), (7, 11), (7, 9)]:
        db[py][px] = (132, 96, 54, 255)
    put_tile(atlas, 55, db)

    # 43..45, 53 METAL/MINERAL BLOCKS
    for tid, rgb in [(43, (214, 218, 224)), (44, (244, 202, 54)), (45, (84, 232, 236)), (53, (34, 34, 38))]:
        mb = noisy_fill(300 + tid, rgb, variance=7)
        for i in range(16):
            mb[0][i] = mb[i][0] = shade(rgb, 1.15)
            mb[15][i] = mb[i][15] = shade(rgb, 0.75)
        put_tile(atlas, tid, mb)

    # 46 BOOKSHELF
    bs = [row[:] for row in planks]
    colors = [(186, 52, 48), (52, 112, 186), (60, 148, 72), (196, 162, 52), (134, 68, 164)]
    for shelf_y in (3, 10):
        for y in range(shelf_y, shelf_y + 4):
            for x in range(1, 15):
                c = colors[((x // 2) + shelf_y) % len(colors)]
                bs[y][x] = (*c, 255) if x % 2 == 1 else shade(c, 0.8)
    put_tile(atlas, 46, bs)

    # 47 ICE, 50 CLAY, 51 OBSIDIAN
    ice = noisy_fill(147, (148, 202, 248), variance=8, alpha=204)
    for i in range(3, 13):
        ice[i][15 - i] = (212, 238, 255, 220)
    put_tile(atlas, 47, ice)
    put_tile(atlas, 50, noisy_fill(150, (158, 164, 178), variance=8))
    put_tile(atlas, 51, noisy_fill(151, (32, 22, 48), variance=12))

    # --- ITEMS (64..79) ---
    def simple_item(rows, pal):
        return outline_tile(draw_sprite(rows, pal))

    # 64 STICK
    st = make_tile()
    for i in range(3, 13):
        st[15 - i][i] = (156, 108, 56, 255)
        if i < 12:
            st[15 - i][i + 1] = (116, 78, 38, 255)
    put_tile(atlas, 64, outline_tile(st))

    # 65 COAL, 66 IRON_INGOT, 67 GOLD_INGOT, 68 DIAMOND, 69 APPLE
    blob_rows = [
        "................",
        "................",
        "................",
        "......MMM.......",
        ".....MHHHM......",
        "....MHHHHHM.....",
        "....MHHHHMD.....",
        "....MHHHMMD.....",
        ".....MMMMD......",
        "......DDD.......",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
    ]
    put_tile(atlas, 65, simple_item(blob_rows, {"H": (76, 76, 84, 255), "M": (44, 44, 50, 255), "D": (24, 24, 28, 255)}))
    put_tile(atlas, 68, simple_item(blob_rows, {"H": (176, 255, 255, 255), "M": (68, 224, 232, 255), "D": (34, 148, 168, 255)}))
    ingot_rows = [
        "................",
        "................",
        "................",
        "................",
        ".....HHHHHH.....",
        "....HHHHHHHH....",
        "...MMMMMMMMMM...",
        "...DDDDDDDDDD...",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
    ]
    put_tile(atlas, 66, simple_item(ingot_rows, {"H": (242, 244, 248, 255), "M": (204, 208, 216, 255), "D": (152, 156, 166, 255)}))
    put_tile(atlas, 67, simple_item(ingot_rows, {"H": (255, 242, 132, 255), "M": (242, 198, 48, 255), "D": (188, 138, 24, 255)}))
    apple_rows = [
        "................",
        "........sG......",
        ".......ss.......",
        ".....MMMMMM.....",
        "....MHHMMMMM....",
        "....MHMMMMMM....",
        "....MMMMMMMM....",
        "....MMMMMMMD....",
        ".....MMMMDD.....",
        "......MD.D......",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
    ]
    put_tile(atlas, 69, simple_item(apple_rows, {"s": (114, 76, 38, 255), "G": (76, 172, 54, 255), "H": (255, 148, 140, 255), "M": (216, 48, 44, 255), "D": (154, 28, 28, 255)}))

    # 70 RAW_MEAT, 71 COOKED_MEAT, 72 BREAD, 73..79 misc drops
    meat_rows = [
        "................",
        "................",
        "................",
        ".....MMMMM......",
        "....MHHMMMM.....",
        "...MHHMMMMMM....",
        "...MMMMMMFFM....",
        "....MMMMFFMD....",
        ".....DDDDDD.....",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................",
    ]
    put_tile(atlas, 70, simple_item(meat_rows, {"H": (248, 160, 156, 255), "M": (214, 88, 86, 255), "F": (246, 224, 212, 255), "D": (156, 54, 54, 255)}))
    put_tile(atlas, 71, simple_item(meat_rows, {"H": (188, 124, 72, 255), "M": (146, 88, 46, 255), "F": (212, 174, 120, 255), "D": (98, 56, 28, 255)}))
    put_tile(atlas, 72, simple_item(ingot_rows, {"H": (236, 192, 102, 255), "M": (198, 144, 62, 255), "D": (146, 96, 36, 255)}))
    put_tile(atlas, 73, simple_item(blob_rows, {"H": (252, 252, 255, 255), "M": (224, 228, 236, 255), "D": (178, 184, 196, 255)}))
    put_tile(atlas, 74, simple_item(ingot_rows, {"H": (246, 244, 234, 255), "M": (220, 216, 200, 255), "D": (176, 172, 156, 255)}))
    put_tile(atlas, 75, simple_item(meat_rows, {"H": (154, 118, 82, 255), "M": (122, 92, 58, 255), "F": (96, 132, 68, 255), "D": (84, 62, 40, 255)}))
    put_tile(atlas, 76, simple_item(blob_rows, {"H": (248, 212, 198, 255), "M": (232, 174, 156, 255), "D": (188, 128, 114, 255)}))
    put_tile(atlas, 77, simple_item(blob_rows, {"H": (226, 168, 92, 255), "M": (188, 124, 54, 255), "D": (138, 84, 32, 255)}))
    put_tile(atlas, 78, simple_item(blob_rows, {"H": (244, 244, 248, 255), "M": (210, 212, 218, 255), "D": (168, 170, 178, 255)}))
    put_tile(atlas, 79, simple_item(blob_rows, {"H": (112, 112, 120, 255), "M": (68, 68, 74, 255), "D": (38, 38, 44, 255)}))

    # --- TOOLS & SWORDS ---
    tiers = [
        ((186, 144, 88), (150, 110, 62), (108, 76, 40)),     # wood
        ((176, 178, 184), (134, 136, 142), (92, 94, 100)),   # stone
        ((244, 246, 252), (204, 208, 218), (148, 152, 164)), # iron
        ((255, 240, 120), (238, 192, 44), (178, 132, 20)),   # gold
        ((164, 252, 255), (62, 218, 228), (32, 148, 164)),   # diamond
    ]
    for i, (hi, mid, dk) in enumerate(tiers):
        put_tile(atlas, 80 + i, make_tool("pick", hi, mid, dk))
        put_tile(atlas, 85 + i, make_tool("axe", hi, mid, dk))
        put_tile(atlas, 90 + i, make_tool("shovel", hi, mid, dk))
        put_tile(atlas, 96 + i, make_tool("sword", hi, mid, dk))

    # --- MOBS & PLAYER (128..149) ---
    def make_face(base_rgb, eye_rgb, extra_fn=None):
        f = noisy_fill(500 + base_rgb[0], base_rgb, variance=7)
        for ex in (3, 4, 11, 12):
            for ey in (6, 7):
                f[ey][ex] = (*eye_rgb, 255)
        if extra_fn:
            extra_fn(f)
        return f

    put_tile(atlas, 128, noisy_fill(528, (238, 168, 168), variance=8))
    def pig_extra(f):
        for y in range(9, 13):
            for x in range(5, 11):
                f[y][x] = (224, 136, 138, 255)
        f[10][6] = f[10][9] = (132, 68, 70, 255)
    put_tile(atlas, 129, make_face((238, 168, 168), (32, 28, 28), pig_extra))
    put_tile(atlas, 149, noisy_fill(549, (224, 136, 138), variance=6))

    cow_skin = noisy_fill(530, (108, 76, 52), variance=8)
    for y in range(3, 11):
        for x in range(2, 9):
            if (x + y) % 5 != 0:
                cow_skin[y][x] = (232, 228, 220, 255)
    put_tile(atlas, 130, cow_skin)
    def cow_extra(f):
        for y in range(10, 14):
            for x in range(4, 12):
                f[y][x] = (212, 184, 172, 255)
        f[11][5] = f[11][10] = (64, 48, 44, 255)
    put_tile(atlas, 131, make_face((108, 76, 52), (26, 22, 20), cow_extra))

    put_tile(atlas, 132, noisy_fill(532, (242, 242, 246), variance=6))
    def chick_extra(f):
        for y in range(8, 11):
            for x in range(6, 10):
                f[y][x] = (236, 178, 44, 255)
        for y in range(11, 13):
            f[y][7] = f[y][8] = (214, 48, 44, 255)
    put_tile(atlas, 133, make_face((242, 242, 246), (24, 24, 28), chick_extra))
    put_tile(atlas, 148, noisy_fill(548, (236, 178, 44), variance=6))

    put_tile(atlas, 134, noisy_fill(534, (98, 142, 92), variance=10))
    put_tile(atlas, 135, make_face((98, 142, 92), (22, 32, 22)))
    put_tile(atlas, 136, noisy_fill(536, (54, 122, 128), variance=12))
    put_tile(atlas, 137, noisy_fill(537, (46, 58, 104), variance=10))

    put_tile(atlas, 138, noisy_fill(538, (46, 42, 48), variance=9))
    put_tile(atlas, 139, make_face((46, 42, 48), (224, 34, 34)))

    put_tile(atlas, 140, noisy_fill(540, (82, 168, 72), variance=16))
    def blaster_extra(f):
        for y in range(9, 13):
            for x in range(6, 10):
                f[y][x] = (24, 38, 22, 255)
        f[12][5] = f[13][5] = f[12][10] = f[13][10] = (24, 38, 22, 255)
    put_tile(atlas, 141, make_face((82, 168, 72), (20, 32, 18), blaster_extra))

    put_tile(atlas, 142, noisy_fill(542, (214, 212, 204), variance=8))
    def skel_extra(f):
        for x in range(4, 12):
            f[12][x] = (42, 42, 46, 255)
    put_tile(atlas, 143, make_face((214, 212, 204), (30, 30, 34), skel_extra))

    put_tile(atlas, 144, noisy_fill(544, (214, 164, 126), variance=7))
    def player_extra(f):
        for y in range(0, 4):
            for x in range(16):
                f[y][x] = (72, 48, 32, 255)
        for x in range(6, 10):
            f[11][x] = (156, 104, 82, 255)
    put_tile(atlas, 145, make_face((214, 164, 126), (48, 86, 152), player_extra))
    put_tile(atlas, 146, noisy_fill(546, (176, 98, 44), variance=10))  # Forge smith tunic
    put_tile(atlas, 147, noisy_fill(547, (58, 54, 62), variance=8))

    # --- SKY & PARTICLES (192..198) ---
    sun = make_tile()
    for y in range(16):
        for x in range(16):
            d = max(abs(x - 7.5), abs(y - 7.5))
            if d < 5.5:
                sun[y][x] = (255, 250, 196, 255)
            elif d < 7.5:
                sun[y][x] = (255, 214, 96, 180)
    put_tile(atlas, 192, sun)

    moon = make_tile()
    for y in range(2, 14):
        for x in range(2, 14):
            c = 228 if ((x * 3 + y * 5) % 11 > 2) else 182
            moon[y][x] = (c, c + 4, min(255, c + 16), 255)
    put_tile(atlas, 193, moon)

    cloud = make_tile()
    for y in range(1, 15):
        for x in range(1, 15):
            cloud[y][x] = (248, 250, 255, 220)
    put_tile(atlas, 194, cloud)

    for tid, col in [(195, (168, 168, 174)), (196, (255, 196, 64)), (197, (176, 226, 255)), (198, (255, 255, 240))]:
        pt = make_tile()
        for y in range(4, 12):
            for x in range(4, 12):
                d = math.hypot(x - 7.5, y - 7.5)
                if tid == 197:
                    if 2.2 <= d <= 3.8:
                        pt[y][x] = (*col, 220)
                elif d <= 3.6:
                    pt[y][x] = (*col, 235)
        put_tile(atlas, tid, pt)

    # --- UI (208..218) ---
    heart_shape = [
        "................",
        "..OOOO....OOOO..",
        ".ORRRRO..ORRRRO.",
        "ORHHRRROORRRRRRO",
        "ORHRRRRRRRRRRRRO",
        "ORRRRRRRRRRRRRRO",
        "ORRRRRRRRRRRRRRO",
        ".ORRRRRRRRRRRRO.",
        "..ORRRRRRRRRRO..",
        "...ORRRRRRRRO...",
        "....ORRRRRRO....",
        ".....ORRRRO.....",
        "......ORRO......",
        ".......OO.......",
        "................",
        "................",
    ]
    put_tile(atlas, 208, draw_sprite(heart_shape, {"O": (36, 12, 14, 255), "R": (224, 38, 46, 255), "H": (255, 172, 176, 255)}))
    half_h = make_tile()
    full_h = draw_sprite(heart_shape, {"O": (36, 12, 14, 255), "R": (224, 38, 46, 255), "H": (255, 172, 176, 255)})
    emp_h = draw_sprite(heart_shape, {"O": (36, 12, 14, 255), "R": (64, 34, 36, 200), "H": (64, 34, 36, 200)})
    for y in range(16):
        for x in range(16):
            half_h[y][x] = full_h[y][x] if x < 8 else emp_h[y][x]
    put_tile(atlas, 209, half_h)
    put_tile(atlas, 210, emp_h)

    food_shape = [
        "................",
        "........OOOOO...",
        ".......OMHHMMO..",
        "......OMHMMMMMO.",
        "......OMMMMMMMO.",
        "......OMMMMMMMO.",
        ".......OMMMMMO..",
        "......OOOMMMO...",
        ".....OBBOOOO....",
        "....OBBO........",
        "...OBBO.........",
        "..OBBBO.........",
        "..OOOO..........",
        "................",
        "................",
        "................",
    ]
    ff_full = draw_sprite(food_shape, {"O": (36, 22, 12, 255), "M": (188, 106, 44, 255), "H": (232, 158, 84, 255), "B": (242, 236, 218, 255)})
    ff_emp = draw_sprite(food_shape, {"O": (36, 22, 12, 255), "M": (58, 48, 42, 200), "H": (58, 48, 42, 200), "B": (78, 72, 66, 200)})
    ff_half = [[ff_full[y][x] if x < 8 else ff_emp[y][x] for x in range(16)] for y in range(16)]
    put_tile(atlas, 211, ff_full)
    put_tile(atlas, 212, ff_half)
    put_tile(atlas, 213, ff_emp)
    put_tile(atlas, 214, draw_sprite(blob_rows, {"H": (220, 248, 255, 255), "M": (96, 192, 246, 230), "D": (42, 124, 196, 230)}))

    # 215 SLOT, 216 SLOT_SELECTED, 217 CROSSHAIR, 218 LOGO_ANVIL
    slot = make_tile()
    for y in range(16):
        for x in range(16):
            if x == 0 or y == 0:
                slot[y][x] = (42, 42, 48, 235)
            elif x == 15 or y == 15:
                slot[y][x] = (156, 158, 168, 235)
            else:
                slot[y][x] = (86, 88, 96, 215)
    put_tile(atlas, 215, slot)

    sel = make_tile()
    for y in range(16):
        for x in range(16):
            if x in (0, 1, 14, 15) or y in (0, 1, 14, 15):
                sel[y][x] = (255, 214, 76, 255) if (x in (0, 15) or y in (0, 15)) else (255, 248, 196, 255)
    put_tile(atlas, 216, sel)

    xh = make_tile()
    for i in range(3, 13):
        xh[7][i] = xh[8][i] = xh[i][7] = xh[i][8] = (255, 255, 255, 235)
    put_tile(atlas, 217, xh)

    anvil_rows = [
        "................",
        "......GGGG......",
        "....GGGGGGGG....",
        "..HHHHHHHHHHHH..",
        ".MMMMMMMMMMMMMM.",
        "..DDDDMMMMDDDD..",
        ".....MMMMMM.....",
        ".....MMMMMM.....",
        "....MMMMMMMM....",
        "..HHHHHHHHHHHH..",
        ".MMMMMMMMMMMMMM.",
        ".DDDDDDDDDDDDDD.",
        "................",
        "................",
        "................",
        "................",
    ]
    put_tile(atlas, 218, outline_tile(draw_sprite(anvil_rows, {
        "G": (255, 156, 42, 220),
        "H": (168, 174, 186, 255),
        "M": (106, 110, 122, 255),
        "D": (62, 64, 74, 255),
    })))

    # --- DESTROY CRACKS (240..249) ---
    branches = [
        [(7, 7), (8, 8)],
        [(7, 6), (6, 8), (9, 7)],
        [(6, 5), (9, 9), (5, 9), (10, 6)],
        [(5, 4), (10, 10), (4, 9), (11, 5)],
        [(4, 3), (11, 11), (3, 10), (12, 4), (7, 9)],
        [(3, 3), (12, 12), (3, 11), (13, 4), (6, 11), (9, 4)],
        [(2, 2), (13, 13), (2, 12), (13, 3), (6, 12), (10, 3)],
        [(1, 2), (14, 13), (2, 13), (14, 2), (5, 13), (10, 2), (4, 6), (11, 8)],
        [(1, 1), (14, 14), (1, 14), (14, 1), (5, 14), (11, 1), (3, 6), (12, 8)],
        [(0, 1), (15, 14), (1, 15), (14, 0), (5, 15), (11, 0), (2, 6), (13, 8), (8, 2), (8, 13)],
    ]
    acc = set()
    for stage in range(10):
        for p in branches[stage]:
            acc.add(p)
        cr = make_tile()
        for x, y in acc:
            cr[y][x] = (18, 18, 20, 175)
        put_tile(atlas, 240 + stage, cr)

    atlas_path = os.path.join(ROOT, "assets", "textures", "atlas.tga")
    write_tga_rgba(atlas_path, atlas)
    prev = atlas.resize((1024, 1024), Image.Resampling.NEAREST)
    os.makedirs(os.path.join(ROOT, "docs"), exist_ok=True)
    prev.save(os.path.join(ROOT, "docs", "atlas_preview.png"))
    print(f"Wrote {atlas_path} ({os.path.getsize(atlas_path)} bytes)")


# Clean 5x7 (within 8x8 cell, baseline row 6, descender row 7) bitmap font for ASCII 32..126.
FONT_GLYPHS = {
    "!": ["010", "010", "010", "010", "000", "010", "000", "000"],
    '"': ["101", "101", "000", "000", "000", "000", "000", "000"],
    "#": ["01010", "11111", "01010", "01010", "11111", "01010", "00000", "00000"],
    "$": ["00100", "01111", "10100", "01110", "00101", "11110", "00100", "00000"],
    "%": ["11001", "11010", "00100", "01000", "10011", "00011", "00000", "00000"],
    "&": ["01100", "10010", "01100", "10101", "10010", "01101", "00000", "00000"],
    "'": ["01", "01", "00", "00", "00", "00", "00", "00"],
    "(": ["001", "010", "010", "010", "010", "001", "000", "000"],
    ")": ["100", "010", "010", "010", "010", "100", "000", "000"],
    "*": ["00000", "10101", "01110", "11111", "01110", "10101", "00000", "00000"],
    "+": ["00000", "00100", "00100", "11111", "00100", "00100", "00000", "00000"],
    ",": ["00", "00", "00", "00", "00", "01", "01", "10"],
    "-": ["0000", "0000", "0000", "1111", "0000", "0000", "0000", "0000"],
    ".": ["00", "00", "00", "00", "00", "11", "11", "00"],
    "/": ["00001", "00010", "00100", "01000", "10000", "00000", "00000", "00000"],
    "0": ["01110", "10011", "10101", "11001", "10001", "01110", "00000", "00000"],
    "1": ["0010", "0110", "0010", "0010", "0010", "0111", "0000", "0000"],
    "2": ["01110", "10001", "00010", "00100", "01000", "11111", "00000", "00000"],
    "3": ["11110", "00001", "01110", "00001", "00001", "11110", "00000", "00000"],
    "4": ["00010", "00110", "01010", "10010", "11111", "00010", "00000", "00000"],
    "5": ["11111", "10000", "11110", "00001", "00001", "11110", "00000", "00000"],
    "6": ["01110", "10000", "11110", "10001", "10001", "01110", "00000", "00000"],
    "7": ["11111", "00001", "00010", "00100", "01000", "01000", "00000", "00000"],
    "8": ["01110", "10001", "01110", "10001", "10001", "01110", "00000", "00000"],
    "9": ["01110", "10001", "10001", "01111", "00001", "01110", "00000", "00000"],
    ":": ["00", "11", "00", "00", "11", "00", "00", "00"],
    ";": ["00", "01", "00", "00", "01", "01", "10", "00"],
    "<": ["0001", "0010", "0100", "0010", "0001", "0000", "0000", "0000"],
    "=": ["0000", "0000", "1111", "0000", "1111", "0000", "0000", "0000"],
    ">": ["1000", "0100", "0010", "0100", "1000", "0000", "0000", "0000"],
    "?": ["01110", "10001", "00010", "00100", "00000", "00100", "00000", "00000"],
    "@": ["01110", "10001", "10111", "10111", "10000", "01110", "00000", "00000"],
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "00000", "00000"],
    "B": ["11110", "10001", "11110", "10001", "10001", "11110", "00000", "00000"],
    "C": ["01110", "10001", "10000", "10000", "10001", "01110", "00000", "00000"],
    "D": ["11110", "10001", "10001", "10001", "10001", "11110", "00000", "00000"],
    "E": ["11111", "10000", "11110", "10000", "10000", "11111", "00000", "00000"],
    "F": ["11111", "10000", "11110", "10000", "10000", "10000", "00000", "00000"],
    "G": ["01110", "10001", "10000", "10111", "10001", "01111", "00000", "00000"],
    "H": ["10001", "10001", "11111", "10001", "10001", "10001", "00000", "00000"],
    "I": ["111", "010", "010", "010", "010", "111", "000", "000"],
    "J": ["00111", "00010", "00010", "00010", "10010", "01100", "00000", "00000"],
    "K": ["10001", "10010", "11100", "10010", "10001", "10001", "00000", "00000"],
    "L": ["10000", "10000", "10000", "10000", "10000", "11111", "00000", "00000"],
    "M": ["10001", "11011", "10101", "10001", "10001", "10001", "00000", "00000"],
    "N": ["10001", "11001", "10101", "10011", "10001", "10001", "00000", "00000"],
    "O": ["01110", "10001", "10001", "10001", "10001", "01110", "00000", "00000"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "00000", "00000"],
    "Q": ["01110", "10001", "10001", "10101", "10010", "01101", "00000", "00000"],
    "R": ["11110", "10001", "10001", "11110", "10010", "10001", "00000", "00000"],
    "S": ["01111", "10000", "01110", "00001", "00001", "11110", "00000", "00000"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00000", "00000"],
    "U": ["10001", "10001", "10001", "10001", "10001", "01110", "00000", "00000"],
    "V": ["10001", "10001", "10001", "10001", "01010", "00100", "00000", "00000"],
    "W": ["10001", "10001", "10001", "10101", "11011", "10001", "00000", "00000"],
    "X": ["10001", "01010", "00100", "01010", "10001", "10001", "00000", "00000"],
    "Y": ["10001", "01010", "00100", "00100", "00100", "00100", "00000", "00000"],
    "Z": ["11111", "00010", "00100", "01000", "10000", "11111", "00000", "00000"],
    "[": ["111", "100", "100", "100", "100", "111", "000", "000"],
    "\\": ["10000", "01000", "00100", "00010", "00001", "00000", "00000", "00000"],
    "]": ["111", "001", "001", "001", "001", "111", "000", "000"],
    "^": ["00100", "01010", "10001", "00000", "00000", "00000", "00000", "00000"],
    "_": ["00000", "00000", "00000", "00000", "00000", "00000", "11111", "00000"],
    "`": ["10", "01", "00", "00", "00", "00", "00", "00"],
    "a": ["00000", "01110", "00001", "01111", "10001", "01111", "00000", "00000"],
    "b": ["10000", "10000", "11110", "10001", "10001", "11110", "00000", "00000"],
    "c": ["00000", "01110", "10000", "10000", "10001", "01110", "00000", "00000"],
    "d": ["00001", "00001", "01111", "10001", "10001", "01111", "00000", "00000"],
    "e": ["00000", "01110", "10001", "11111", "10000", "01110", "00000", "00000"],
    "f": ["0011", "0100", "1111", "0100", "0100", "0100", "0000", "0000"],
    "g": ["00000", "01111", "10001", "10001", "01111", "00001", "01110", "00000"],
    "h": ["10000", "10000", "11110", "10001", "10001", "10001", "00000", "00000"],
    "i": ["01", "00", "11", "01", "01", "11", "00", "00"],
    "j": ["001", "000", "011", "001", "001", "001", "110", "000"],
    "k": ["1000", "1000", "1001", "1110", "1010", "1001", "0000", "0000"],
    "l": ["11", "01", "01", "01", "01", "11", "00", "00"],
    "m": ["00000", "11010", "10101", "10101", "10001", "10001", "00000", "00000"],
    "n": ["00000", "11110", "10001", "10001", "10001", "10001", "00000", "00000"],
    "o": ["00000", "01110", "10001", "10001", "10001", "01110", "00000", "00000"],
    "p": ["00000", "11110", "10001", "10001", "11110", "10000", "10000", "00000"],
    "q": ["00000", "01111", "10001", "10001", "01111", "00001", "00001", "00000"],
    "r": ["0000", "1011", "1100", "1000", "1000", "1000", "0000", "0000"],
    "s": ["00000", "01111", "10000", "01110", "00001", "11110", "00000", "00000"],
    "t": ["0100", "0100", "1111", "0100", "0100", "0011", "0000", "0000"],
    "u": ["00000", "10001", "10001", "10001", "10001", "01111", "00000", "00000"],
    "v": ["00000", "10001", "10001", "10001", "01010", "00100", "00000", "00000"],
    "w": ["00000", "10001", "10001", "10101", "10101", "01010", "00000", "00000"],
    "x": ["00000", "10001", "01010", "00100", "01010", "10001", "00000", "00000"],
    "y": ["00000", "10001", "10001", "10001", "01111", "00001", "01110", "00000"],
    "z": ["00000", "11111", "00010", "00100", "01000", "11111", "00000", "00000"],
    "{": ["0011", "0100", "1100", "0100", "0100", "0011", "0000", "0000"],
    "|": ["1", "1", "1", "1", "1", "1", "0", "0"],
    "}": ["1100", "0010", "0011", "0010", "0010", "1100", "0000", "0000"],
    "~": ["00000", "01000", "10101", "00010", "00000", "00000", "00000", "00000"],
}


def build_font():
    font = Image.new("RGBA", (128, 64), (0, 0, 0, 0))
    px = font.load()
    for code in range(33, 127):
        ch = chr(code)
        rows = FONT_GLYPHS.get(ch)
        if not rows:
            continue
        gx = (code % 16) * 8
        gy = (code // 16) * 8
        for y, r in enumerate(rows[:8]):
            for x, bit in enumerate(r[:8]):
                if bit == "1":
                    px[gx + x, gy + y] = (255, 255, 255, 255)
    font_path = os.path.join(ROOT, "assets", "fonts", "font.tga")
    write_tga_rgba(font_path, font)
    bg = Image.new("RGBA", (128, 64), (24, 26, 34, 255))
    bg.alpha_composite(font)
    bg.resize((512, 256), Image.Resampling.NEAREST).save(os.path.join(ROOT, "docs", "font_preview.png"))
    print(f"Wrote {font_path} ({os.path.getsize(font_path)} bytes)")


if __name__ == "__main__":
    build_atlas()
    build_font()
