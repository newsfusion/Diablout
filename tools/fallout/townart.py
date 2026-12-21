"""Prerendered Fallout town.

The town is static, so it is composed as one picture with Fallout's art, then cut for the engine:
one 64x32 ground frame per tile (fgrnd.cel) and one upright column per tile (fcols.cel).
This keeps continuous ground and roofs, which the engine's limit of 1379 reusable pieces cannot express.
"""
import math
import random

from PIL import Image, ImageChops, ImageDraw, ImageFilter

import frm
import level

TILES = 96
GROUND_TILES = 112  # Include the visible margin. Matches FalloutDrawTownTile.
W = GROUND_TILES * 64
TOP = 256  # Room above the map for the tallest building at its north corner.
H = GROUND_TILES * 32 + TOP + 32
S = 8  # Mask pixels per tile.
COLUMN = 256
LATTICE = ((48, -12), (32, 24))  # Fallout's floor grid in screen pixels.
AFFINE = (S / 64, S / 32, S * (-W / 128 - TOP / 32), -S / 64, S / 32, S * (W / 128 - TOP / 32))
ASPHALT = ['road02'] * 40 + ['road34', 'road35', 'road36', 'road37', 'road38', 'road39']  # Plain tiles, now and then a crack.
MARK = (160, 134, 54)  # Faded yellow center line.
DASH, DASH_PERIOD, DASH_HALF = 1.0, 2.5, 0.065  # In tiles.
SHADOW = (60, -10)  # Screen offset of a shadow per 100 pixels of height: the sun stands in the west.


def iso(x, y):
    """Screen position of the north corner of tile (x, y); fractions of a tile work too."""
    return (x - y) * 32 + W // 2, (x + y) * 16 + TOP


