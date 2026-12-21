"""Catacombs (5-8): ruined pre-war interiors on the original collision and quest grid."""
import struct

from PIL import Image

import convert as c
import d1gfx
import level as l

# Keep blood (0-15), sprite and UI colors (128+) intact. Each light step moves
# down the same ramp. Separate dark ramps give boards and trim finer gradations.
WOOD, PLASTER, BRICK, STEEL, GLASS, RUST, TRIM = range(16, 128, 16)
HUES = ((.75, .58, .48), (1.02, .99, .92), (1.09, .73, .55), (.85, .87, .87),
        (.57, .71, .72), (.86, .49, .31), (.51, .49, .45))
TINTS = ((1.09, .96, .84), (.88, 1.03, .99), (1.12, .91, .79), (.82, .93, 1.13), (1, 1, 1))
FLOORS = {
    5: ('plk1000', 'plk2000', 'plk3000', 'plk4000'),
    6: ('carpet11', 'carpet12', 'carpet17', 'carpet18'),
    7: ('plk3001', 'plk2000', 'plk4000', 'plk1000'),
    8: ('stlflr01', 'stlflr02', 'stlflr03', 'stlflr04'),
}
STEPS = [l.step_for(i) for i in range(256)]


def shade(ramp, value):
    return ramp + STEPS[max(0, min(255, int(value)))]


def palette(base, tint):
    out = bytearray(base)
    out[48:384] = bytes(round(v * h * t) for hue in HUES for v in l.CURVE for h, t in zip(hue, tint))
    return bytes(out)


