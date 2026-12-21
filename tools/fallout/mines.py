"""The mine and nuclear waste repository. Keep L3's 560 piece IDs, collision, silhouettes and trigger coordinates.
Fallout CA walls and cave tiles supply rock and grit. Original relief is a shading and occlusion
map, including the river banks and the hollows beneath the scaffolding.
"""
from functools import lru_cache

from PIL import Image, ImageFilter

import convert as c
import d1gfx
import level as l
import props
from catacombs import shade, store_block


DIRT, ROCK, GLOW, RUST, STEEL, GOLD = range(32, 128, 16)
HUES = ((1.02, .87, .68), (.96, .88, .82), (.56, 1.35, .29),
        (1.11, .58, .34), (.92, .99, 1.03), (1.29, .96, .37))
# Amber haulage tunnels, cold seepage, rusting depot, blue steel containment.
TINTS = ((1.10, .97, .82), (.83, 1, 1.10), (1.04, .94, .87), (.78, .97, 1.16))


def palette(base, tint, spring=None):
    out = bytearray(base)
    # Only slots 1..31 cycle and change during purification. Keep the banks
    # the same muted turquoise on both sides of the transition.
    hues = list(HUES)
    low, high = (24, 106, 30), (153, 241, 53)
    if tint == TINTS[1]:
        low, high = (15, 103, 33), (110, 231, 66)
    elif tint == TINTS[3]:
        low, high = (12, 106, 47), (110, 242, 98)
    if spring:
        # The Pump Intake has its own purification palettes.
        low, high = (50, 154, 22), (179, 255, 70)
        tint = (1, 1, 1)
        hues[(GLOW - DIRT) // 16] = (.51, 1.04, .91)
        if spring == 'pwater':
            low, high = (15, 72, 115), (125, 222, 237)
    for i in range(1, 32):
        level = (15 - abs(i - 16)) / 15
        out[3*i:3*i+3] = bytes(round(a + (b - a) * level) for a, b in zip(low, high))
    out[96:384] = bytes(min(255, round(v * h * t)) for hue in hues for v in l.CURVE for h, t in zip(hue, tint))
    return bytes(out)


# Fallout scenery with center x, baseline and width within the 64x160
# piece. Only solid tiles get substantial freestanding obstacles.
SCENERY = {
    183: [('track01', 32, 159, 58), ('minecrt1', 32, 148, 55)],
    187: [('barrel6', 19, 143, 32), ('barrel7', 43, 155, 33)],
    191: [('track03', 32, 160, 60), ('minecrt2', 32, 148, 60)],
    193: [('crate2', 30, 147, 44)],
    195: [('minecrt3', 32, 147, 59)],
    197: [('barrel6', 36, 148, 31)],
    211: [('garpipe3', 33, 146, 57)],
    212: [('barrel2', 30, 146, 36)],
    213: [('radsign1', 28, 149, 35)],
    227: [('crate1', 29, 145, 44), ('crate2', 33, 115, 36)],
    229: [('minecrt1', 32, 150, 56)],
    243: [('flamp3', 22, 145, 30), ('barrel7', 42, 150, 33)],
    269: [('garpipe3', 30, 149, 55)],
    270: [('garpipe2', 38, 152, 25)],
    271: [('crate2', 30, 145, 49)],
    273: [('barrel2', 26, 148, 27)],
    275: [('minecrt1', 32, 149, 57)],
    289: [('flamp2', 30, 147, 34)],
    290: [('barrel6', 25, 148, 27)],
    291: [('radsign1', 39, 144, 33)],
    293: [('minecrt2', 32, 150, 60)],
    295: [('crate1', 33, 148, 45)],
}
# Wall dressing, including the two return stairs and the mine tunnel down.
WALLS = {
    247: [('garpipe3', 26, 139, 50)],
    322: [('radsign1', 43, 129, 35)],
    319: [('garpipe2', 42, 127, 19), ('wire02', 53, 109, 16)],
    35: [('-cavbrac1', 46, 95, 35), ('mblight2', 49, 99, 13)],
    31: [('cavbrac1', 18, 94, 36), ('wire02', 15, 110, 16)],
    343: [('-mbpipe1', 45, 130, 36)],
    251: [('-garpipe3', 38, 139, 50)],
    312: [('cavbrac1', 22, 98, 44)],
    332: [('radsign1', 25, 134, 31)],
    344: [('mblight2', 42, 91, 13)],
    396: [('cavbrac1', 22, 98, 44), ('mblight1', 17, 91, 15)],
    400: [('-cavbrac1', 42, 98, 44), ('mblight2', 47, 91, 15)],
    165: [('mblight1', 12, 72, 17)],
    161: [('radsign1', 21, 136, 33)],
    169: [('mblight2', 52, 99, 18)],
    547: [('mblight2', 49, 88, 17), ('ladder', 47, 144, 20)],
}
REPLACE = {*range(52, 68), *range(74, 84)}


# Deeper down the rail sidings serve the containment tanks. Every drum,
# sign, tank and patch of spilled material is from Fallout 2's scenery.
DRUMS = [('barrel6', 18, 139, 34), ('barrel7', 44, 137, 32), ('barrel6', 32, 155, 34)]
WASTE = {
    183: [('radsign1', 20, 128, 40), *DRUMS],
    187: [('gektank2', 31, 150, 56)],
    191: [('barrel4', 15, 139, 28), ('barrel7', 43, 150, 36)],
    193: [('radsign1', 29, 148, 40)],
    195: DRUMS,
    197: [('barrel7', 20, 141, 33), ('barrel6', 44, 155, 34)],
    211: [('gektank1', 32, 147, 62)],
    212: [('gektank3', 29, 144, 57)],
    227: [('gektank4', 30, 147, 56)],
    229: DRUMS,
    243: [('gektank5', 32, 148, 62)],
    269: [('gektank3', 32, 149, 58)],
    270: DRUMS,
    271: [('radsign1', 35, 148, 40)],
    273: [('barrel4', 30, 146, 34)],
    275: DRUMS,
    289: [('gektank4', 31, 147, 60)],
    290: [('gektank2', 36, 144, 55)],
    293: DRUMS,
    295: [('barrel7', 30, 148, 38)],
    31: [('garpipe2', 16, 136, 22), ('mblight1', 16, 83, 13)],
    35: [('-garpipe1', 47, 105, 34), ('wire02', 53, 125, 16)],
    247: [('radsign1', 24, 133, 37)],
    251: [('-garpipe3', 38, 139, 50)],
    396: [('garpipe3', 27, 139, 49)],
    400: [('radsign1', 40, 121, 37), ('mblight2', 47, 70, 14)],
}


def prop_ink(ts, waste, containment):
    layout = {**WALLS, **SCENERY,
              521: [('radsign1', 32, 132, 32)], 526: [('radsign1', 30, 132, 31)]}
    if not waste:
        layout[31] = [*layout[31], ('drock3', 18, 147, 30)]
        layout[396] = [*layout[396], ('rock05', 22, 151, 34)]
        layout[322] = [('minesign', 46, 136, 29)]
        layout[169] = [('cavbrac4', 42, 102, 41), *layout[169]]
    if waste:
        layout.update(WASTE)
        # Both stair variants have a solid shoulder on the left. Keep this
        # marker non-radioactive, even when it identifies a waste depot.
        for shoulder in (169, 547):
            marker = ('gektank1', 29, 151, 53) if containment else ('radsign1', 29, 145, 43)
            layout[shoulder] = [*layout[shoulder], marker]
        if containment:
            layout[35] = [('-gekpipe1', 42, 94, 41), ('mblight2', 49, 121, 13)]
            layout[251] = [('-gekpipe1', 39, 110, 48), ('-garpipe3', 48, 143, 30)]
            for piece, tank in ((187, 1), (211, 2), (212, 4), (227, 3), (243, 5), (269, 1), (289, 2), (290, 3)):
                layout[piece] = [('gektank%d' % tank, 32, 151, 62)]

    @lru_cache(None)
    def image(name, w):
        pic = props.picture(ts.master, ts.f2pal, name)
        pic = pic.resize((w, round(pic.height * w / pic.width)), Image.LANCZOS)
        ink = {}
        for y in range(pic.height):
            for x in range(w):
                r, g, b, a = pic.getpixel((x, y))
                if a < 128:
                    continue
                value = l.luma((r, g, b)) * 1.52
                if name.startswith('mblight') and r > 122 and r > b:
                    ramp, value = GOLD, min(190, r * 1.22)
                elif name in ('barrel6', 'barrel7') and r > 69 and g > 55 and b < 42:
                    # Lift the faded yellow radiation trefoil background.
                    value = min(191, value * 1.55)
                    ramp = GOLD
                elif name in ('barrel7', 'goop03') and g > 1.28 * r and g > 1.4 * b:
                    value = min(191, 38 + g * (.64 if name == 'goop03' else 1.23))
                    ramp = GLOW
                elif r > 1.46 * g:
                    ramp = RUST
                elif r > 1.9 * b and g > 1.65 * b:
                    ramp = GOLD
                elif r > b * 1.15:
                    ramp = DIRT
                else:
                    ramp = STEEL
                ink[x - w // 2, y - pic.height] = shade(ramp, value)
        return ink

    def overlay(piece):
        out = {}
        group = layout.get(piece, ())
        if any(name == 'barrel7' for name, *_ in group):
            group = [('goop03', 32, 156, 51), *group]
        for name, cx, bottom, w in group:
            for (dx, dy), v in image(name, w).items():
                x, y = dx + cx, dy + bottom
                if 0 <= x < 64 and 32 <= y < 160:
                    out[y * 64 + x] = v
        # Give each cage lamp a localized reflection on the rock behind it.
        lamps = [(cx, bottom - w) for name, cx, bottom, w in group if name.startswith('mblight')]
        return out, lamps
    return overlay


def rail_layout(src):
    # The game's 2x2 stalactite clusters have a fixed footprint. Rail ends
    # terminate around the cars, never at the edge of a random neighbor.
    rails = {}
    for first in (55, 63):
        for my, row in enumerate(((first + 2, first + 3), (first + 1, first))):
            for mx, mega in enumerate(row):
                for pos, piece in enumerate(src.megas[mega - 1]):
                    rails[piece] = (2 * mx + pos % 2, 2 * my + pos // 2)
    return rails


def rail(x, y, color):
    # Axes run along and across the sleepers, measured in screen pixels.
    if not 4 <= x <= 119 or abs(y) > 16:
        return color
    if 8 <= abs(y) <= 11:
        return shade(STEEL, (43, 149, 83, 37)[abs(y) - 8])
    if 1 <= x % 14 <= 6:
        return shade(RUST, (51, 82, 72, 66, 47, 29)[x % 14 - 1])
    return color


def irradiate(painted, mask, depth, ink):
    # A bright meniscus and diffuse green reflection on the river bank.
    # The opaque river itself retains its original cycling color indices.
    sources = bytes(255 if v is not None and (0 < v < 32 or GLOW <= v < GLOW + 16) else 0
                    for v in painted)
    if 255 not in sources:
        return
    water = Image.frombytes('L', (64, 160), sources)
    rim = water.filter(ImageFilter.MaxFilter(5)).tobytes()
    halo = water.filter(ImageFilter.GaussianBlur(7 if depth else 5)).tobytes()
    for i, v in enumerate(painted):
        if not v or not mask[i] or sources[i] or i in ink:
            continue
        spill = halo[i]
        if rim[i] or spill > (7 if depth else 14):
            reflected = l.CURVE[v % 16] * .68 + min(60, spill * .38)
            painted[i] = shade(GLOW, reflected * (.44 if rim[i] else 1))


def cave_walls(ts):
    """Sample intact Fallout cave faces, including their irregular foot and shadows.

    CA panels are 32 pixels wide. Shear each column from Fallout's shallower
    isometric slope to our 2:1 grid. The next piece starts one panel further
    along the same face, so adjacent pieces can share its silhouette.
    """
    runs = []
    for names in ((1, 3), (5, 7), (9, 11), (38, 40), (42, 44), (46, 1)):
        columns = []
        for n in names:
            image = props.picture(ts.master, ts.f2pal, 'walls/ca%03d' % n)
            for x in range(image.width):
                pixels = image.crop((x, 0, x + 1, image.height))
                columns.append([l.luma(rgb[:3]) if rgb[3] else None for rgb in pixels.getdata()])
        runs.append(columns)

    def sample(mega, pos, x, y):
        # The two faces meet at the back for concave bends and the front
        # for convex bends. Flip along the joint, leaving their bases level.
        u = x + (0, 32, -32, 0)[pos]
        v = y + (0, 16, 16, 32)[pos]
        panel_index = mega
        if mega in (10, 69, 88, 94, 110, 112):
            u = 63 - u
        elif mega in (11, 87, 93):
            panel_index += int(u >= 32)
            u = min(u, 63 - u)
        elif mega == 12:
            panel_index += int(u >= 32)
            u = max(u, 63 - u)
        panel = runs[panel_index % len(runs)]
        column = panel[u % len(panel)]
        h = v + u // 2
        if h < 57:
            return 8
        k = (h - 57) * 114 // 95 + (31 - u % 32) // 4
        if k >= len(column):
            return None
        light = column[k]
        if light is None:
            return 9 if k < 15 else None
        return light * min(1.11, .38 + (h - 57) / 30)

    return sample


def paint(ts, src, values, waste, containment=False):
    wall = cave_walls(ts)
    floors = [l.flagstones(ts.floor_image(name)) for name in
              ('cav1000', 'cav1001', 'cav1002', 'cav1003', 'cav1004',
               'cav4006', 'cav1007', 'cav1008', 'cav1009', 'cav4004')]
    rock = [l.flagstones(ts.floor_image('cavb00%d' % n)) for n in (1, 2, 5)]
    overlay = prop_ink(ts, waste, containment)
    # Continuous four-tile pads underneath the machinery. Never replace
    # river banks, isolated generic floor variants or crossing tiles.
    pads = {mega for mega, pieces in enumerate(src.megas, 1)
            if mega in REPLACE and any(p in WASTE for p in pieces)}
    grating, grate_mean = l.flagstones(ts.floor_image('grt2000'))
    rails = rail_layout(src)
    megas = {}
    for mega, pieces in enumerate(src.megas, 1):
        for pos, piece in enumerate(pieces):
            megas.setdefault(piece, (mega, pos))
    for piece in range(ts.first_piece):
        mega, pos = megas[piece]
        replace = mega in REPLACE
        ground, mean = floors[(piece * 7 + piece // 4) % len(floors)]
        cliff, average = rock[piece % len(rock)]
        ink, lamps = overlay(piece)
        if ink and not ts.sol[piece] & 1:
            raise ValueError('Mine prop on walkable tile %d' % piece)
        original = src.megas[6][pos] if replace else piece
        pixels, mask = (im.tobytes() for im in src.piece_image(original))
        solid = ts.sol[piece] & 1
        cave = mega in (9, 10, 11, 12, 68, 69, 85, 87, 88, 91, 93, 94, 109, 110, 112)
        face = 130 <= mega <= 152
        stairs = piece in (170, 177, 179, 180, 181, 548, 555, 557, 558)
        open_floor = mega in (7, 106, 107, 108) or replace
        painted = [None] * len(mask)
        for i, opaque in enumerate(mask):
            if not opaque:
                continue
            x, y = i % 64, i // 64
            v = pixels[i]
            value = values[v]
            rock_light = wall(mega, pos, x, y) if cave else None
            if rock_light is not None:
                # Keep the original CA strata. Iron oxide in the bright seams,
                # cool shadows and highlights on the fractured faces.
                grain = cliff[y % 32][x] - average
                light = (rock_light - 54) * 1.17 + 53 + grain * .23
                ramp = ROCK
                if rock_light > 89 and grain > 4:
                    ramp = STEEL if containment else DIRT if waste else RUST
                painted[i] = shade(ramp, light)
            elif v < 32:
                painted[i] = v
            elif y > l.top_edge(x) and (replace or not solid or face and value > 32):
                brightness = 70 + .90 * (ground[y - 128][x] - mean) + .32 * (cliff[y - 128][x] - average)
                factor = .93 + value / 550 if open_floor else min(1.07, .19 + value / 60)
                if replace and solid:
                    factor *= min(1, .34 + ((x - 32) / 33) ** 2 + ((y - 144) / 14) ** 2)
                painted[i] = shade(DIRT, brightness * factor)
                if waste and (mega in pads or (containment and mega in (48, 49, 153, 154))):
                    painted[i] = shade(STEEL, ((87 if containment else 66) + 1.15 * (grating[y - 128][x] - grate_mean)) * factor)
                    u = pos % 2 * 32 + x // 2 + y - 144
                    w = pos // 2 * 32 - x // 2 + y - 112
                    edge = min(u, w, 63 - u, 63 - w)
                    if edge in (0, 5):
                        painted[i] = shade(STEEL, 30)
                    elif 1 <= edge <= 4:
                        if containment:
                            painted[i] = shade(GOLD, 164 if (u + w) % 12 < 6 else 23)
                        else:
                            painted[i] = shade(RUST, 139 if edge == 1 else 77)
                    elif min(u % 32, w % 32) == 0:
                        painted[i] = shade(STEEL, 38)
                    elif u % 32 in (7, 24) and w % 32 in (7, 24):
                        painted[i] = shade(STEEL, 156)
                if piece in rails and not waste:
                    u, w = rails[piece]
                    painted[i] = rail(u * 32 + x // 2 + y - 144, w * 32 - x // 2 + y - 192, painted[i])
            elif face:
                painted[i] = shade(RUST if 64 <= v < 80 else STEEL, value * 1.66)
            elif stairs and (piece in (170, 548) or y < 70):
                painted[i] = shade(GOLD if v < 112 else STEEL, value * 1.85)
            else:
                grain = cliff[y % 32][x] - average
                painted[i] = shade(STEEL if v >= 112 or v < 64 else ROCK, value * (1 if v >= 112 else 1.35) + grain * min(.42, value / 120))
        # Steel reinforcement on the mine tunnel. The arch follows the existing
        # opening across three pieces. Index 167 is the descent trigger.
        if piece in (161, 165, 167):
            ox, oy = {161: (-64, 32), 165: (0, 0), 167: (-32, 16)}[piece]
            for i, v in enumerate(painted):
                if v is None:
                    continue
                x, y = i % 64 + ox, i // 64 + oy
                # Front face of tunnel runs down-left from piece 165.
                dist = y + x // 2
                if 58 <= dist <= 70 and -24 <= x <= 9:
                    painted[i] = shade(STEEL, 116 if dist in (59, 68) else 38)
                    if 60 <= dist < 68:
                        painted[i] = shade(GOLD, 151 if (x + y) % 8 < 4 else 19)
        for cx, cy in lamps:
            for y in range(max(0, cy - 32), min(160, cy + 33)):
                for x in range(max(0, cx - 21), min(64, cx + 22)):
                    i = y * 64 + x
                    v = painted[i]
                    if not v or v < 32 or i in ink:
                        continue
                    strength = 1 - ((x - cx) / 21) ** 2 - ((y - cy) / 32) ** 2
                    if strength > 0:
                        light = l.CURVE[v % 16] + strength ** 2 * 72
                        painted[i] = shade(GOLD if strength > .67 else DIRT, light)
        for i, v in ink.items():
            painted[i] = v
        if 55 <= piece <= 160 or ink:
            irradiate(painted, mask, waste, ink)
        for k, entry in enumerate(src.pieces[original]):
            bx, by = k % 2 * 32, k // 2 * 32

            def color(x, y):
                return painted[(by + y) * 64 + bx + x]

            if ink:
                data = l.block_transparent(color) if any(color(x, y) is not None for x in range(32) for y in range(32)) else None
                store_block(ts, piece, k, data, 1)
            elif entry:
                kind = entry >> 12
                store_block(ts, piece, k, l.encode_block(kind, color, lambda x, y: color(x, y) is not None), kind)
            else:
                store_block(ts, piece, k, None, 0)


def convert(mpq, master, f2pal, cmap):
    ts = l.Tileset(mpq, master, f2pal, 'l3data', 'l3', 'l3_1.pal', 10)
    src = d1gfx.Tileset(mpq.read(ts.prefix + '.cel'), ts.min, ts.til, 10)
    ts.frames = l.Frames([])
    base = mpq.read(ts.prefix + '_1.pal')
    values = [l.luma(base[i:i + 3]) for i in range(0, 768, 3)]
    paint(ts, src, values, False)
    ts.save()
    ts.frames = l.Frames([])
    ts.min = bytearray(mpq.read(ts.prefix + '.min'))
    paint(ts, src, values, True)
    c.write(ts.prefix + '_waste.cel', c.build_group(ts.frames.frames))
    c.write(ts.prefix + '_waste.min', bytes(ts.min))
    ts.frames = l.Frames([])
    ts.min = bytearray(mpq.read(ts.prefix + '.min'))
    paint(ts, src, values, True, containment=True)
    c.write(ts.prefix + '_containment.cel', c.build_group(ts.frames.frames))
    c.write(ts.prefix + '_containment.min', bytes(ts.min))
    for i, tint in enumerate(TINTS, 1):
        path = ts.prefix + '_%d.pal' % i
        c.write(path, palette(mpq.read(path), tint))
    for suffix in ('pfoul', 'pwater'):
        path = ts.prefix + suffix + '.pal'
        c.write(path, palette(mpq.read(path), TINTS[0], suffix))
    door = 'objects\\l3doors.cel'
    frames = []
    for w, h, px, mask in d1gfx.decode_sprite(mpq.read(door), False, 64)[0]:
        canvas = c.Canvas(w, h)
        canvas.px = [shade(RUST if 64 <= v < 80 else STEEL, values[v] * 1.66) if a else None for v, a in zip(px, mask)]
        frames.append(c.encode_cel_frame(canvas))
    c.write(door, c.build_group(frames))