def tile_at(sx, sy):
    """The tile whose ground diamond holds screen point (sx, sy)."""
    u, v = (sx - W // 2) / 32, (sy - TOP) / 16
    return math.floor((u + v) / 2), math.floor((v - u) / 2)


def tile_hash(x, y, salt=0):
    return ((x * 73856093) ^ (y * 19349663) ^ (salt * 83492791)) >> 3 & 0xFFFF


class Art:
    def __init__(self, master, f2pal):
        self.master, self.f2pal, self.cache = master, f2pal, {}

    def tile(self, name):
        if name not in self.cache:
            f = frm.Frm(self.master.read('art/tiles/%s.frm' % name)).dirs[0][0]
            image = Image.new('RGBA', (f.w, f.h))
            image.putdata([(0, 0, 0, 0) if p == 0 else self.f2pal[p] + (255,) for p in f.px])
            self.cache[name] = image
        return self.cache[name]

    def family(self, prefix, numbers):
        return [prefix % n for n in numbers]

    def plain(self, names):
        """The tiles of a family without paint or a shaped edge: those closest to its median brightness, with no bright marks."""
        names = [n for n in names if 'art/tiles/%s.frm' % n in self.master.entries]
        stats = []
        for name in names:
            opaque = [p[:3] for p in self.tile(name).getdata() if p[3]]
            if len(opaque) < 1500:
                continue
            brightness = sorted(sum(p) for p in opaque)
            stats.append((brightness[len(brightness) // 2], brightness[len(brightness) * 98 // 100], name))
        stats.sort()
        median = stats[len(stats) // 2][0]
        keep = [name for mid, top, name in stats if abs(mid - median) < 20 and top < mid + 150]
        return keep or [stats[len(stats) // 2][2]]

    def layer(self, names, base=None):
        """A full-size texture, tiled on Fallout's own floor lattice so that its seams match."""
        names = [n for n in names if 'art/tiles/%s.frm' % n in self.master.entries]
        if not names:
            raise SystemExit('townart: none of the requested floor tiles exist')
        first = self.tile(names[0]).convert('RGB').resize((1, 1), Image.BOX).getpixel((0, 0))
        out = Image.new('RGB', (W, H), base or first)
        (ax, ay), (bx, by) = LATTICE
        n = (W + H) // 28
        for i in range(-n, n):
            for j in range(-n, n):
                x, y = W // 2 + i * ax + j * bx, H // 2 + i * ay + j * by
                if -100 < x < W and -60 < y < H:
                    image = self.tile(names[tile_hash(i, j) % len(names)])
                    out.paste(image, (x, y), image)
        return out

    def plates(self, ground, names, wanted):
        """Whole floor plates on Fallout's own lattice, wherever `wanted(tile, hash)` agrees: no plate is cut by a tile border."""
        (ax, ay), (bx, by) = LATTICE
        n = (W + H) // 28
        for i in range(-n, n):
            for j in range(-n, n):
                x, y = W // 2 + i * ax + j * bx, H // 2 + i * ay + j * by
                if -100 < x < W and -60 < y < H:
                    image = self.tile(names[tile_hash(i, j) % len(names)])
                    cx, cy = (x + image.width / 2 - W / 2) / 32, (y + image.height / 2 - TOP) / 16
                    if wanted((math.floor((cx + cy) / 2), math.floor((cy - cx) / 2)), tile_hash(i, j, 3)):
                        ground.paste(image, (x, y), image)


def noise_field(seed, cells, size):
    rng = random.Random(seed)
    image = Image.new('L', (cells, cells))
    image.putdata([rng.randrange(256) for _ in range(cells * cells)])
    return image.resize((size, size), Image.BICUBIC)


NOISE_SIZE = GROUND_TILES * S
NOISE = ImageChops.blend(noise_field(1, 24, NOISE_SIZE), noise_field(2, 96, NOISE_SIZE), 0.45)


def new_mask():
    return Image.new('L', (NOISE_SIZE, NOISE_SIZE), 0)


def tiles_mask(tiles):
    mask = new_mask()
    draw = ImageDraw.Draw(mask)
    for x, y in tiles:
        draw.rectangle((x * S, y * S, x * S + S - 1, y * S + S - 1), fill=255)
    return mask


def soft(mask, blur=10.0, rough=0.55, gate=128):
    """Organic edge: blurred, pushed around by noise, then thresholded into a narrow ramp."""
    m = mask.filter(ImageFilter.GaussianBlur(blur))
    m = Image.blend(m, ImageChops.multiply(m, NOISE.point(lambda v: min(255, v * 2))), rough)
    return m.point(lambda v: max(0, min(255, (v - gate) * 12 + 128)))


def to_screen(mask):
    return mask.transform((W, H), Image.AFFINE, AFFINE, Image.BILINEAR)


def shade(image, percent):
    return image.point(lambda v: min(255, v * percent // 100))


def colored_noise(dark, light, cells=64):
    field = ImageChops.blend(noise_field(7, cells, 2048), noise_field(8, cells * 8, 2048), 0.5).point(lambda v: max(0, min(255, (v - 64) * 2))).resize((W, H), Image.BILINEAR)
    return Image.merge('RGB', [field.point(lambda v, a=a, b=b: a + (b - a) * v // 255) for a, b in zip(dark, light)])


def grain(seed, cells, strength):
    """Fine noise over the whole picture, around 128."""
    rng = random.Random(seed)
    image = Image.new('L', (cells, cells))
    image.putdata([rng.randrange(256) for _ in range(cells * cells)])
    return image.resize((W, H), Image.BICUBIC).point(lambda v: 128 + int((v - 128) * strength))


def chipped(mask, blur, grain_field, gate=128):
    """A crisp shape with a broken edge: chunks of a few pixels are missing or stick out."""
    blurred = mask.filter(ImageFilter.GaussianBlur(blur))
    m = ImageChops.add(blurred, grain_field, 1, -128).point(lambda v: max(0, min(255, (v - gate) * 10 + 128)))
    return ImageChops.darker(m, blurred.point(lambda v: 255 if v > gate // 3 else 0))  # The grain alone starts nothing far from the shape.


def road_masks(roads):
    """One crisp screen mask per road: straight stretches along the map, round bends."""
    out = []
    for width, points in roads:
        mask = Image.new('L', (W, H), 0)
        draw = ImageDraw.Draw(mask)
        h = width / 2
        pts = [(x + 0.5, y + 0.5) for x, y in points]
        for k, ((x0, y0), (x1, y1)) in enumerate(zip(pts, pts[1:])):
            length = math.hypot(x1 - x0, y1 - y0)
            ux, uy = (x1 - x0) / length, (y1 - y0) / length
            if k == 0:
                x0, y0 = x0 - ux / 2, y0 - uy / 2
            if k == len(pts) - 2:
                x1, y1 = x1 + ux / 2, y1 + uy / 2
            draw.polygon([iso(x0 - uy * h, y0 + ux * h), iso(x1 - uy * h, y1 + ux * h), iso(x1 + uy * h, y1 - ux * h), iso(x0 + uy * h, y0 - ux * h)], fill=255)
        for x, y in pts[1:-1]:
            draw.polygon([iso(x + h * math.cos(a / 16 * math.pi), y + h * math.sin(a / 16 * math.pi)) for a in range(32)], fill=255)
        out.append(mask)
    return out


def road_marks(roads, masks):
    """Dashed center lines, laid along each road in map space so that they follow it. None in bends or where another road joins."""
    marks = Image.new('L', (W, H), 0)
    draw = ImageDraw.Draw(marks)
    for k, (width, points) in enumerate(roads):
        others = [m.load() for i, m in enumerate(masks) if i != k]
        pts = [(x + 0.5, y + 0.5) for x, y in points]
        bend = width / 2 + 0.5
        for s, ((x0, y0), (x1, y1)) in enumerate(zip(pts, pts[1:])):
            length = math.hypot(x1 - x0, y1 - y0)
            ux, uy = (x1 - x0) / length, (y1 - y0) / length
            d = 0 if s == 0 else bend
            end = length if s == len(pts) - 2 else length - bend
            while d + DASH <= end:
                a, b = (x0 + ux * d, y0 + uy * d), (x0 + ux * (d + DASH), y0 + uy * (d + DASH))
                mx, my = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
                spots = [tuple(map(int, iso(*p))) for p in (a, b, (mx, my))]
                if not any(o[spot] for o in others for spot in spots) and tile_hash(int(mx), int(my), 5) % 8:
                    nx, ny = -uy * DASH_HALF, ux * DASH_HALF
                    draw.polygon([iso(a[0] + nx, a[1] + ny), iso(b[0] + nx, b[1] + ny), iso(b[0] - nx, b[1] - ny), iso(a[0] - nx, a[1] - ny)], fill=255)
                d += DASH_PERIOD
    return marks


def cast_shadows(ground, boxes, props):
    """Buildings and scenery darken the ground east of them; without that they float."""
    mask = Image.new('L', (W, H), 0)
    draw = ImageDraw.Draw(mask)
    for (x0, y0, x1, y1), height in boxes:
        base = [iso(x0, y0), iso(x1 + 1, y0), iso(x1 + 1, y1 + 1), iso(x0, y1 + 1)]
        far = [(x + height * SHADOW[0] // 100, y + height * SHADOW[1] // 100) for x, y in base]
        draw.polygon(far, fill=130)
        for k in range(4):
            draw.polygon([base[k], base[k - 1], far[k - 1], far[k]], fill=130)
    for tile in props:
        cx, cy = iso(*tile)
        draw.ellipse((cx - 12, cy + 8, cx + 28, cy + 24), fill=80)
    ground.paste((0, 0, 0), mask=mask.filter(ImageFilter.GaussianBlur(2.5)))


# Stairs and warps: Fallout's concrete shaft with ladder rungs. A warp that is not open yet wears a closed wooden
# trapdoor instead (extra ground frames after the map's, COVER_SPAN tiles around it, shown by FalloutDrawTownTile).
SHAFT = 'hole1'
COVER = ('trapdr', 0)
COVER_SPAN = 1  # Tiles on each side of the warp's tile: 3x3 frames per warp.


def scenery(master, f2pal, name, frame=0):
    f = frm.Frm(master.read('art/scenery/%s.frm' % name)).dirs[0][frame]
    image = Image.new('RGBA', (f.w, f.h))
    image.putdata([(0, 0, 0, 0) if p == 0 else f2pal[p] + (255,) for p in f.px])
    return image


def manhole(ground, tile, image):
    """`image` centered on the middle of `tile`."""
    cx, cy = iso(*tile)
    ground.paste(image, (round(cx - image.width / 2), round(cy + 16 - image.height / 2)), image)


def cover_frames(ground, colors, covers, encode, canvas_type):
    """For each (tile, picture) of a warp, its COVER_SPAN tiles around with the closed trapdoor, in rows: the frames after the map's."""
    frames = []
    for tile, image in covers:
        covered = ground.copy()
        if image is not None:  # The hideout shutter is in the upright columns.
            manhole(covered, tile, image)
        indexed = indexed_ground(covered, colors)
        for dy in range(-COVER_SPAN, COVER_SPAN + 1):
            for dx in range(-COVER_SPAN, COVER_SPAN + 1):
                frames.append(ground_frame(indexed, tile[0] + dx, tile[1] + dy, encode, canvas_type))
    return frames


def paint_bridge(ground, x, y):
    """Planks across the one-tile lane, with both ends resting on the banks."""
    draw = ImageDraw.Draw(ground)
    rng = random.Random(tile_hash(x, y))

    def point(u, v, lift=0):
        px, py = iso(x + u / 32, y + v / 32)
        return round(px), round(py) - lift

    for offset, color in [(4, (39, 29, 22)), (0, (62, 45, 33))]:
        draw.polygon([point(u, v, -offset) for u, v in [(-12, 0), (76, 0), (76, 32), (-12, 32)]], color)
    for u in range(-12, 76, 8):
        start, end = rng.randrange(-2, 2), rng.randrange(31, 35)
        tone = rng.randrange(105, 148)
        corners = [(u, start), (u + 6, start), (u + 6, end), (u, end)]
        draw.polygon([point(a, b, 1) for a, b in corners], (tone, tone - 23, tone - 45))
        draw.line([point(u, v, 1) for v in (start, end)], (tone + 24, tone, tone - 22))
        for _ in range(5):
            i, v = rng.randrange(1, 6), rng.randrange(24)
            light = tone + rng.randrange(-25, 16)
            draw.line([point(u + i, v, 1), point(u + i, v + 7, 1)], (light, light - 23, light - 45))
        for v in (4, 28):
            draw.point(point(u + 3, v, 1), (48, 39, 31))


def paint_ground(art, kinds, plan):
    ground = art.layer(art.family('edg50%02d', range(4)))
    # Break up the tile lattice with patches sampled out of phase.
    patches = noise_field(19, 320, 1024).resize((W, H), Image.BILINEAR)
    ground = Image.composite(ground, ImageChops.offset(ground, 37, 17), patches)
    blotch = to_screen(NOISE.point(lambda v: max(0, min(255, (v - 110) * 5))))
    ground = Image.composite(shade(ground, 84), ground, blotch)

    def by_kind(*wanted):
        return {t for t, k in kinds.items() if k[0] in wanted}

    # Impassable mountain, where Tristram has its rock forest.
    mountain = art.layer(art.family('mntb%03d', range(0, 13)))
    ridges = patches.point(lambda v: max(0, min(255, (v - 96) * 4)))
    mountain = Image.composite(mountain, mountain.transpose(Image.Transpose.FLIP_LEFT_RIGHT), ridges)
    ground.paste(mountain, mask=to_screen(soft(tiles_mask(by_kind('mountain')), 9, 0.4, 120)))
    # Worn dirt along old paths.
    dirt = art.layer(art.family('crtb%03d', range(0, 4)))
    ground.paste(dirt, mask=to_screen(soft(tiles_mask(by_kind('path')), 7, 0.6)))
    # Crop soil.
    soil = shade(art.layer(art.family('crtb%03d', range(4, 8))), 70)
    ground.paste(soil, mask=to_screen(tiles_mask(plan['fields'])))
    # Polluted rivers with a wide muddy bank: dark still water, a darker rim under the bank.
    bridges = by_kind('bridge')
    starts = sorted((x, y) for x, y in bridges if (x - 1, y) not in bridges)
    river = tiles_mask(by_kind('water') | bridges)
    water = soft(river, 7, 0.25, 118)
    bank = shade(art.layer(art.family('crtb%03d', range(0, 4))), 62)
    ground.paste(bank, mask=to_screen(soft(river, 13, 0.45, 72)))
    # Keep narrow approaches above water even where the river curls around them.
    landings = {(x + dx, y) for x, y in starts for dx in (-1, 2)}
    shore = tiles_mask(landings).filter(ImageFilter.GaussianBlur(2)).point(lambda v: min(255, v * 3))
    water = ImageChops.subtract(water, shore)
    ground.paste((14, 18, 14), mask=to_screen(water))
    sludge = colored_noise((24, 34, 28), (50, 62, 40), 320)
    ground.paste(sludge, mask=to_screen(water.filter(ImageFilter.GaussianBlur(3)).point(lambda v: max(0, min(255, (v - 170) * 4)))))
    # Concrete aprons around the houses and the square: whole plates, nearly all left near the walls.
    free = {t for t in plan['slabs'] | plan['apron'] if kinds.get(t, ('', 0))[0] in ('', 'path') and t not in plan['fields']}
    patchy = NOISE.load()  # Further out the plates are gone in patches, not one by one.
    art.plates(ground, ['plt1000', 'plt1000', 'plt1000', 'plt2000'],  # Mostly grey, a few greenish.
               lambda tile, h: tile in free and (h % 12 > 0 if tile in plan['apron'] else h % 9 > 0 and patchy[tile[0] * S + 4, tile[1] * S + 4] > 104))
    # Temple flagstones fade to black beyond the threshold.
    flagstones = art.layer(art.family('tepflr%02d', (1, 2, 3, 4, 6, 7, 8, 9)))
    for percent in sorted(set(plan.get('interior', {}).values())):
        tiles = [t for t, p in plan['interior'].items() if p == percent]
        ground.paste(shade(flagstones, percent), mask=to_screen(tiles_mask(tiles)))
    # Roads: straight asphalt with a broken edge on a gravel shoulder, cracks, and a faded center line that follows the road.
    masks = road_masks(plan['roads'])
    roads = masks[0]
    for mask in masks[1:]:
        roads = ImageChops.lighter(roads, mask)
    chips = grain(11, 420, 0.75)
    shoulder = shade(art.layer(art.family('crtb%03d', range(0, 4))), 92)
    ground.paste(shoulder, mask=chipped(roads, 12, chips, 60))
    asphalt = shade(art.layer(ASPHALT), 150)  # Fallout's asphalt is close to black; sun-bleached grey reads as a road.
    wear = to_screen(NOISE.point(lambda v: max(0, min(255, (v - 120) * 4)))).point(lambda v: v // 2)
    asphalt = Image.composite(shade(asphalt, 130), asphalt, wear)  # Paler patches.
    marks = ImageChops.multiply(road_marks(plan['roads'], masks), grain(12, 900, 2.2).point(lambda v: max(60, min(255, v + 70))))
    asphalt.paste(MARK, mask=marks.filter(ImageFilter.GaussianBlur(0.6)))
    ground.paste(asphalt, mask=chipped(roads, 5, chips))
    for x, y in starts:
        paint_bridge(ground, x, y)
    cast_shadows(ground, plan['shadows'], plan['props'])
    shaft = scenery(art.master, art.f2pal, SHAFT)
    for tile in plan['manholes']:
        manhole(ground, tile, shaft)
    return ground


class Building:
    def __init__(self, rects, look, door=None):
        self.rects, self.look, self.door = rects, look, door

    def footprint(self):
        return tiles_of(self.rects)


def tiles_of(rects):
    return {(x, y) for x0, y0, x1, y1 in rects for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)}


FRAME, GLASS, LIT, BOARD, STEP, DOOR = (52, 38, 26), (20, 24, 28), (178, 128, 56), (104, 78, 50), (112, 108, 100), (86, 62, 40)
FASCIA = {100: (44, 38, 32), 72: (30, 26, 22)}  # By the brightness of the wall face below.
# What is painted onto walls covers few pixels; the town palette gets these colors on purpose, lit and in shade.
PAINTED = [tuple(v * p // 100 for v in rgb) for rgb in (FRAME, GLASS, LIT, BOARD, STEP, DOOR) for p in (100, 72)]
DOOR_W, DOOR_H = 13, 64


def window_pixel(window, dx, r, lit):
    """Color of a wall pixel that belongs to a window at offset dx from its center, or None for plain wall."""
    kind, half, r0, r1, _ = window
    top = r1 - (half - int(math.sqrt(max(0, half * half - dx * dx)))) if kind == 'arch' else r1
    if abs(dx) > half or not r0 <= r <= top:
        if r0 - 3 <= r < r0 and abs(dx) <= half + 2:
            return (128, 118, 100) if r == r0 - 1 else (60, 52, 44)  # Sill and its shadow.
        if kind != 'arch' and r1 < r <= r1 + 3 and abs(dx) <= half + 2:
            return FRAME  # Lintel.
        return None
    if abs(dx) == half or r == r0 or r >= top - 1 or (kind != 'board' and (dx == 0 or (kind == 'pane' and r == (r0 + r1) // 2))):
        return FRAME
    if kind == 'board' and (r - r0) % 7 < 5:
        k = (dx // 5 * 3 + (r - r0) // 7 * 5) % 4 * 6
        return (BOARD[0] - k, BOARD[1] - k, BOARD[2] - k)
    if lit:
        k = (r1 - r) * 3
        return (LIT[0] - k, LIT[1] - k, LIT[2] - k // 2)
    return (GLASS[0] + 14, GLASS[1] + 16, GLASS[2] + 20) if (dx + r) % 9 == 0 else GLASS


def door_pixel(dx, r, flap):
    """A plank door with lintel and step, or for a tent (`flap`) a dark opening between two poles."""
    if flap:
        if abs(dx) > 10 or r > 54:
            return None
        return FRAME if abs(dx) >= 9 or r >= 53 else (26 + (dx + 10) // 4 * 3, 20, 16)
    if r < 3 and abs(dx) <= DOOR_W + 3:
        return STEP
    if DOOR_H < r <= DOOR_H + 4 and abs(dx) <= DOOR_W + 3:
        return FRAME  # Lintel beam.
    if abs(dx) > DOOR_W or r > DOOR_H:
        return None
    if abs(dx) >= DOOR_W - 1 or r >= DOOR_H - 1:
        return FRAME
    if (dx + DOOR_W) % 6 == 0:
        return (44, 32, 22)  # Gap between two planks.
    if dx in (7, 8) and r in (30, 31):
        return (150, 140, 120)  # Handle.
    k = ((dx + DOOR_W) // 6 * 7 + r // 9) % 3 * 6
    return (DOOR[0] - k, DOOR[1] - k, DOOR[2] - k)


def window_centers(shown, door_at, window, seed):
    """Windows spread evenly over a wall face, none at the door or where the face is not `shown`: [(center, lit)]."""
    if window is None:
        return []
    kind, half, _, _, spacing = window
    width = len(shown)
    count = max(0, (width - 2 * half - 24) // spacing + 1)
    first = (width - (count - 1) * spacing) // 2
    out = []
    for k in range(count):
        c = first + k * spacing
        if (door_at is None or abs(c - door_at) > DOOR_W + half + 8) and all(shown[c - half - 4:c + half + 5]):
            out.append((c, kind == 'pane' and tile_hash(seed, k, 9) % 3 == 0))
    return out


ROOF_STEP = 48  # Roof samples per tile; more than the 32 pixels a tile edge takes on screen, so slopes have no holes.
ROOF_SHADE = {'+y': 106, '-y': 80, '+x': 76, '-x': 98, 'flat': 86, 'ridge': 64, 'rim': 100}  # The sun stands in the west.


def roof_box(rect, kind, pitch, door):
    """A box with its roof: gables get their ridge along the longer side (over the door when square), lean-to roofs fall toward the door."""
    x0, y0, x1, y1 = rect
    wide, deep = x1 - x0 + 1, y1 - y0 + 1
    if kind == 'lean':
        axis = 'y' if door == 'right' else 'x'
    else:
        axis = ('x' if wide > deep else 'y') if wide != deep else 'y' if door == 'left' else 'x'
    return x0, y0, x1 + 1, y1 + 1, kind, pitch, axis


def roof_at(box, x, y):
    """Height above the wall top, in pixels, and facing of a box's roof at map point (x, y)."""
    x0, y0, x1, y1, kind, pitch, axis = box
    ex, ey = min(x - x0, x1 - x), min(y - y0, y1 - y)
    side_x = '+x' if x - x0 > x1 - x else '-x'
    side_y = '+y' if y - y0 > y1 - y else '-y'
    if kind == 'gable':
        e, half, side = (ey, (y1 - y0) / 2, side_y) if axis == 'x' else (ex, (x1 - x0) / 2, side_x)
        return e * pitch, 'ridge' if half - e < 0.09 else side
    if kind == 'pyramid':
        return (ex * pitch, side_x) if ex < ey else (ey * pitch, side_y)
    if kind == 'lean':
        return ((y1 - y) * pitch, '+y') if axis == 'x' else ((x1 - x) * pitch, '+x')
    return (0, 'rim') if min(ex, ey) < 0.22 else (-pitch, 'flat')  # Parapet around a sunken flat roof.


def paint_roof(pixels, boxes, height, texture, rim):
    """The roof of one building as a height field, drawn back to front; where boxes overlap the higher roof wins, so they join in valleys."""
    tex = texture.load()
    columns = range(min(b[0] for b in boxes) * ROOF_STEP, max(b[2] for b in boxes) * ROOF_STEP)
    for j in range(min(b[1] for b in boxes) * ROOF_STEP, max(b[3] for b in boxes) * ROOF_STEP):
        y = (j + 0.5) / ROOF_STEP
        row = [b for b in boxes if b[1] <= y < b[3]]
        for i in columns:
            x = (i + 0.5) / ROOF_STEP
            over = [roof_at(b, x, y) for b in row if b[0] <= x < b[2]]
            if not over:
                continue
            z, facing = max(over, key=lambda o: o[0])
            sx, gy = iso(x, y)
            sx, sy = int(sx), int(gy - height - z)
            rgb = rim if facing == 'rim' else tex[sx, int(gy) - height]
            p = ROOF_SHADE[facing]
            pixels[sx, sy] = tuple(min(255, v * p // 100) for v in rgb) + (255,)
            if facing == 'rim':  # The parapet's inner face; the sunken roof in front of it is drawn later and covers the rest.
                for drop in range(1, 1 - int(min(o[0] for o in over)) + boxes[0][5]):
                    pixels[sx, sy + drop] = tuple(v * 62 // 100 for v in rgb) + (255,)


def paint_faces(pixels, box, covered, wall, height, door, window, flap):
    """The two visible walls of a box, up to its roof. `covered` are the tiles of the building's other boxes: no wall is drawn where it would stand inside them."""
    x0, y0, x1, y1 = box[:4]
    hgt, cols = len(wall[0]), len(wall)
    left, front, right = iso(x0, y1), iso(x1, y1), iso(x1, y0)
    u = tile_hash(x0, y0, 4) % cols  # Houses with the same wall do not start on the same plank.

    def face(start, width, base, outside, inside, percent, has_door, seed):
        """One wall face: texture mirrored back and forth so it has no seam, shaded under the eave, at the foot and at its corners, a dark fascia on top."""
        nonlocal u
        shown = [outside(t) not in covered for t in range(width)]
        door_at = width // 2 if has_door else None
        windows = window_centers(shown, door_at, window, seed)
        for t in range(width):
            if not shown[t]:
                continue
            sx, gy = start + t, base(t)
            top = height + round(roof_at(box, *inside(t))[0])  # A gable end rises with the roof.
            k = (u + t) % (2 * cols)
            col = wall[k if k < cols else 2 * cols - 1 - k]
            edge = 82 if t < 2 or t >= width - 2 else 100
            near = min(windows, key=lambda w: abs(w[0] - t)) if windows else None
            for r in range(top - 4):
                rgb = door_pixel(t - door_at, r, flap) if has_door else None
                if rgb is None and near is not None:
                    rgb = window_pixel(window, t - near[0], r, near[1])
                p = percent * edge // 100
                if rgb is None:
                    v = r * hgt // height
                    rgb = col[hgt - 1 - (v if v < hgt else 2 * hgt - 1 - v)]
                    p = p * min(100, 68 + (top - 1 - r) * 3, 76 + r * 5) // 100
                pixels[sx, gy - r] = (rgb[0] * p // 100, rgb[1] * p // 100, rgb[2] * p // 100, 255)
            for r in range(top - 4, top + 1):  # One row into the roof, so that no gap is left under its edge.
                pixels[sx, gy - r] = FASCIA[percent] + (255,)
        u += width

    face(left[0], front[0] - left[0], lambda t: left[1] + t // 2, lambda t: (x0 + t // 32, y1), lambda t: (x0 + (t + 0.5) / 32, y1 - 0.01), 100, door == 'left', x0 * 2 + y0)
    face(front[0], right[0] - front[0], lambda t: front[1] - 1 - t // 2, lambda t: (x1, y1 - 1 - t // 32), lambda t: (x1 - 0.01, y1 - (t + 0.5) / 32), 72, door == 'right', x0 * 2 + y0 + 1)


def paint_buildings(art, buildings, walls, roofs, shapes, windows, flaps):
    canvas = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    pixels = canvas.load()
    roof_layers = {}
    stains = to_screen(NOISE.point(lambda v: max(0, min(255, (v - 132) * 6))))
    for building in sorted(buildings, key=lambda b: min(r[2] + r[3] for r in b.rects)):
        look = building.look
        family, height = walls[look]
        if look not in roof_layers:
            names, percent = roofs[look]
            layer = shade(art.layer(art.plain(names)), percent)
            roof_layers[look] = Image.composite(shade(layer, 80), layer, stains)  # Weathered patches.
        boxes = [roof_box(rect, *shapes[look], building.door if rect == building.rects[-1] else None) for rect in building.rects]
        middle = [c[len(c) // 2] for c in family]
        rim = tuple(sum(p[i] for p in middle) // len(middle) for i in range(3))  # A parapet has the color of its wall.
        paint_roof(pixels, boxes, height, roof_layers[look], rim)
        for box, rect in sorted(zip(boxes, building.rects), key=lambda pair: pair[0][2] + pair[0][3]):
            door = building.door if rect == building.rects[-1] else None
            covered = tiles_of(r for r in building.rects if r != rect)
            paint_faces(pixels, box, covered, family, height, door, windows[look], look in flaps)
    return canvas


class Columns:
    """Upright pixels per tile, as palette indices; 0 is transparent."""

    def __init__(self, nearest):
        self.tiles, self.nearest = {}, nearest

    def get(self, tile):
        if tile not in self.tiles:
            self.tiles[tile] = bytearray(64 * COLUMN)
        return self.tiles[tile]

    def stamp(self, tile, rows):
        out = self.get(tile)
        for j, row in enumerate(rows):
            for i, rgb in enumerate(row):
                if rgb is not None:
                    out[j * 64 + i] = self.nearest(rgb)

    def slice_buildings(self, canvas, footprint):
        """Every pixel goes to the frontmost footprint tile whose column reaches it, so whoever stands behind is hidden."""
        pixels = canvas.load()
        for tile in sorted(footprint, key=lambda t: -(t[0] + t[1])):
            cx, cy = iso(*tile)
            out = None
            for i in range(64):
                sx = cx - 32 + i
                half = i if i < 32 else 63 - i
                for j in range(255 - (31 - half) // 2, -1, -1):
                    sy = cy + 31 - (255 - j)
                    if 0 <= sy < H and pixels[sx, sy][3]:
                        if out is None:
                            out = self.get(tile)
                        r, g, b, _ = pixels[sx, sy]
                        out[j * 64 + i] = self.nearest((r, g, b))
                        pixels[sx, sy] = (0, 0, 0, 0)
        alpha = canvas.getchannel('A')
        left = alpha.point(lambda v: 1 if v else 0).histogram()[1]
        box = alpha.getbbox()
        print('town: building pixels without a column', left, 'around tiles %s to %s' % (tile_at(*box[:2]), tile_at(*box[2:])) if box else '')


def diamond_row(r):
    half = (r + 1) * 2 if r < 16 else (32 - r) * 2
    return 32 - half, 32 + half


def ground_frame(indexed, x, y, encode, canvas_type):
    cx, cy = iso(x, y)
    data = indexed.crop((cx - 32, cy, cx + 32, cy + 32)).tobytes()
    canvas = canvas_type(64, 32)
    for r in range(32):
        a, b = diamond_row(r)
        canvas.px[r * 64 + a:r * 64 + b] = [v % 127 + 1 for v in data[r * 64 + a:r * 64 + b]]
    return encode(canvas)


def ground_frames(indexed, encode, canvas_type):
    return [ground_frame(indexed, x, y, encode, canvas_type) for y in range(GROUND_TILES) for x in range(GROUND_TILES)]


def column_frames(columns, encode, canvas_type, tiles=None):
    empty = encode(canvas_type(64, 1))
    frames = []
    if tiles is None:
        tiles = ((x, y) for y in range(TILES) for x in range(TILES))
    for tile in tiles:
        data = columns.tiles.get(tile)
        if data is None or not any(data):
            frames.append(empty)
            continue
        first = next(k for k, v in enumerate(data) if v) // 64
        canvas = canvas_type(64, COLUMN - first)
        canvas.px = [v or None for v in data[first * 64:]]
        frames.append(encode(canvas))
    return frames


def palette_of(ground, canvas, extra):
    """127 colors for indices 1-127, from what is actually on screen."""
    samples = list(ground.resize((W // 6, H // 6), Image.NEAREST).getdata())
    small = canvas.resize((W // 2, H // 2), Image.NEAREST)
    samples += [p[:3] for p in small.getdata() if p[3]]
    samples += extra
    picture = Image.new('RGB', (len(samples), 1))
    picture.putdata(samples)
    colors = picture.quantize(colors=127, method=Image.MEDIANCUT, dither=Image.NONE).getpalette()[:127 * 3]
    return colors + [0] * (127 * 3 - len(colors))


def indexed_ground(ground, colors):
    pal = Image.new('P', (1, 1))
    pal.putpalette((colors * 3)[:768])  # Padding repeats the colors, so that index modulo 127 is always right.
    return ground.quantize(palette=pal, dither=Image.NONE)


def nearest_in(colors):
    table = [tuple(colors[i * 3:i * 3 + 3]) for i in range(127)]
    cache = {}

    def nearest(rgb):
        if rgb not in cache:
            cache[rgb] = 1 + min(range(127), key=lambda i: 2 * (table[i][0] - rgb[0]) ** 2 + 4 * (table[i][1] - rgb[1]) ** 2 + 3 * (table[i][2] - rgb[2]) ** 2)
        return cache[rgb]
    return nearest


def edge_run(column):
    """Length of the stretch of one repeated color at the start of a column: padding left by the deskew, not texture."""
    n = 1
    while n < len(column) and column[n] == column[0]:
        n += 1
    return n


WALL_EVEN_SPAN = 25  # Columns over which a strip's brightness is averaged; wider changes are evened out (one piece lit darker than the next).
WALL_EVEN_LIMIT = (.7, 1.4)
WALL_HUE_EVEN = .5  # Share of each pixel's color replaced by the strip's mean color at the same brightness: Fallout's adobe speckles pink and blue.


def evened(columns):
    """Columns scaled so their brightness, averaged over WALL_EVEN_SPAN, is the strip's median: pieces of different light join.
    Colors move WALL_HUE_EVEN toward the strip's mean color."""
    pixels = [p for c in columns for p in c]
    mean = [sum(p[i] for p in pixels) / len(pixels) for i in range(3)]
    level_of = max(1, sum(mean))
    columns = [[tuple((1 - WALL_HUE_EVEN) * p[i] + WALL_HUE_EVEN * mean[i] * sum(p) / level_of for i in range(3)) for p in c] for c in columns]
    means = [sum(sum(p) for p in c) / len(c) for c in columns]
    target = sorted(means)[len(means) // 2]
    out = []
    for k, column in enumerate(columns):
        near = means[max(0, k - WALL_EVEN_SPAN // 2):k + WALL_EVEN_SPAN // 2 + 1]
        gain = min(max(target / max(1, sum(near) / len(near)), WALL_EVEN_LIMIT[0]), WALL_EVEN_LIMIT[1])
        out.append([tuple(min(255, round(v * gain)) for v in p) for p in column])
    return out


def walls_for(master, f2pal, spec):
    """Wall strips cut to their clean stretches: {look: (columns, height on screen)}.

    Padded rows at top and bottom go, and so do columns that are mostly padding or nearly black. `cap` drops further top rows
    (a parapet baked into the strip, stepped by the deskew); `smooth` softens a strip whose single dark pixels would speckle.
    """
    out = {}
    for look, (family, ranges, height, cap, smooth) in spec.items():
        band = level.band(master, family, f2pal)
        columns = [column for start, stop in ranges for column in band[start:stop]]
        runs = [(edge_run(c), edge_run(c[::-1])) for c in columns]
        light = [sum(sum(p) for p in c) for c in columns]
        dim = sorted(light)[len(light) // 2] * 11 // 20  # Black gaps between two wall pieces would show as seams.
        keep = [k for k, (a, b) in enumerate(runs) if a + b < len(columns[k]) * 2 // 5 and light[k] > dim]
        if not keep:
            raise SystemExit('town: no usable wall columns for ' + look)
        trim = sorted(runs[k][0] for k in keep)[len(keep) * 9 // 10] + cap
        foot = sorted(runs[k][1] for k in keep)[len(keep) * 9 // 10]
        cut = [columns[k][trim:len(columns[k]) - foot] for k in keep]
        if not cut[0]:
            raise SystemExit('town: nothing left of the wall strip for ' + look)
        cut = evened(cut)
        if smooth:
            near = lambda k, j: cut[max(0, min(len(cut) - 1, k))][max(0, min(len(cut[0]) - 1, j))]
            cut = [[tuple((2 * near(k, j)[i] + near(k - 1, j)[i] + near(k + 1, j)[i] + near(k, j - 1)[i] + near(k, j + 1)[i]) // 6 for i in range(3))
                    for j in range(len(cut[0]))] for k in range(len(cut))]
        out[look] = (cut, height)
        print('town: wall', look, 'columns', len(keep), 'of', len(columns), 'trim', trim, 'foot', foot)
    return out


HIDEOUT_LIGHT = (216, 136, 48)


def hideout_facade(canvas, rect, master, f2pal):
    """Two storeys of the gang hideouts' plaster, exposed brick and broken steel sashes."""
    import catacombs as l2

    x0, y0, x1, y1 = rect
    x1, y1 = x1 + 1, y1 + 1
    bricks = level.band(master, 'stab', f2pal)[48:176]
    pixels = canvas.load()
    for front, start, bays in [(True, iso(x0, y1), x1 - x0), (False, iso(x1, y1), y1 - y0)]:
        width = bays * 32
        for t in range(width):
            sx = start[0] + t
            gy = start[1] + (t // 2 if front else -1 - t // 2)
            dx = abs(t - width // 2)
            post = min(t, width - 1 - t, abs(dx - 36))
            for h in range(176):
                r = h % 88
                sy = gy - h
                grain = tile_hash(t, h) % 13 - 6
                rgb = pixels[sx, sy][:3]
                if r < 8 or r >= 84 or post < 6 or h < 36 + 12 * math.sin(t / 23) + grain:
                    v = level.luma(bricks[t % 128][112 - r])
                    v = v * (0.72 if front else 0.51) + grain
                    rgb = (int(v), int(v * .73), int(v * .58))
                if r in (0, 1, 7, 84, 87) or post == 5:
                    v = 36 if r in (0, 1, 84) or post == 5 else 115
                    rgb = (v, v - 6, v - 10)
                if front and h < 82 and dx <= 31:
                    # Recessed entrance, with a steel lintel and worn steps disappearing inside.
                    v = (38, 96, 66, 52, 33)[min(4, 31 - dx, 81 - h)]
                    if dx < 27 and h < 77:
                        v = max(15, 103 - h * 6 - (h % 4) * 10) if h < 16 else 14
                    rgb = (v, v - 2, v - 4)
                elif (not front or h >= 88 or dx > 44) and post > 6:
                    pane = l2.window(t % 64 - 16, r, grain)
                    if pane is not None:
                        ramp, step = divmod(pane, 16)
                        v = level.CURVE[step]
                        lit = ramp == l2.GLASS // 16 and (t // 64 + h // 88 + front) % 3 != 0
                        if lit:
                            rgb = tuple(min(255, int(c * (v + 32) / 96)) for c in HIDEOUT_LIGHT)
                        else:
                            rgb = tuple(int(v * c) for c in l2.HUES[ramp - 1])
                if front and abs(dx - 36) <= 4 and 45 <= h <= 61:
                    # Caged lights mark the gate even when the shutter is down.
                    rgb = (42, 36, 30)
                    if abs(dx - 36) <= 2 and 48 <= h <= 58 and h != 53:
                        rgb = HIDEOUT_LIGHT
                pixels[sx, sy] = rgb + (255,)


def hideout_shutter(canvas, tile):
    """Closed corrugated steel gate, sliced onto copies of the three entrance columns."""
    cx, cy = iso(tile[0] + .5, tile[1])
    pixels = canvas.load()
    for dx in range(-26, 27):
        for h in range(2, 77):
            v = (36, 104, 85, 79, 74, 62)[h % 6] + tile_hash(dx, h) % 13
            if abs(dx) >= 24 or h < 6:
                v = 46
            pixels[int(cx) + dx, int(cy) + dx // 2 - h] = (v, int(v * .78), int(v * .62), 255)