def window(x, h, grain):
    """Tall recessed steel sash, broken panes and a projecting sill."""
    dx = abs(x - 16)
    if dx > 9 or not 11 <= h <= 78:
        return None
    if h <= 14:
        return shade(TRIM, (25, 55, 75, 135)[h - 11])
    if dx == 9:
        return shade(PLASTER, (103 if x < 16 else 48) + grain)
    if dx >= 6 or h >= 75:
        return shade(TRIM, 90 if dx == 7 or h == 77 else 38)
    if dx == 0 or h % 13 < 2:
        return shade(TRIM, 72 if h % 13 == 1 else 33)
    if (x + 2 * h // 13) % 9 < 3 and h % 13 > dx + 3:
        return shade(TRIM, 19)
    return shade(GLASS, 37 + grain + (h // 13 * 17 + x // 16 * 23) % 44)


class Interior:
    def __init__(self, ts, depth):
        self.depth = depth
        self.boards = [l.flagstones(ts.floor_image(name)) for name in FLOORS[depth]]
        self.stucco = l.band(ts.master, 'adw', ts.f2pal)[56:184]
        self.bricks = l.band(ts.master, 'stab', ts.f2pal)[48:176]

    def floor(self, piece, x, y, shade_factor):
        tile, mean = self.boards[piece % 4]
        # Each hideout uses a different material, with seams in floor coordinates.
        u, v = (x + 2 * y) % 64, (x - 2 * y) % 64
        grain = tile[y - 128][x] - mean
        if self.depth == 6:
            # Frayed carpet, fine warp and weft over the original weave.
            value = 74 + grain * .56 + ((u // 2 + v // 3) % 3 - 1) * 7
            return shade(GLASS, value * shade_factor)
        if self.depth == 7:
            # Broad warehouse boards with staggered butt joints and iron nails.
            across = v % 16
            along = (u + v // 16 * 19) % 64
            value = 99 + grain * .48 + (v // 16 % 3 - 1) * 6
            if across < 2 or along < 2:
                value *= .47
            elif across < 4 or along == 2:
                value *= 1.2
            elif across in (5, 12) and along in (6, 59):
                value *= .42
            return shade(WOOD, value * shade_factor)
        if self.depth == 8:
            value = 78 + grain * .58
            if min(u, v) < 2:
                value *= .48
            elif min(u, v) < 4:
                value *= 1.3
            elif u in (6, 7, 57, 58) and v in (6, 7, 57, 58):
                value *= .62
            return shade(STEEL, value * shade_factor)
        # Continuous narrow planks across both axes of the floor diamond.
        across = (x - 2 * y) % 8
        value = 84 + (tile[y - 128][x] - mean) * .75
        value *= (0.49, .76, 1.1, 1, 1, 1, .97, .85)[across]
        return shade(WOOD, value * shade_factor)

    def wall(self, piece, x, h, style):
        # h measured from the front of the wall, 8 rows inside the diamond.
        u = x if x < 32 else 63 - x
        if h >= 85:
            return shade(TRIM, 124 if h == 85 else 44 if h == 94 else 87)
        if h < 6 or h >= 82:
            return shade(TRIM, 114 if h == 5 else 43 if h in (0, 4, 82, 84) else 70)
        col = (piece * 32 + u) % 128
        grain = l.luma(self.stucco[col][110 - h]) - 95
        if style == 'window':
            pane = window(u, h, grain)
            if pane is not None:
                return pane
        light = (1 if x < 32 else .82) * min(1, .64 + h / 46, .65 + (84 - h) / 30)
        # The lower wall takes the most wear. Use the original stucco
        # texture to break painted edges and reveal patches of bare plaster.
        wear = l.luma(self.stucco[col][60]) - 95
        if self.depth == 5 and h < 29:
            if h >= 24:
                return shade(WOOD, (43, 125, 86, 159, 53)[h - 24])
            return shade(WOOD, light * (74 + grain * .5 + (u // 8 % 2) * 12)
                         * (.46 if u % 8 == 0 else 1.48 if u % 8 == 1 else 1))
        if self.depth == 8:
            # Paired service conduits, saddle clamps and chipped safety paint.
            if h in range(63, 74):
                if u in (4, 5, 6):
                    return shade(STEEL, (59, 162, 46)[u - 4])
                return shade(TRIM if h < 68 else RUST, (36, 76, 134, 184, 48, 33, 72, 131, 175, 86, 39)[h - 63])
            if 12 <= h <= 20 and grain > -55:
                return shade(RUST if (u + h) % 16 < 8 else TRIM, 175 + grain if (u + h) % 16 < 8 else 56)
            if u in (0, 1, 30, 31) or h in (8, 24, 25, 77):
                return shade(TRIM, 115 if u == 1 or h == 24 else 52)
            return shade(STEEL, light * (91 + grain * .43 + (24 if h < 24 else 0)))
        if self.depth == 6 and h < 38:
            if h in (31, 32, 36, 37):
                return shade(TRIM, 141 if h in (32, 37) else 39)
            if grain + wear * .4 > -58:
                return shade(GLASS, light * ((165 if h > 32 else 99) + grain * .55))
        if self.depth == 7 and (u < 3 or h in (6, 7, 8, 77, 78)):
            return shade(STEEL, 135 if u == 1 and h % 16 == 4 else 72 if u == 1 or h == 8 else 37)
        if style == 'brick' or self.depth == 7:
            if h % 8 == 0 or (u + h // 8 * 8) % 16 == 0:
                return shade(TRIM, 74)
            return shade(BRICK, light * (l.luma(self.bricks[col][112 - h]) * .65 + (17 if h % 8 == 7 else 0)))
        return shade(PLASTER, light * (112 + grain * .79 + wear * .32))


# Which wall segments meet a post. The arch ends sit on the same tile
# edges as solid walls but leave the lower 56 pixels open.
POSTS = {
    20: ('', ''), 24: ('wall', ''), 32: ('', 'wall'),
    130: ('arch', ''), 133: ('', 'arch'), 137: ('arch', 'arch'),
    140: ('arch', 'wall'), 142: ('wall', 'arch'),
}


def lintel(x, y, side):
    """The same steel girder spans a pier, a passable tile and two overlays."""
    if x // 32 != side:
        return None
    h = l.wall_height(x, y) + 8
    if not 75 <= h <= 94:
        return None
    # Steel collar on the exposed end, also visible when the next
    # foreground span is cut away. Two collars meet at a full joint.
    if min(x, 63 - x) < 5:
        edge = min(x, 63 - x)
        return shade(STEEL, 145 if edge == 1 or h == 94 else 44 if edge in (0, 4) or h == 75 else 84)
    if h >= 85:
        return shade(TRIM, 124 if h == 85 else 44 if h == 94 else 87)
    if h in (75, 76, 83, 84):
        return shade(TRIM, 103 if h == 76 else 42)
    return shade(STEEL, 98 if x % 12 == 2 and h == 79 else 49 + (x * 7 + y * 3) % 12)


def store_block(ts, piece, k, data, kind):
    # Match DunFrameInfo::isFloor. Open and closed doors can have identical
    # pixels, but the bottom blocks need different in-memory encodings.
    floor = kind == 1 and k >= 8 and not (ts.sol[piece] & 5)
    entry = ts.frames.add(data, kind, k % 2 if floor else None) if data else 0
    struct.pack_into('<H', ts.min, piece * 20 + k * 2, entry)


def paint_masked(ts, piece, pixel):
    for k in range(10):
        x0, y0 = k % 2 * 32, k // 2 * 32
        data = l.block_transparent(lambda x, y: pixel(x0 + x, y0 + y)) if y0 else None
        store_block(ts, piece, k, data, 1)


def paint_post(ts, interior, piece, original):
    """Draw the pier in front of its wall returns with a new, narrower mask."""
    radius = 15
    links = POSTS[original]

    def pixel(x, y):
        side = x // 32
        u = 31 - x if not side else x - 32
        reach = (radius - u) // 2
        h = 143 + reach - y
        if u < radius and y >= 46 - reach and h >= 0:
            # Square cap, alternating masonry courses and a cast iron shoe.
            if y <= 46 + reach:
                return shade(TRIM, 129 if y == 46 + reach else 46 if y == 46 - reach else 85)
            if h < 7 or h >= 91:
                return shade(TRIM, (121 if h in (6, 90, 91) else 42 if h in (0, 5, 96) else 77) * (1 if side else .73))
            light = (.73 if not side else 1) * min(1, .7 + h / 60, .7 + (91 - h) / 40)
            grain = l.luma(interior.bricks[x][110 - h]) - 110
            if original == 20:
                if u in (0, 2, 12, 14):
                    return shade(TRIM, 125 if u in (0, 12) else 42)
                return shade(STEEL, light * (73 + grain * .32))
            if h % 7 == 0 or (u + 7 * (h // 7 + side)) % 14 == 6:
                return shade(TRIM, 78 * light)
            return shade(BRICK, light * (97 + grain * .64 + (16 if h % 7 == 6 else 0)))
        height = l.wall_height(x, y) + 8
        if links[side] == 'arch' and 75 <= height <= 94:
            return lintel(x, y, side)
        if links[side] == 'wall' and 0 <= height <= 94:
            return interior.wall(piece, x, height, 'plain')
        if l.top_edge(x) < y <= 159 - u // 2:
            shadow = .56 if u < radius + 5 or links[side] else .92
            return interior.floor(piece, x, y, shadow)
        return None

    paint_masked(ts, piece, pixel)


def paint(ts, source, interior, piece, original, style, values):
    if original in DOOR_SIDES:
        return paint_door(ts, interior, piece, DOOR_SIDES[original])
    if original in POSTS:
        return paint_post(ts, interior, piece, original)
    if original in (131, 134, 138):
        paint(ts, source, interior, piece, 8, 'plain', values)
        side = 0 if original == 131 else 1
        for y0 in (32, 64):
            data = l.block_transparent(lambda x, y: lintel(x + side * 32, y + y0, side))
            store_block(ts, piece, y0 // 16 + side, data, 1)
        return
    image, mask = source.piece_image(original)
    entries = source.pieces[original]
    if original in (28, 126, 181):
        # Join the straight wall halves at a square inside corner.
        entries = [source.pieces[4 if k % 2 else 0][k] for k in range(10)]
        image, mask = (im.copy() for im in source.piece_image(0))
        for dest, src in zip((image, mask), source.piece_image(4)):
            dest.paste(src.crop((32, 0, 64, 160)), (32, 0))
    px, opaque = image.tobytes(), mask.tobytes()
    tops = [next((y for y in range(160) if opaque[y * 64 + x]), 160) for x in range(64)]
    # Only flat full-height spans take windows.
    flat = [sum(tops[x] == l.top_edge(x) - 86 for x in range(i, i + 32)) >= 29 for i in (0, 32)]

    def color(x, y):
        v = px[y * 64 + x]
        h = l.top_edge(x) + 8 - y
        if style == 'void':
            return 0
        if v < 16 and v and style == 'blood':
            return v
        if any(flat) and h >= 0:
            side = x // 32 if all(flat) else int(flat[1])
            height = l.wall_height(x, y, side) + 8
            if height >= 0 and (side == x // 32 or y >= 128 and tops[x] >= 124):
                return interior.wall(piece, x, height, style)
        if style == 'ruin' and tops[x] < 124:
            return shade(STEEL, values[v] * 1.18)
        if tops[x] < 110 and h >= 0:
            if original in (177, 550, 552, 54, 57):
                return shade(TRIM, values[v] * 1.26)
            return shade(TRIM, 42 + values[v] * .6)
        if y >= 128:
            factor = .56 if style == 'dirty' else 1
            if any(flat):
                # Fade the contact shadow across the visible strip at the wall foot.
                height = l.wall_height(x, y, int(flat[1])) + 8
                factor *= min(1, .34 + max(0, -height) * .049)
            return interior.floor(piece, x, y, factor)
        return shade(TRIM, values[v])

    for k, entry in enumerate(entries):
        x0, y0 = k % 2 * 32, k // 2 * 32
        if entry:
            kind = entry >> 12
            data = l.encode_block(kind, lambda x, y: color(x0 + x, y0 + y),
                                  lambda x, y: opaque[(y0 + y) * 64 + x0 + x])
            store_block(ts, piece, k, data, kind)
        else:
            store_block(ts, piece, k, None, 0)


def scenery(ts, pal):
    """Use a free-standing staircase on the solid tile beside each up trigger.
    The shaft spans megatile 78 with its rim on trigger 270. A crate marks
    the adjacent blocked square in megatile 71.
    """
    import props
    nearest = l.level_nearest(pal, (TRIM, STEEL, RUST, WOOD, GLASS))
    tiles = d1gfx.Tileset(c.build_group(ts.frames.frames), ts.min, ts.til, 10)
    for name, size, anchor, pieces in (
            # Only blocked tiles of the old timber scaffolds receive furniture.
            ('boxes1', (49, 49), (7, 96), (414, 424, 334, 354)),
            ('boxes4', (44, 44), (10, 101), (416, 427, 336, 337)),
            ('mdesk1', (38, 63), (13, 82), (420, 428, 366)),
            ('stair10', (62, 108), (1, 38), (265, 557)),
            ('crate3', (37, 35), (14, 111), (248,)),
            ('ladrdwn', (82, 52), (-7, 134), (268, 269, 270, 271))):
        pic = props.picture(ts.master, ts.f2pal, name).resize(size, Image.LANCZOS)
        ink = {}
        for y in range(pic.height):
            for x in range(pic.width):
                r, g, b, a = pic.getpixel((x, y))
                if a >= 128:
                    ink[x + anchor[0], y + anchor[1]] = nearest((r * 1.25, g * 1.25, b * 1.25))
        if name == 'stair10':
            # Foot plate under the spiral, following the 2:1 floor axes.
            # Keep its shadow inside the blocked tile.
            for y in range(129, 158):
                for x in range(3, 61):
                    r = abs(x - 32) + 2 * abs(y - 143)
                    if r <= 28:
                        value = 42 if r >= 26 else 135 if r >= 23 and y <= 143 else 81
                        ink.setdefault((x, y), shade(STEEL, value))
        for pos, piece in enumerate(pieces):
            sx, sy = ((0, 0), (32, 16), (-32, 16), (0, 32))[pos] if name == 'ladrdwn' else (0, 0)
            floor, mask = (im.tobytes() for im in tiles.piece_image(piece))
            for k, entry in enumerate(tiles.pieces[piece]):
                x0, y0 = k % 2 * 32, k // 2 * 32

                def pixel(x, y):
                    x, y = x + x0, y + y0
                    return ink.get((x + sx, y + sy), floor[y * 64 + x] if mask[y * 64 + x] else None)

                if name == 'ladrdwn' and entry:
                    kind = entry >> 12
                    data = l.encode_block(kind, pixel, None)
                elif name != 'ladrdwn' and y0 + 32 > anchor[1]:
                    # Overhanging furniture needs pixels above the floor triangle.
                    kind = 1
                    data = l.block_transparent(pixel)
                else:
                    continue
                store_block(ts, piece, k, data, kind)


# Opening switches the floor piece, object frame and foreground overlay in
# separate passes. Use one coordinate system and keep the frame stationary.
DOOR_SIDES = {12: 0, 537: 0, 540: 0, 16: 1, 539: 1, 541: 1}


def doorway(u, h):
    """Steel frame shared by the wall and the overlay in front of actors."""
    if not 13 <= u <= 50 or not 0 <= h <= 72:
        return None
    edge = min(u - 13, 50 - u, 72 - h)
    if edge < 6:
        if edge == 2 and (h in (5, 33, 61) or h == 70 and u in (16, 31, 47)):
            return shade(STEEL, 155)
        return shade(STEEL, (26, 104, 78, 70, 46, 22)[edge])
    if h < 3:
        return shade(TRIM, (55, 119, 43)[h])
    return None


def paint_door(ts, interior, piece, side):
    base = 12 if side == 0 else 16

    def pixel(x, y):
        u = x if side == 0 else 63 - x
        h = 151 - u // 2 - y
        frame = doorway(u, h)
        if frame is not None:
            return frame
        if 0 <= h <= 94 and u <= 50:
            if 19 <= u <= 44 and h <= 66:
                return shade(TRIM, 19 + (66 - h) // 6)
            return interior.wall(base, x, h, 'plain')
        if l.top_edge(x) < y <= 159 - (31 - u if u < 32 else u - 32) // 2:
            return interior.floor(base, x, y, .76 if h >= -4 else 1)
        return None

    paint_masked(ts, piece, pixel)


def sliding_door(u, h, opened):
    """A recessed sliding panel. Only its leading edge remains when open."""
    if not 19 <= u <= 44 or not 3 <= h <= 66:
        return None
    if opened:
        u -= 23
        if u < 19:
            return None
    if u in (19, 20, 43, 44) or h in (3, 4, 65, 66):
        return shade(TRIM, 117 if u == 20 or h == 65 else 44)
    if 24 <= u <= 39 and 39 <= h <= 57:
        if u in (24, 39) or h in (39, 57):
            return shade(TRIM, 108 if h == 39 else 29)
        if (u - 24) % 5 == 0:
            return shade(STEEL, 84)
        return shade(GLASS, 37 + (h + u // 3) % 14)
    if 22 <= u <= 27 and 27 <= h <= 30:
        return shade(STEEL, 161 if h in (29, 30) else 42)
    if h in (8, 9, 34, 35, 60, 61):
        return shade(RUST, 118 if h % 2 else 56)
    grain = (u * 17 + h * 5 + u * h) % 23
    return shade(RUST, 65 + grain + min(16, 2 * (h - 3)))


def sprites(data, door=False):
    frames = []
    for n, (w, h, _, _) in enumerate(d1gfx.decode_sprite(data, False, 64)[0]):
        canvas = c.Canvas(w, h)
        if not door and n < 4:
            side = int(n >= 2)
            canvas.px = [lintel(i % w, i // w, side) for i in range(w * h)]
        else:
            for x in range(w):
                u = x if n % 2 == 0 else 63 - x
                for y in range(h):
                    height = 151 - u // 2 - (y + 160 - h)
                    canvas.px[y * w + x] = sliding_door(u, height, n >= 2) if door else doorway(u, height)
        frames.append(c.encode_cel_frame(canvas))
    return c.build_group(frames)


def wall_light(data, number):
    """Caged amber bulbs on the four original sconces' mounting points."""
    cx, cy = ((41, 58), (56, 58), (44, 49), (38, 49))[number - 1]
    result = []
    for frame, (w, h, _, _) in enumerate(d1gfx.decode_sprite(data, False, 96)[0]):
        canvas = c.Canvas(w, h)
        # Variants 3 and 4 face the cutaway side of the room. Their original
        # supporting wall is invisible from this side, so give them a stand.
        if number >= 3:
            for y in range(cy, h - 7):
                for x in range(-2, 3):
                    canvas.px[y * w + cx + x] = shade(STEEL, (22, 86, 62, 41, 18)[x + 2])
            for x in range(-9, 10):
                for dy in range(-4 + abs(x) // 2, 5 - abs(x) // 2):
                    canvas.px[(h - 8 + dy) * w + cx + x] = shade(TRIM, 90 if dy < -1 else 50)
        for x in range(-7, 8):
            for y in range(-13, 14):
                if abs(x) + abs(y) > 17:
                    continue
                color = shade(TRIM, 115 if x == -6 or y == -12 else 45)
                if abs(x) <= 5 and abs(y) <= 10:
                    color = shade(RUST, 118 if y < 0 else 76)
                if abs(x) <= 4 and abs(y) <= 7:
                    color = 208 + abs(x) + int(frame in (2, 6)) + abs(y) // 4
                    if x in (-3, 3) or y in (-4, 4):
                        color = 219
                canvas.px[(cy + y) * w + cx + x] = color
        result.append(c.encode_cel_frame(canvas))
    return c.build_group(result)


def convert(mpq, master, f2pal):
    for depth in FLOORS:
        convert_interior(mpq, master, f2pal, depth)


def convert_interior(mpq, master, f2pal, depth):
    ts = l.Tileset(mpq, master, f2pal, 'l2data', 'l2', 'l2_1.pal', 10)
    source = d1gfx.Tileset(mpq.read(ts.prefix + '.cel'), ts.min, ts.til, 10)
    base = mpq.read(ts.prefix + '_1.pal')
    values = [l.luma(base[i:i + 3]) for i in range(0, 768, 3)]
    interior = Interior(ts, depth)
    ts.frames = l.Frames([])
    # Megatiles are one-based. Replace projecting tombs with straight wall
    # variants while retaining every piece ID, including quest and door swaps.
    styles = {}
    for mega in range(1, ts.first_mega + 1):
        template, style = mega, 'plain'
        if mega in (80, 81, 82, 124, 125, 132, 133, 140, 84, 85, 86, 126, 127, 136, 137, 141):
            template = 1 if mega in (80, 81, 82, 124, 125, 132, 133, 140) else 2
            style = 'brick' if mega in (81, 85, 125, 127, 133, 136) else 'window'
        elif 10 <= mega <= 16 or 143 <= mega <= 149:
            # Tall black filler would hide the front wall and nearby actors.
            template, style = 3, 'void'
        elif 19 <= mega <= 32:
            template = 1 if mega in (19, 20, *range(23, 29)) else 2
            style = 'brick' if mega in (20, 22, 25, 30) else 'window'
        elif 52 <= mega <= 67:
            style = 'dirty'
        elif mega in (68, 69, 70, 73, 74, 75, 79, 108, 109, 110, 111):
            style = 'blood'
        elif 116 <= mega <= 119:
            template = 1 if mega <= 117 else 2
        elif mega in (95, 101, 104, 134, 135, 138, 139):
            template = 3
        elif mega == 83:
            template = 6
        elif mega == 87:
            template = 8
        elif mega in (71, 72, 76, 77, 78, 158, 159, 160):
            template = 3
        elif 80 <= mega <= 91 or 95 <= mega <= 106 or 116 <= mega <= 142:
            style = 'ruin'
        for pos in range(4):
            piece = struct.unpack_from('<H', ts.til, (mega - 1) * 8 + pos * 2)[0]
            original = struct.unpack_from('<H', ts.til, (template - 1) * 8 + pos * 2)[0]
            surface = style
            if style == 'window' and pos != (2 if template == 1 else 1):
                surface = 'plain'
            styles.setdefault(piece, (original, surface))
    for piece in range(ts.first_piece):
        original, style = styles.get(piece, (piece, 'plain'))
        if piece in (21, 25):
            original = 9  # Drop a stray column of the old pillar.
        if piece in (2, 5, 171, 186):
            style = 'window'
        paint(ts, source, interior, piece, original, style, values)
    scenery(ts, palette(base, TINTS[0]))
    if depth != 5:
        # Only the frame dictionary and the references into it vary.
        prefix = ts.prefix + '_' + str(depth)
        c.write(prefix + '.cel', c.build_group(ts.frames.frames))
        c.write(prefix + '.min', bytes(ts.min))
        return
    ts.save()
    c.write(ts.prefix + 's.cel', sprites(mpq.read(ts.prefix + 's.cel')))
    doors = 'objects\\l2doors.cel'
    c.write(doors, sprites(mpq.read(doors), door=True))
    for n in range(1, 5):
        path = 'objects\\wtorch%d.cel' % n
        c.write(path, wall_light(mpq.read(path), n))
    for n, tint in enumerate(TINTS, 1):
        path = ts.prefix + '_%d.pal' % n
        c.write(path, palette(mpq.read(path), tint))
