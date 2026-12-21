"""The town's church becomes the entrance of Fallout 2's Temple of Trials, whose inside are levels 1-4 (level.py).

The original map splits the entrance across scenery (upper facade and fire) and floor tiles
(steps, lower domes and braziers). Join them in Fallout's projection before fitting the entrance
to Diablo's grid. The stairs are ground so the hero can walk up to the shaded doorway.

The doorway is open and dark: its pixels belong to tiles drawn before the hero (`town.convert`), the floor behind it is dim
temple flagstones fading to black (`townart.paint_ground`). Standing on a doorway tile loads level 1 (engine: the triggers in
`txtdata\\fallout\\temple.tsv`, `FalloutTempleTriggers`); a click on the opening walks there (`FalloutTempleCursor`).
Back from level 1 the hero stands in front of it (`RETURN`).

    python3 tools/fallout/temple.py out.png   # the facade alone, 2x
"""
import struct
import sys

from PIL import Image

import frm

MAP = 'maps/artemple.map'
PIECES = ['temple0%d' % n for n in range(1, 8)] + ['firpit01', 'firpit02']
# Coordinates in the flattened art, measured from the scenery's top left.
CENTER, SILL = 339, 344
SCALE = .78
INSIDE = (14, 11, 9)
RECT = (17, 12, 32, 27)  # The ridge behind the entrance.
CLICK_SHARE = .2  # Part of a tile's diamond in the doorway that makes a click there mean the entrance: low, so only slivers at
# the doorway's edges walk to the tile behind (which the hero cannot reach) instead.
DOORWAY = [(23, 27), (24, 27), (25, 27)]  # Walkable tiles inside the opening; standing on any of them loads level 1.
THRESHOLD = (24, 27)  # Where a click on the entrance sends the hero.
RETURN = (24, 29)  # Where he stands when he comes up the stairs from level 1.
FORECOURT = (19, 28, 30, 31)  # Clear Tristram’s old walls from the steps.
FIRE_BOWLS = [(21, 31), (30, 31)]
# Original Arroyo scrub and talus flank the approach. Leave the central road and NPC clear.
SCRUB = [((16, 29), 'rock09'), ((17, 29), 'rock10'), ((18, 30), 'cac1000'),
         ((18, 32), 'tree8'), ((19, 34), 'tree9'), ((17, 33), 'tree7'),
         ((20, 34), 'rock09'), ((21, 36), 'tree9'), ((28, 35), 'rock10'),
         ((29, 34), 'tree8'), ((30, 35), 'tree7'), ((32, 32), 'tree9'),
         ((32, 29), 'cac1000'), ((32, 28), 'rock10'), ((33, 27), 'rock09')]
INTERIOR_LIGHT = [32, 20, 12, 8, 4]  # Floor behind the doorway by depth, from the doorway's own row: fading to black.


def hex_screen(tile):
    """Screen position of a Fallout hex (fallout2-ce tileToScreenXY with the origin at hex 0)."""
    column, row = 199 - tile % 200, tile // 200
    x, y = 48 * (column // 2), -12 * (column // 2)
    if column & 1:
        x += 32
    return x + 16 * row, y + 12 * row


def layout(master, f2pal):
    """The entrance's pieces where Fallout 2's map puts them: RGBA in Fallout's projection."""
    names = [line.split(';')[0].strip().lower() for line in master.read('art/scenery/scenery.lst').decode('latin1').split('\n')]
    data = master.read(MAP)
    placed = []
    for name in PIECES:
        art_id = struct.pack('>I', 2 << 24 | names.index(name + '.frm'))  # Scenery type 2, index in scenery.lst.
        at = data.find(art_id)
        if at < 32 or data.find(art_id, at + 1) != -1:
            raise SystemExit('temple: %s is not once in %s' % (name, MAP))
        tile = struct.unpack_from('>i', data, at - 28)[0]  # Object record: id, tile, x, y, sx, sy, frame, rotation, art id.
        art = frm.Frm(master.read('art/scenery/%s.frm' % name))
        f = art.dirs[0][0]
        x, y = hex_screen(tile)
        x += 16 + art.shift[0][0] + f.ox
        y += 8 + art.shift[0][1] + f.oy
        image = Image.new('RGBA', (f.w, f.h))
        image.putdata([(0, 0, 0, 0) if p == 0 else f2pal[p] + (255,) for p in f.px])
        placed.append((x - f.w // 2, y - f.h + 1, image))
    left, top = min(p[0] for p in placed), min(p[1] for p in placed)
    # artemple has no map variables. Its 100x100 roof/floor pairs start after the header.
    tiles = master.read('art/tiles/tiles.lst').decode('latin1').lower().splitlines()
    out = Image.new('RGBA', (736, 540))
    floor = data[236:236 + 100 * 100 * 4]
    for i, (_, index) in enumerate(struct.iter_unpack('>HH', floor)):
        name = tiles[index & 4095].split('.')[0]
        if not name.startswith(('tpla', 'tplb')):
            continue
        u, v = 99 - i % 100, i // 100
        x, y = 48 * u + 32 * v - 16, 24 * v - 12 * u - 8
        f = frm.Frm(master.read('art/tiles/%s.frm' % name)).dirs[0][0]
        tile = Image.new('RGBA', (f.w, f.h))
        tile.putdata([f2pal[p] + (255,) if p else (0, 0, 0, 0) for p in f.px])
        out.alpha_composite(tile, (x - left, y - top))
    for x, y, image in sorted(placed, key=lambda p: p[1] + p[2].height):
        out.alpha_composite(image, (x - left, y - top))
    return out


class Facade:
    def __init__(self, image, opening, anchor, steps):
        self.image, self.opening, self.anchor, self.steps = image, opening, anchor, steps


def facade(master, f2pal):
    """Align the foot of the portal with the existing three walkable door tiles."""
    source = layout(master, f2pal)
    flat = Image.new('RGBA', (736, 540))
    for x in range(source.width):
        flat.paste(source.crop((x, 0, x + 1, source.height)), (x, x // 4))
    src = flat.load()
    image = Image.new('RGBA', (720, 740))
    steps = Image.new('RGBA', image.size)
    opening = Image.new('L', image.size)
    ax, ay = 400, 420
    for i in range(image.width):
        dx = i - ax
        for j in range(image.height):
            dy = j - ay - dx / 2
            # Keep upright stonework vertical. Only the flight of steps slopes out toward the road.
            y = round(SILL + (dy / .74 if dy > 0 else dy / .96))
            shift = min(30, max(0, y - SILL) * .45)
            x = round(CENTER - (dx + shift) / SCALE)
            if not (0 <= x < flat.width and 0 <= y < flat.height):
                continue
            rgb = src[x, y]
            if not rgb[3]:
                continue
            edge = min(x - 60, 632 - x if y < 300 else 656 - x, y - x / 4, 524 - y)
            if y > 390:
                edge = min(edge, x - 105, 645 - x, (x - 130) * .5, (645 - x) * .5)
            if edge < 0:
                continue
            if edge < 22:
                rgb = rgb[:3] + (int(255 * edge / 22),)
            if dy > 0:
                steps.putpixel((i, j), rgb)
            elif 282 <= x <= 394 and 268 <= y <= SILL and (max(rgb[:3]) < 45 or y > 288):
                opening.putpixel((i, j), 255)
                image.putpixel((i, j), INSIDE + (255,))
            else:
                image.putpixel((i, j), rgb)
    return Facade(image, opening, (ax, ay), steps)


def ridge(canvas, art, iso, noise_field):
    """Layer weathered rock shelves over the old church footprint, tallest behind the carved face."""
    x0, _, x1, y1 = RECT
    cx, cy = iso(x1 + 1, y1 + 1)
    half = (x1 + 1 - x0) * 32
    # Fallout mountain tiles use the same staggered lattice as the town's terrain.
    texture = art.layer(art.family('mntb%03d', (1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17)))
    rock = texture.load()
    pixels = canvas.load()
    slow = noise_field(310, 18, half * 2).load()
    fast = noise_field(311, 92, half * 2).load()
    for dx in range(-half, half):
        u = dx + half
        span = half - abs(dx)
        foot = cy - 1 - abs(dx) // 2
        # The back row of upright tiles reaches 224 pixels above its north corner.
        height = min(218 + span, 495 - abs(dx + 145) * (.44 if dx < -145 else .59), span * (5 if dx < 0 else 1.8))
        height += (slow[u, 0] - 128) * .34 + (fast[u, 0] - 128) * .11
        height = min(217 + span, height)
        if dx < 0:
            height = max(height, min(290, 208 + span, span * 7))
        for h in range(int(height)):
            # Displace strata and darken the overhangs without straight terrace lines.
            v = h + (slow[u, h] - 128) * .2 + (fast[u, h] - 128) * .06
            band = v % 88
            light = .89 if dx < 0 else .69
            light *= .64 + slow[u, h] / 350
            light *= min(1, .52 + band / 21) if band < 67 else 1 + (band - 67) / 65
            light *= min(1, .6 + h / 34)
            rgb = rock[cx + dx, int(cy - h - abs(dx) * .25 + (slow[u, h] - 128) * .032)]
            pixels[cx + dx, foot - h] = tuple(int(c * light) for c in rgb) + (255,)


def origin(built, iso):
    """Where the facade's top left corner lands on the town picture."""
    sx, sy = iso(THRESHOLD[0] + 1, THRESHOLD[1] + 1)
    return round(sx - built.anchor[0]), round(sy - built.anchor[1])


def place(canvas, built, iso):
    """Pastes the facade over the building's south-west wall. Returns the doorway's pixels as their own picture, taken out of
    `canvas`: they belong to tiles drawn before the hero."""
    left, top = origin(built, iso)
    canvas.alpha_composite(built.image, (left, top))
    hole = Image.new('L', canvas.size)
    hole.paste(built.opening, (left, top))
    inside = Image.new('RGBA', canvas.size)
    inside.paste(canvas, mask=hole)
    canvas.paste((0, 0, 0, 0), mask=hole)
    return inside


def interior():
    """Floor tiles behind the doorway that show through it: {tile: brightness in percent}, darker further in."""
    x0, y0, x1, y1 = RECT
    xs = [x for x, _ in DOORWAY]
    return {(x, y1 - d): INTERIOR_LIGHT[d] for d in range(len(INTERIOR_LIGHT)) for x in range(min(xs) - 2 - d, max(xs) + 3)}


def click_tiles(inside, tile_at):
    """Tiles the mouse finds (the ground diamond under the pointer) mostly in the doorway on screen: a click there means the
    entrance."""
    alpha = inside.getchannel('A')
    left, top, right, bottom = alpha.getbbox()
    pixels = alpha.load()
    count = {}
    for y in range(top, bottom):
        for x in range(left, right):
            if pixels[x, y]:
                t = tile_at(x + .5, y + .5)
                count[t] = count.get(t, 0) + 1
    return sorted(set(DOORWAY) | {t for t, n in count.items() if n >= CLICK_SHARE * 1024})  # A diamond is 64x32: 1024 px.


def table(clicks):
    """txtdata\\fallout\\temple.tsv for the engine (FalloutTemple*): doorway triggers, click target, return position, click tiles."""
    rows = ['kind\tx\ty']
    rows += ['door\t%d\t%d' % t for t in DOORWAY]
    rows += ['target\t%d\t%d' % THRESHOLD, 'return\t%d\t%d' % RETURN]
    rows += ['click\t%d\t%d' % t for t in clicks]
    return ('\n'.join(rows) + '\n').encode()


def main():
    import os
    import convert as c
    import f2dat
    master = f2dat.Dat(os.path.join(c.GAMEDATA, 'master.dat'))
    built = facade(master, frm.load_pal(master.read('color.pal')))
    back = Image.new('RGBA', built.image.size, (70, 110, 70, 255))
    back.alpha_composite(built.steps)
    back.alpha_composite(built.image)
    back.paste((255, 0, 255, 255), built.anchor + (built.anchor[0] + 2, built.anchor[1] + 2))
    back.resize((back.width * 2, back.height * 2), Image.NEAREST).save(sys.argv[1])


if __name__ == '__main__':
    main()
