"""Cathedral levels re-skinned with Fallout 2 art.

Diablo's generator still builds levels 1-4. Every piece keeps its id and collision, so doors, stairs,
quests and spawns work as before; only the colors of its pixels change: flagstones on its floor, sandstone elsewhere.
"""
import math
import struct

from PIL import Image, ImageFilter

import convert as c
import d1gfx
import frm

# Rock beyond the walls, some with a wall's top at the edge. Their ground is black, as beyond Fallout's walls.
VOID_MEGAS = set(range(18, 25)) | {195, 196} | set(range(199, 206))  # Include the strip behind Set’s doorway.
# Temple of Trials flagstones: four clean ones, then cracked ones for every CRACKED_EVERY-th piece. More cracks read as dirt at a distance.
FLOOR_TILES = ['tepflr%02d' % n for n in (1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17)]
PLAIN_FLOOR = {22: 0, 1: 1, 6: 2, 3: 3}  # Pieces of the plain floor megatile -> index into FLOOR_TILES.
CLEAN_TILES, CRACKED_EVERY = 4, 5
# Fallout floor tiles are rhombi in an 80x36 picture: corner and edge vectors in pixels.
TILE_ORIGIN, TILE_EDGE_A, TILE_EDGE_B = (0, 12), (48, -12), (32, 24)
# Diablo's 16-step ramps in l1_*.pal. Light moves a color one step down its ramp, so every surface stays on one ramp.
STONE_RAMPS, FLOOR_RAMP, WARM_RAMP, MARBLE_RAMP = (0, 16, 32), 112, 96, 64
KEPT_RAMPS = (48, 80)  # Blood and wood keep Diablo's pictures.
BLOOD_TINT = (.78, .55, .45)  # Diablo's blood ramp, darker and browner: Fallout's blood is dried and dark, Diablo's top steps are pink.
GORE_PIECE = 200  # Blood pixels of a piece of the Butcher's room, where all of Diablo's flesh colors are gore (not its wood: doors).
GORE_SHARE = .3  # Share of blood nearby that makes Diablo's wood and flesh colors (entrails, dried blood, on floor and walls) blood too.
# Red, green, blue against brightness. Stone and floor are measured from temple01 and tepflr01; Diablo dithers its
# three stone ramps, so they differ only slightly.
HUES = {0: (1.22, .94, .74), 16: (1.19, .95, .77), 32: (1.15, .97, .81), MARBLE_RAMP: (1.0, 1.02, .78), WARM_RAMP: (1.22, .94, .70), FLOOR_RAMP: (1.2, .96, .73)}
RAMP_TOP = 190  # Brightness of step 1.
RAMP_DECAY = (9, 4.5)  # Steps per factor e, above and below RAMP_BEND. Each light level is one step, so equal ratios keep the joints between
# slabs from going black long before the slabs do. Lit art sits on steps 2-8: fine steps there (11 %, Diablo's own are 7 %) give the
# blocks and flagstones more shades and the light circle a softer edge; below the bend the ramp falls fast, so far rooms stay dark.
RAMP_BEND = 8
RAMP_TAIL = (.7, .3)  # The last steps sink to near black.
STONE_GAIN, STONE_CONTRAST = 1.75, 1.25  # Diablo's stone is dark and soft against Fallout's sunlit blocks.
STONE_PIVOT = 62  # Brightness of Diablo's stone that the contrast turns around.
STONE_KNEE = (125, .45)  # Above this brightness the gain flattens, so wall tops and stair treads keep their joints below the top of the ramp.
GRAYS = (240, 255)  # Diablo dithers this shared gray ramp into its stone: tombs, broken walls.
FLOOR_LEVEL = 125  # Brightness of the flagstones' median in full light.
FLOOR_CONTRAST = .8  # Below 1: the joints between slabs are near black in Fallout and turn into a grid in dim light.
FLOOR_SHADOW = (.6, 1.05)  # Range of Diablo's baked floor shadows. Darker ones turn into black blots at mid distance.
VOTE_RADIUS = 3  # Window that decides whether a pixel of a ramp shared by floor and stone is floor.
COBBLE_SHARE = .1  # Share of pixels on the cobbles' own ramp, or in deep shadow, that a floor region needs nearby: reliefs on tombs have none.
DEEP_SHADOW = 20  # Brightness below which Diablo's cast shadows hide the cobbles.
SHADOW_LUMA = 45  # Diablo's stone and cobbles below this brightness, among floor, are a shadow cast on the floor.
# The engine picks l1_1 to l1_4 at random: (red, green, blue) gain on our ramps.
TINTS = ((1, 1, 1), (1.03, 1, .95), (.98, 1, 1.02), (.99, 1.02, .94))
DOOR_WIDTH = 64  # l1doors.cel frames, as wide as a piece.
# Doors are Fallout's plank door (its first frame closed, its last open: the leaf edge-on), deskewed and fitted to the
# parallelogram around Diablo's arched doorway (DoorShape: the closed door's columns, from its bottom line up to the arch's top).
# Closed, the leaf covers the whole arch. Open, the corners of the parallelogram outside the arch are dark like Diablo's
# opening, and the stone ring around Diablo's arch gets the temple blocks, so the opening is square.
DOOR = 'wdoor3'
DOOR_RING = 16  # Pixels around Diablo's arch that become wall blocks: its archivolt and jambs.
DOOR_OPEN_FRAME = -1  # Fallout's frame shown open: the last, the leaf edge-on.
DOOR_RAMPS = (KEPT_RAMPS[1],)  # Diablo's own wood ramp (and, as for all Fallout pictures, its shared grays for the iron).
DOOR_DARK = 0  # The open doorway: Diablo painted its open leaf into the pieces, Fallout's leaf stands edge-on, the rest is dark.
OPEN_DOOR_PIECES = (392, 407, 394)  # The door tile's pieces once the door is open (SetDoorStateOpen).
OPEN_SIDES = {410: (0,), 411: (1,)}  # Piece 49 holds parts of two doors: DoorSet opens one (410, 411), then both (395).
# Wall faces: Diablo's walls stand on the two back edges of a tile, the left half of a piece shows the wall on its north-west edge,
# the right half the wall on its north-east edge. Their masonry is replaced by Fallout's temple blocks, deskewed and drawn along
# Diablo's slope, bottom-aligned on the edge. Brightness comes from Diablo's picture, blurred so that its bricks and blind arches fade.
WALL_FAMILY = 'temple'
WALL_BASE = (143, 112)  # y + x/2 on the north-west edge, y - x/2 on the north-east edge.
WALL_SKIP_MEGAS = {63, 64, 65, 66, 71, 72, 131, 132}  # Stairs, tombs and the candle tomb: their own shapes, not wall faces.
WALL_FIXTURES = (3, .2)  # Radius and share: near holes in a face (grates) and wood above the floor (doors) Diablo's picture stays.
WALL_CAP = 12  # Rows below a column's highest stone pixel that belong to the wall's top, which keeps Diablo's slabs. Low walls end lower.
WALL_MIN_WIDTH = 20  # Columns of face a half needs: narrower ones are free-standing pillars, whose faces are not on the tile edge.
WALL_SHADE_RADIUS = 5
WALL_SHADE_KEEP = .3  # Share of Diablo's shading around the face's median brightness that stays: enough for light and corners, too little for its blind arches.
WALL_CONTRAST = .7  # Of the Fallout blocks' own brightness around their median. Higher leaves black speckle in dim light.
WALL_TEXEL_FLOOR = .45  # Darkest texel against the median: Fallout's joints are near black.
WALL_KEEP_DARK = (10, 2, .7)  # Brightness, radius, share: where most pixels nearby are this dark, Diablo shows an opening or deep shadow, which stays.
# l1s.cel frame -> the pieces it is drawn over: arches (InitDungeonPieces in drlg_l1.cpp) and, 6 and 7, open doors (SetDoorStateOpen).
ARCH_OVERLAYS = {0: (11, 70, 320, 210, 340, 417), 1: (10, 248, 324, 343, 330, 420), 2: (252,), 3: (254,), 4: (258,), 5: (266,),
                 6: (392, 407, 43, 50, 213), 7: (394, 45, 55)}
# Pieces the engine swaps for each other when a door opens (DoorSet): they must show the same blocks.
SWAPPED_PIECES = ((42, 391), (44, 393), (49, 410, 411, 395), (53, 396), (54, 397), (60, 398), (66, 399), (67, 400), (68, 402), (69, 403),
                  (71, 405), (211, 406), (353, 408), (354, 409))
# A door also reaches into the tile beside it (north-east of a left door, north-west of a right one): door frame -> its offset there.
DOOR_NEIGHBOR_SHIFT = {0: (-32, 16), 1: (32, 16)}
# A neighbor piece holds a door's other part when the shifted arch is drawn almost whole (DOOR_NEIGHBOR_SHARE[0]) and at least
# this share of it is door (wood, hole or dark, DOOR_NEIGHBOR_SHARE[1]). Some pieces serve doors of both directions.
DOOR_NEIGHBOR_SHARE = (.75, .5)
# Floor litter on some pieces of the floor megas FillFloor scatters (162 and 163, a third of the floor each), so a few tiles
# carry a few bones or a dry tuft (each piece lies on about one floor tile in twelve). Piece: (picture, scale, where its foot lies in the piece).
LITTER = {345: ('bone04', .6, (30, 150)), 350: ('weed03', .5, (34, 152))}  # More, or larger, repeats visibly across a room.
LITTER_SHADOW = (28, .55)  # Luma below which a litter pixel is its shadow, and how much it darkens the floor.
BRAZIER_PIECE = (269, 22)  # The piece with Diablo's brazier stand becomes this plain floor piece: props.py draws a temple fire bowl into the flame object.
# Diablo's wall decorations: reliefs, plaques, crosses and statues in niches, a skull. On these pieces the half that carries one
# gets Fallout's blocks over its whole face (crosses and statues are marble, which the faces skip otherwise), the floor in front of it
# becomes floor, and some carry one of the Arroyo's carved rock pictures (`caveart1-4`, None: plain blocks). Piece: (half, picture).
DECORATED = {181: (0, 'caveart1'), 183: (0, None), 184: (0, 'caveart3'), 185: (1, None), 186: (1, 'caveart4'), 187: (1, 'caveart2'),
             191: (0, 'caveart1'), 192: (0, None), 193: (1, 'caveart3'), 194: (1, None),
             226: (0, None), 227: (0, 'caveart2'), 228: (1, 'caveart4'), 229: (1, None),
             232: (1, None), 233: (1, None), 234: (0, None), 235: (0, 'caveart1'), 236: (1, 'caveart3'), 237: (1, None),
             238: (0, 'caveart4'), 240: (1, 'caveart2')}
CAVE_ART_SIZE = (26, 44)  # Largest width (of the 32 of a half's face) and height; the faces are about 80 high.
CAVE_ART_BOTTOM = 22  # Height above the tile edge of the picture's lowest row.
WALL_FOOT_SHADOW = 6  # Rows in front of a decorated face that keep Diablo's floor shadow: the wall's own, not the decoration's.
CAVE_ART_DARKEST = 8  # Luma: darker pixels of the pictures are not part of them.
CAVE_ART_SLAB = .55  # Brightness of the carved rock's median against the blocks; the figures in it are brighter, the cracks darker.
CAVE_ART_RANGE = (.25, 1.5)


class Palette:
    def __init__(self, pal, gain=(5, 4)):
        self.rgb = [tuple(pal[i * 3:i * 3 + 3]) for i in range(256)]
        self.cache = {}
        self.gain = gain

    def index(self, rgb):
        if rgb not in self.cache:
            r, g, b = (min(255, v * self.gain[0] // self.gain[1]) for v in rgb)  # Fallout art is darker than Diablo's.
            self.cache[rgb] = min(range(1, 256), key=lambda i: 2 * (self.rgb[i][0] - r) ** 2 + 4 * (self.rgb[i][1] - g) ** 2 + 3 * (self.rgb[i][2] - b) ** 2)
        return self.cache[rgb]


class Frames:
    """New CEL blocks, deduplicated. Entries are 1-based frame | type << 12."""

    def __init__(self, base):
        self.frames, self.index = list(base), {}

    def add(self, data, kind, floor_half=None):
        # DevilutionX re-encodes each ID once, using its first occurrence.
        # Transparent floor halves become triangles with separate foliage.
        key = (kind, floor_half, data)
        if key not in self.index:
            self.frames.append(data)
            self.index[key] = len(self.frames)
        if self.index[key] > 0xFFF:
            raise SystemExit('too many level CEL frames')
        return self.index[key] | kind << 12


def tri_rows(left, rows, get):
    out = bytearray()
    for i in range(rows):
        w = 2 + 2 * i if i < 16 else 2 + 2 * (30 - i)
        if left and i % 2 == 0:
            out += b'\0\0'
        for x in range(w):
            out.append(get((32 - w + x) if left else x, 31 - i))
        if not left and i % 2 == 0:
            out += b'\0\0'
    return out


def block_triangle(left, get):
    return bytes(tri_rows(left, 31, get))


def block_trapezoid(left, get):
    out = tri_rows(left, 16, get)
    for y in range(15, -1, -1):
        for x in range(32):
            out.append(get(x, y))
    return bytes(out)


def block_transparent(get_or_none):
    out = bytearray()
    for y in range(31, -1, -1):
        x = 0
        while x < 32:
            opaque = get_or_none(x, y) is not None
            e = x
            while e < 32 and (get_or_none(e, y) is not None) == opaque:
                e += 1
            if opaque:
                out.append(e - x)
                out += bytes(get_or_none(i, y) for i in range(x, e))
            else:
                out.append(256 - (e - x))
            x = e
    return bytes(out)


def rgb_frame(master, path, f2pal):
    f = frm.Frm(master.read(path)).dirs[0][0]
    return f, [None if p == 0 else f2pal[p] for p in f.px]


def flat_rgb(f2img, x, y, mirrored):
    """Texture color for piece coordinates. Mirrored sampling stays inside the tile's opaque middle, so it tiles without seams."""
    f, px = f2img
    if mirrored:
        def fold(v, n):
            v %= 2 * n
            return v if v < n else 2 * n - 1 - v
        return px[(f.h // 4 + fold(y, f.h // 2)) * f.w + f.w // 4 + fold(x, f.w // 2)]
    return px[min(f.h - 1, y * f.h // 32) * f.w + min(f.w - 1, x * f.w // 64)]


def floor_sampler(pal, f2img, overlay, mirrored):
    opaque = [p for p in f2img[1] if p]
    mean = tuple(sum(c_[i] for c_ in opaque) // len(opaque) for i in range(3)) if opaque else (90, 80, 60)
    return lambda x, y: (overlay and overlay(x, y, pal)) or pal.index(flat_rgb(f2img, x, y, mirrored) or mean)


def floor_piece(frames, pal, f2img, blocks, overlay=None, mirrored=False):
    sample = floor_sampler(pal, f2img, overlay, mirrored)

    def half(left):
        def get(x, y):
            return sample(x if left else x + 32, y)
        return block_triangle(left, get)

    entries = [0] * blocks
    entries[blocks - 2] = frames.add(half(True), 2)
    entries[blocks - 1] = frames.add(half(False), 3)
    return entries


def band(master, family, f2pal):
    """Fallout wall strips joined into a flat texture: columns of RGB, deskewed."""
    names = sorted(k for k in master.entries if k.startswith('art/walls/' + family) and k.endswith('.frm') and k[len('art/walls/' + family)].isdigit())
    columns = []
    for name in names[:30]:
        f, px = rgb_frame(master, name, f2pal)
        if f.w < 14 or f.h < 60:
            continue
        tops = []
        for x in range(f.w):
            for y in range(f.h):
                if px[y * f.w + x]:
                    tops.append((x, y))
                    break
        if len(tops) < 8:
            continue
        n = len(tops)
        mx, my = sum(t[0] for t in tops) / n, sum(t[1] for t in tops) / n
        den = sum((t[0] - mx) ** 2 for t in tops) or 1
        slope = sum((t[0] - mx) * (t[1] - my) for t in tops) / den
        for x, y0 in tops:
            shift = round(slope * x)
            column = []
            for y in range(shift, f.h):
                column.append(px[y * f.w + x] if 0 <= y < f.h else None)
            columns.append(column)
    height = sorted(len(col) for col in columns)[len(columns) // 2]
    fixed = []
    for col in columns:
        last = next((p for p in col if p), (70, 60, 50))
        out = []
        for i in range(height):
            p = col[i] if i < len(col) else None
            last = p or last
            out.append(last)
        fixed.append(out)
    return fixed


def wall_cells(master, f2pal, family=WALL_FAMILY):
    """Fallout's straight 32 pixel wall pieces, deskewed: per piece 32 columns of brightness, top to bottom."""
    cells = []
    for name in sorted(k for k in master.entries if k.startswith('art/walls/' + family) and k.endswith('.frm')):
        f, px = rgb_frame(master, name, f2pal)
        if f.w != 32 or f.h < 100:
            continue
        tops = [next((y for y in range(f.h) if px[y * f.w + x]), f.h) for x in range(f.w)]
        rise = tops[-1] - tops[0]
        if abs(abs(rise) - 8) > 2 or any(b - a not in (-1, 0, 1) for a, b in zip(tops, tops[1:])):
            continue  # Not a plain straight piece: a corner, an end or a broken edge.
        length = f.h - max(tops)
        columns = [[px[(top + y) * f.w + x] for y in range(length)] for x, top in enumerate(tops)]
        if sum(p is None for col in columns for p in col) > length:
            continue
        cells.append([[luma(p) if p else 0 for p in col] for col in columns])
    if not cells:
        raise SystemExit('no straight %s wall pieces' % family)
    return cells


def stone_value(lum):
    """The brightness stone_lut gives a Diablo stone color of this brightness."""
    value = (STONE_PIVOT + (lum - STONE_PIVOT) * STONE_CONTRAST) * STONE_GAIN
    return STONE_KNEE[0] + (value - STONE_KNEE[0]) * STONE_KNEE[1] if value > STONE_KNEE[0] else value


class Tileset:
    """A Diablo tileset with Fallout floor and wall pieces appended after the original ones."""

    def __init__(self, mpq, master, f2pal, folder, name, pal_name, blocks, gain=(5, 4), has_amp=True, palette=None, reserved=None, mirrored=False):
        """With `reserved` the original pieces are dropped: new ones start at 0 and skip those ids, left blank."""
        self.mpq, self.master, self.f2pal = mpq, master, f2pal
        self.prefix, self.blocks, self.mirrored = 'levels\\%s\\%s' % (folder, name), blocks, mirrored
        self.pal = Palette(palette or mpq.read('levels\\%s\\%s' % (folder, pal_name)), gain)
        self.reserved = reserved or set()
        fresh = reserved is not None
        self.frames = Frames([] if fresh else c.split_cel(mpq.read(self.prefix + '.cel')))
        self.min = bytearray() if fresh else bytearray(mpq.read(self.prefix + '.min'))
        self.sol = bytearray() if fresh else bytearray(mpq.read(self.prefix + '.sol'))
        self.til = bytearray() if fresh else bytearray(mpq.read(self.prefix + '.til'))
        self.amp = bytearray(mpq.read(self.prefix + '.amp')) if has_amp else None
        self.first_piece = len(self.min) // (2 * blocks)
        self.first_mega = len(self.til) // 8
        base = struct.unpack('<%dH' % (len(self.til) // 2), bytes(self.til))
        self.one_based = bool(base) and max(base) == self.first_piece and min(base) >= 1
        self.pieces = []
        print('tileset', name, 'pieces', self.first_piece, 'megas', self.first_mega, 'til one-based', self.one_based)

    def add_piece(self, entries, solid):
        while self.first_piece + len(self.pieces) in self.reserved:
            self.pieces.append(([0] * self.blocks, 0))
        self.pieces.append((entries, solid))
        return self.first_piece + len(self.pieces) - 1

    def add_mega(self, ps, automap=0):
        for p in ps:
            self.til.extend(struct.pack('<H', p + 1 if self.one_based else p))
        if self.amp is not None:
            self.amp.extend(struct.pack('<H', automap))
        return len(self.til) // 8  # 1-based id of the mega just added

    def floor_image(self, name):
        return rgb_frame(self.master, 'art/tiles/%s.frm' % name, self.f2pal)

    def floor(self, name, overlay=None):
        return self.add_piece(floor_piece(self.frames, self.pal, self.floor_image(name), self.blocks, overlay, self.mirrored), 0)

    def save(self):
        # The engine indexes reserved ids directly, so they must exist in the files.
        while self.reserved and self.first_piece + len(self.pieces) <= max(self.reserved):
            self.pieces.append(([0] * self.blocks, 0))
        for entries, solid in self.pieces:
            self.min += struct.pack('<%dH' % self.blocks, *entries)
            self.sol.append(solid)
        if self.first_piece + len(self.pieces) > 1379:
            raise SystemExit('too many level pieces')
        c.write(self.prefix + '.cel', c.build_group(self.frames.frames))
        c.write(self.prefix + '.min', bytes(self.min))
        c.write(self.prefix + '.sol', bytes(self.sol))
        c.write(self.prefix + '.til', bytes(self.til))
        if self.amp is not None:
            c.write(self.prefix + '.amp', bytes(self.amp))
        print('tileset: pieces added', len(self.pieces), 'frames', len(self.frames.frames))


def luma(rgb):
    return 0.3 * rgb[0] + 0.59 * rgb[1] + 0.11 * rgb[2]


def block_square(get):
    out = bytearray()
    for y in range(31, -1, -1):
        out += bytes(get(x, y) for x in range(32))
    return bytes(out)


def encode_block(kind, get, opaque):
    """Encodes one 32x32 block in the given MIN block type. `opaque` says which pixels exist; `get` returns a palette index."""
    if kind == 0:
        return block_square(get)
    if kind == 1:
        return block_transparent(lambda x, y: get(x, y) if opaque(x, y) else None)
    if kind in (2, 3):
        return block_triangle(kind == 2, get)
    return block_trapezoid(kind == 4, get)


def ramp_curve():
    """Brightness of the 16 steps of our ramps. Step 0 equals step 1, Diablo's art hardly uses it."""
    def value(step):
        upper = min(max(0, step - 1), RAMP_BEND - 1)
        return RAMP_TOP * math.exp(-upper / RAMP_DECAY[0] - max(0, step - RAMP_BEND) / RAMP_DECAY[1])
    out = [value(step) for step in range(16)]
    for k, factor in enumerate(RAMP_TAIL):
        out[16 - len(RAMP_TAIL) + k] *= factor
    return out


CURVE = ramp_curve()


def step_for(value, darkest=15):
    return min(range(1, darkest + 1), key=lambda k: abs(CURVE[k] - value))


def fallout_palette(base, tint):
    """Our ramps in slots 0-127 except blood and wood. Colors from 128 stay Diablo's, sprites and objects use them."""
    pal = bytearray(base)
    for start, hue in HUES.items():
        for step, value in enumerate(CURVE):
            if start + step == 0:
                continue  # Black for every level and sprite.
            pal[(start + step) * 3:(start + step) * 3 + 3] = bytes(min(255, round(value * h * t)) for h, t in zip(hue, tint))
    blood = KEPT_RAMPS[0]
    pal[blood * 3:(blood + 16) * 3] = bytes(round(v * BLOOD_TINT[k % 3]) for k, v in enumerate(base[blood * 3:(blood + 16) * 3]))
    return bytes(pal)


def stone_lut(pal):
    """Diablo color -> color of the same brightness on our ramp in the same slot: its masonry, arches and shadows stay."""
    lut = list(range(256))
    for v in list(range(1, 128)) + list(range(*GRAYS)):
        if v & 0xF0 in KEPT_RAMPS:
            continue
        value = stone_value(luma(pal[v * 3:v * 3 + 3]))
        lut[v] = (v & 0xF0 if v < 128 else STONE_RAMPS[1]) + step_for(value)
    return lut


def flagstones(f2img):
    """A Fallout floor tile drawn on Diablo's 64x32 diamond: brightness per pixel. The tile's axes become Diablo's, so slabs follow the grid."""
    f, px = f2img
    opaque = [luma(p) for p in px if p]
    mean = sum(opaque) / len(opaque)
    (ox, oy), (ax, ay), (bx, by) = TILE_ORIGIN, TILE_EDGE_A, TILE_EDGE_B
    det = ax * by - ay * bx

    def at(x, y):
        """Brightness of a source pixel. Beyond the rhombus the tile repeats, as it does on Fallout's maps."""
        p = px[y * f.w + x] if 0 <= x < f.w and 0 <= y < f.h else None
        if not p:
            s = ((x + .5 - ox) * by - (y + .5 - oy) * bx) / det % 1
            t = (ax * (y + .5 - oy) - ay * (x + .5 - ox)) / det % 1
            x, y = int(ox + s * ax + t * bx), int(oy + s * ay + t * by)
            p = px[y * f.w + x] if 0 <= x < f.w and 0 <= y < f.h else None
        return luma(p) if p else mean

    rows = []
    for y in range(32):
        row = []
        for x in range(64):
            u = ((x + .5 - 32) / 32 + (y + .5) / 16) / 2 % 1
            v = ((y + .5) / 16 - (x + .5 - 32) / 32) / 2 % 1
            sx = TILE_ORIGIN[0] + (1 - v) * TILE_EDGE_A[0] + u * TILE_EDGE_B[0] - .5
            sy = TILE_ORIGIN[1] + (1 - v) * TILE_EDGE_A[1] + u * TILE_EDGE_B[1] - .5
            x0, y0 = math.floor(sx), math.floor(sy)
            fx, fy = sx - x0, sy - y0
            total = 0
            for dx, dy, weight in ((0, 0, (1 - fx) * (1 - fy)), (1, 0, fx * (1 - fy)), (0, 1, (1 - fx) * fy), (1, 1, fx * fy)):
                total += weight * at(x0 + dx, y0 + dy)
            row.append(total)
        rows.append(row)
    return rows, mean


def top_edge(x):
    """Row of a 160-row piece where its floor diamond begins."""
    return 128 + (31 - (x if x < 32 else 63 - x)) // 2


def wall_height(x, y, half=None):
    """Height of a piece pixel above the tile edge its wall stands on (the wall of `half`, also past the middle)."""
    half = x // 32 if half is None else half
    return (WALL_BASE[0] - x // 2 - y) if half == 0 else (WALL_BASE[1] + x // 2 - y)


def wall_variant(art, piece):
    """The Fallout pieces for the two halves of a Diablo piece. Pieces under one arch overlay share them, so the overlay matches."""
    groups = list(ARCH_OVERLAYS.values()) + list(SWAPPED_PIECES)
    group = next((k for k, pieces in enumerate(groups) if piece in pieces), None)
    seed = 1000 + group * 11 if group is not None else piece * 7
    return [art[(seed + half * 3) % len(art)] for half in (0, 1)]


class WallFaces:
    """Fallout blocks on the wall faces of a 64x160 picture: a level piece or an arch overlay drawn over one."""

    def __init__(self, px, opaque, ramp, lumas, stone, cells, keep=None, decor=None, force=None):
        """`keep`: pixels that stay Diablo's, such as a doorway. `decor`: (half, picture or None) of a decorated piece, see DECORATED.
        `force`: pixel -> half, pixels that get the blocks of that half's wall whatever Diablo shows there (the ring around a doorway)."""
        everything = range(64 * 160)
        self.keep, self.force = keep or set(), force or {}
        self.decor, self.opaque = decor, opaque
        self.ramp, self.stone, self.cells = ramp, stone, cells
        weight, light = Image.new('L', (64, 160)), Image.new('L', (64, 160))
        weight.putdata([255 if stone[i] else 0 for i in everything])
        light.putdata([min(255, int(lumas[i])) if stone[i] else 0 for i in everything])
        self.weight, self.light = (image.filter(ImageFilter.BoxBlur(WALL_SHADE_RADIUS)).tobytes() for image in (weight, light))
        dark = Image.new('L', (64, 160))
        dark.putdata([255 if opaque[i] and lumas[i] < WALL_KEEP_DARK[0] and ramp[i] != KEPT_RAMPS[0] else 0 for i in everything])  # Dark blood is no opening.
        self.dark = dark.filter(ImageFilter.BoxBlur(WALL_KEEP_DARK[1])).tobytes()

        # Per column: the height where the wall's top begins.
        tops = []
        for x in range(64):
            first = next((y for y in range(160) if stone[y * 64 + x]), None)
            tops.append(-1 if first is None else wall_height(x, first) - WALL_CAP)
        self.tops = tops
        self.halves = [sum(1 for x in range(half * 32, half * 32 + 32) if tops[x] >= WALL_CAP) >= WALL_MIN_WIDTH for half in (0, 1)]

        def fixture(i):
            x, y = i % 64, i // 64
            if opaque[i]:
                return y < top_edge(x) and ramp[i] in (WARM_RAMP, FLOOR_RAMP, KEPT_RAMPS[1])  # Wood, not blood.
            # A hole with face above it in the same column: an opening, with bars or a door in it, or under an arch.
            return 0 <= wall_height(x, y) <= tops[x] and any(opaque[j * 64 + x] and stone[j * 64 + x] for j in range(max(0, y - 40), y))
        fixtures = Image.new('L', (64, 160))
        fixtures.putdata([255 if fixture(i) else 0 for i in everything])
        self.fixtures = fixtures.filter(ImageFilter.BoxBlur(WALL_FIXTURES[0])).tobytes()
        self.medians = [sorted(v for col in cell for v in col)[len(cell) * len(cell[0]) // 2] for cell in cells]
        faces = [sorted(lumas[i] for i in everything if stone[i] and (i % 64) // 32 == half and lumas[i] >= WALL_KEEP_DARK[0]) for half in (0, 1)]
        self.face_light = [face[len(face) // 2] if face else 60 for face in faces]

    def at(self, x, y, i):
        """A Fallout block pixel on a wall face, or None above the face, in openings, near fixtures and off the stone."""
        half, h = x // 32, wall_height(x, y)
        decorated = self.decor is not None and self.decor[0] == half
        if i in self.force:
            if i in self.keep or not self.opaque[i] or self.ramp[i] == KEPT_RAMPS[0]:
                return None
            if self.force[i] != half:  # A doorway's ring reaching past the middle of the door's tile: its wall goes on.
                half, h = self.force[i], wall_height(x, y, self.force[i])
                if h < 0 or not self.halves[half]:
                    return None
                return self.block(x, y, i, half, h, None)
            if h < 0 or h > max(self.tops[x], 0):
                return None
        elif decorated:
            # The decoration goes: every drawn pixel of the face, marble and openings too.
            if i in self.keep or not self.opaque[i] or self.ramp[i] in KEPT_RAMPS or h < 0 or h > max(self.tops[x], 0):
                return None
        elif i in self.keep or not self.stone[i] or self.dark[i] > 255 * WALL_KEEP_DARK[2] or self.fixtures[i] > 255 * WALL_FIXTURES[1] or not self.weight[i]:
            return None
        if not self.halves[half] or h < 0 or h > self.tops[x]:
            return None  # A pillar, a shadow on the floor below the edge, or the wall's top.
        return self.block(x, y, i, half, h, self.decor[1] if decorated else None)

    def block(self, x, y, i, half, h, carving):
        column = self.cells[half][x % 32]
        texel = max(WALL_TEXEL_FLOOR, column[max(0, len(column) - 1 - h)] / self.medians[half])
        if carving is not None:
            carved = carving.get((x % 32, h))
            if carved is not None:
                texel = 1 + (min(CAVE_ART_RANGE[1], max(CAVE_ART_RANGE[0], CAVE_ART_SLAB * carved)) - 1) / WALL_CONTRAST  # Full contrast below.
        own = self.light[i] * 255 / self.weight[i] if self.weight[i] else self.face_light[half]
        lit = self.face_light[half] + (own - self.face_light[half]) * WALL_SHADE_KEEP
        value = stone_value(lit) * (1 + (texel - 1) * WALL_CONTRAST)
        return (self.ramp[i] if self.ramp[i] in STONE_RAMPS else STONE_RAMPS[1]) + step_for(max(0, value))


def fallout_to_diablo(image):
    """A picture moved from Fallout's projection to Diablo's. Fallout's ground axes run 1 up per 4 right and 3 down per 4 right,
    Diablo's both 1 per 2: lifting each column by a quarter of its x maps both onto Diablo's (heights stay)."""
    w, h = image.size
    out = Image.new('RGBA', (w, h + (w - 1) // 4))
    for x in range(w):
        out.paste(image.crop((x, 0, x + 1, h)), (x, (w - 1 - x) // 4))
    return out


def litter(master, f2pal, nearest, name, scale, at):
    """A small Fallout ground picture on a floor piece: {pixel index: palette index, or None for its shadow}."""
    f, px = rgb_frame(master, 'art/scenery/%s.frm' % name, f2pal)
    image = Image.new('RGBA', (f.w, f.h))
    image.putdata([(0, 0, 0, 0) if p is None else p + (255,) for p in px])
    image = fallout_to_diablo(image)
    image = image.resize((max(1, round(image.width * scale)), max(1, round(image.height * scale))), Image.NEAREST)
    box = image.getchannel('A').getbbox()
    x0, y0 = at[0] - (box[0] + box[2]) // 2, at[1] - (box[3] - 1)
    out = {}
    data = image.load()
    for y in range(image.height):
        for x in range(image.width):
            r, g, b, a = data[x, y]
            if a and 0 <= x0 + x < 64 and 0 <= y0 + y < 160:
                out[(y0 + y) * 64 + x0 + x] = None if luma((r, g, b)) < LITTER_SHADOW[0] else nearest((r, g, b))
    return out


def cave_art(master, f2pal, name):
    """A carved rock picture on a flat wall face: {(column, height above the edge): brightness against its median}, centered on a half."""
    f, px = rgb_frame(master, 'art/scenery/%s.frm' % name, f2pal)
    drawn = [k for k, p in enumerate(px) if p and luma(p) >= CAVE_ART_DARKEST]  # The frames carry near black specks far below the picture.
    xs, ys = [k % f.w for k in drawn], [k // f.w for k in drawn]
    left, top, right, bottom = min(xs), min(ys), max(xs) + 1, max(ys) + 1
    scale = min(CAVE_ART_SIZE[0] / (right - left), CAVE_ART_SIZE[1] / (bottom - top))
    width, height = round((right - left) * scale), round((bottom - top) * scale)
    out = {}
    x0 = (32 - width) // 2
    for v in range(height):
        for u in range(width):
            p = px[(top + int(v / scale)) * f.w + left + int(u / scale)]
            if p and luma(p) >= CAVE_ART_DARKEST:
                out[(x0 + u, CAVE_ART_BOTTOM + height - 1 - v)] = luma(p)
    median = sorted(out.values())[len(out) // 2]
    return {k: v / median for k, v in out.items()}  # Against its own median.


class DoorShape:
    """Diablo's closed door of one wall direction (l1doors.cel frame 0: north-west wall, 1: north-east), in the coordinates of
    the piece of the door's tile: its arch, its bottom line y = a + s * x, and the parallelogram the Fallout door fills."""

    def __init__(self, frame, side):
        w, h, _, mask = frame
        self.side = side  # The half of a piece whose wall the door stands in.
        self.arch = {(i % w, 160 - h + i // w) for i in range(w * h) if mask[i]}  # Objects stand on the bottom of the tile.
        lows, tops = {}, {}
        for x, y in self.arch:
            lows[x], tops[x] = max(lows.get(x, y), y), min(tops.get(x, y), y)
        self.a, self.s = bottom_line(lows)
        self.left, self.right = min(lows), max(lows)
        self.height = max(self.base(x) - tops[x] for x in lows)  # The arch's top above the bottom line.
        self.fit({(x, y) for x in lows for y in range(round(self.base(x) - self.height), max(round(self.base(x)), lows[x]) + 1)})

    def fit(self, leaf):
        """The pixels of the closed Fallout leaf: they are the doorway, the rest of Diablo's arch and its ring become wall."""
        self.rect = leaf
        near = range(-DOOR_RING, DOOR_RING + 1)
        grown = {(x + dx, y + dy) for x, y in self.arch for dx in near for dy in near}
        self.ring = {(x, y) for x, y in grown - self.rect if y <= self.base(x)}  # Not below the door: the floor.
        self.corners = self.rect - self.arch

    def base(self, x):
        return self.a + self.s * x


def door_shapes(data):
    return [DoorShape(frame, side) for side, frame in enumerate(d1gfx.decode_sprite(data, False, DOOR_WIDTH)[0][:2])]


def indices(points, shift=(0, 0)):
    return {x + shift[0] + (y + shift[1]) * 64 for x, y in points if 0 <= x + shift[0] < 64 and 0 <= y + shift[1] < 160}


def doorway_masks(shapes, source, pal):
    """Piece -> what its doorway becomes: `keep` (pixels the closed door covers, Diablo's picture stays), `ring` (wall blocks),
    `dark` (the doorway of an open door: DOOR_DARK)."""
    out = {}

    def add(piece, shape, shift, opened):
        opaque = source.piece_image(piece)[1].tobytes()
        entry = out.setdefault(piece, {'keep': set(), 'ring': {}, 'dark': set()})
        entry['keep'] |= indices(shape.rect, shift)

        def wall(i):
            # The door's own wall, above its edge: not the floor, nor (in a neighbor) the tile's other wall. In the door's
            # tile the arch reaches a little past the middle, over the floor's back corner, where it is the same wall.
            x, y = i % 64, i // 64
            own = x // 32 == shape.side or (shift == (0, 0) and y < top_edge(x))
            return own and wall_height(x, y, shape.side) >= 0
        entry['ring'].update({i: shape.side for i in indices(shape.ring, shift) if wall(i)})
        if opened:
            entry['dark'] |= {i for i in indices(shape.rect, shift) if opaque[i] and wall(i)}

    for shape in shapes:
        for piece in ARCH_OVERLAYS[6 + shape.side]:
            add(piece, shape, (0, 0), piece in OPEN_DOOR_PIECES)  # The overlay draws the corners these pieces have no pixels for.
    opened = {p for group in SWAPPED_PIECES for p in group[1:]}
    for piece in {p for group in SWAPPED_PIECES for p in group}:
        px, opaque = (image.tobytes() for image in source.piece_image(piece))
        # Only drawn pixels count: holes are everywhere around a wall and would match both doors.
        door = lambda i: px[i] & 0xF0 in (WARM_RAMP, FLOOR_RAMP, KEPT_RAMPS[1]) or luma(pal[px[i] * 3:px[i] * 3 + 3]) < 25
        for shape in shapes:
            shift = DOOR_NEIGHBOR_SHIFT[shape.side]
            arch = indices(shape.arch, shift)
            mask = [i for i in arch if opaque[i]]
            if len(mask) >= DOOR_NEIGHBOR_SHARE[0] * len(arch) and sum(door(i) for i in mask) >= DOOR_NEIGHBOR_SHARE[1] * len(mask):
                add(piece, shape, shift, piece in opened and shape.side in OPEN_SIDES.get(piece, (0, 1)))
    return out


def wall_overlays(data, pal, lut, art, doorways, shapes):
    """l1s.cel: arch fronts the engine draws over the pieces of ARCH_OVERLAYS (all eight frames, 64x160), with the same blocks
    as those pieces. Frames 6 and 7 stand over an open door: its ring gets blocks, the corners outside Diablo's arch are dark
    (the open pieces under them have no pixels there), and over the neighbor tile the overlay leaves the neighbor's own picture."""
    frames = []
    for k, (w, h, px, mask) in enumerate(d1gfx.decode_sprite(data, False, 64)[0]):
        lumas = [luma(pal[v * 3:v * 3 + 3]) for v in px]
        ramp = [v & 0xF0 if mask[i] else None for i, v in enumerate(px)]
        stone = [bool(mask[i]) and (ramp[i] in STONE_RAMPS or GRAYS[0] <= v < GRAYS[1]) for i, v in enumerate(px)]
        piece = ARCH_OVERLAYS[k][0]
        shape = shapes[k - 6] if k >= 6 else None
        doorway = doorways.get(piece, {})
        faces = WallFaces(px, mask, ramp, lumas, stone, wall_variant(art, piece), doorway.get('keep'), None, doorway.get('ring'))
        canvas = c.Canvas(w, h)
        canvas.px = [faces.at(i % 64, i // 64, i) if mask[i] else None for i in range(w * h)]
        canvas.px = [lut[px[i]] if mask[i] and v is None else v for i, v in enumerate(canvas.px)]
        if shape:
            # Over the neighbor tile the overlay keeps only the dark corners (the neighbor's open piece may have none there),
            # its ring is the neighbor's own blocks.
            for i in indices(shape.ring | shape.rect):
                if (i % 64) // 32 != shape.side and i not in doorway['ring']:
                    canvas.px[i] = None
            for i in indices(shape.rect - shape.corners):
                canvas.px[i] = None  # Diablo's dark outline of the arch's front edge: the doorway is open there.
            for i in indices(shape.corners):
                if wall_height(i % 64, i // 64, shape.side) >= 0:
                    canvas.px[i] = DOOR_DARK
        frames.append(c.encode_cel_frame(canvas))
    return c.build_group(frames)


def reskinned_piece(ts, piece, pal, indexed, lut, floor, floor_median, void, cells=None, doorway=None, decor=None, scatter=None):
    """One Diablo piece in temple colors: flagstones where its own floor shows, Fallout's blocks on its wall faces (`cells`: one per half), Diablo's stonework on our ramps elsewhere."""
    blocks = ts.blocks
    entries = list(struct.unpack_from('<%dH' % blocks, ts.min, piece * 2 * blocks))
    px, opaque = indexed[0].tobytes(), indexed[1].tobytes()
    lumas = [luma(pal[v * 3:v * 3 + 3]) for v in px]
    ramp = [v & 0xF0 if opaque[i] else None for i, v in enumerate(px)]
    everything = range(64 * 160)
    # Diablo's cobbles mix their own ramp with the darkest stone ramp, and its cast shadows are dark pixels of any stone ramp.
    cobble = [r == FLOOR_RAMP or r == STONE_RAMPS[2] or (r in STONE_RAMPS + (WARM_RAMP,) and lumas[i] < SHADOW_LUMA) for i, r in enumerate(ramp)]

    def votes(members):
        image = Image.new('L', (64, 160))
        image.putdata([255 if m else 0 for m in members])
        return image.filter(ImageFilter.BoxBlur(VOTE_RADIUS)).tobytes()

    if void:
        ground = votes([r in (WARM_RAMP, FLOOR_RAMP) for r in ramp])
        walls = votes([r in STONE_RAMPS[:2] for r in ramp])
        is_void = [ground[i] >= walls[i] for i in everything]
        is_floor = [False] * (64 * 160)
    else:
        # Floor is decided by region, not by a pixel's own color: a pixel deciding alone leaves cobble speckle between the slabs.
        ground, own = votes(cobble), votes([r == FLOOR_RAMP or (cobble[i] and lumas[i] < DEEP_SHADOW) for i, r in enumerate(ramp)])
        walls = votes([not cobble[i] and r in STONE_RAMPS[:2] + (WARM_RAMP,) + KEPT_RAMPS[1:] + (GRAYS[0],) for i, r in enumerate(ramp)])  # Stone and wood.
        is_floor = [ramp[i] is not None and ramp[i] < 128 and ramp[i] not in KEPT_RAMPS + (MARBLE_RAMP,) and (i // 64) >= top_edge(i % 64) and ground[i] > walls[i] and own[i] > 255 * COBBLE_SHARE for i in everything]
        is_void = [False] * (64 * 160)
    plain_floor = set()  # Floor without Diablo's baked shadows: the shadows of the decorations went with them.
    if decor is not None and not void:
        # In front of a decorated face only floor: the feet of crosses and statues go.
        for i in everything:
            x, y = i % 64, i // 64
            h = wall_height(x, y)
            if opaque[i] and y >= top_edge(x) and h < 0 and ramp[i] not in KEPT_RAMPS:  # Pedestals stand across both halves.
                is_floor[i] = True
                if x // 32 == decor[0] and h < -WALL_FOOT_SHADOW:
                    plain_floor.add(i)
    shade = Image.new('L', (64, 160))
    shade.putdata([min(255, int(lumas[i])) if is_floor[i] and cobble[i] and i not in plain_floor else int(floor_median) for i in everything])
    soft = shade.filter(ImageFilter.BoxBlur(4)).tobytes()  # Wide enough to drop the cobbles and keep the shadows.
    tile, mean = floor
    stone = [ramp[i] is not None and not is_floor[i] and not is_void[i] and (ramp[i] in STONE_RAMPS or GRAYS[0] <= px[i] < GRAYS[1]) for i in everything]
    doorway = doorway or {'keep': set(), 'ring': {}, 'dark': set()}
    faces = WallFaces(px, opaque, ramp, lumas, stone, cells, doorway['keep'], decor, doorway['ring']) if cells else None

    gore = votes([r == KEPT_RAMPS[0] for r in ramp])
    butchered = sum(r == KEPT_RAMPS[0] for r in ramp) > GORE_PIECE

    def color(x, y):
        i = y * 64 + x
        # Isolated arch stump (Pillar, mega 15). Expose the split between
        # broken capstones without cutting holes into the wall mask.
        if piece == 24 and 39 <= y <= 64:
            seam = 31 + (y - 39) // 4 + (0, 1, 2, 1, 0, -1)[y % 6]
            if x == seam or x == seam + 1:
                return WARM_RAMP + (11 if x == seam else 4)
        if is_void[i]:
            return 0
        if i in doorway['dark']:
            return DOOR_DARK
        if i in doorway['keep']:
            pass  # A door's wood is no gore.
        elif (ramp[i] in (KEPT_RAMPS[1], WARM_RAMP) and gore[i] > 255 * GORE_SHARE) or (butchered and ramp[i] == WARM_RAMP):
            return KEPT_RAMPS[0] + min(range(16), key=lambda k: abs(luma(pal[(KEPT_RAMPS[0] + k) * 3:(KEPT_RAMPS[0] + k) * 3 + 3]) - lumas[i]))
        if not is_floor[i]:
            block = faces.at(x, y, i) if faces else None
            return lut[px[i]] if block is None else block
        if scatter and i in scatter and scatter[i] is not None:
            return scatter[i]
        shadow = max(FLOOR_SHADOW[0], min(FLOOR_SHADOW[1], soft[i] / floor_median))
        if scatter and i in scatter:
            shadow *= LITTER_SHADOW[1]
        value = (1 + (tile[y - 128][x] / mean - 1) * FLOOR_CONTRAST) * FLOOR_LEVEL * shadow
        return FLOOR_RAMP + step_for(value)

    out = [0] * blocks
    for k, entry in enumerate(entries):
        if not entry:
            continue
        kind = entry >> 12
        x0, y0 = (k % 2) * 32, (k // 2) * 32
        out[k] = ts.frames.add(encode_block(kind, lambda x, y, x0=x0, y0=y0: color(x0 + x, y0 + y), lambda x, y, x0=x0, y0=y0: opaque[(y0 + y) * 64 + x0 + x] != 0), kind)
    return out


def lifted(value, steps):
    """A color on the 16-step ramps from 160 up, moved up its ramp without leaving it. The 8-step ramps below fade at half speed and stay."""
    return max(value & 0xF0 | 1, value - steps) if value >= 160 else value


def bottom_line(columns):
    """Least squares line y = a + s * x through the lowest pixel of each column, {x: y}."""
    n = len(columns)
    mx, my = sum(columns) / n, sum(columns.values()) / n
    s = sum((x - mx) * (y - my) for x, y in columns.items()) / (sum((x - mx) ** 2 for x in columns) or 1)
    return my - s * mx, s


def fallout_doors(master, f2pal, nearest, shapes):
    """l1doors.cel: the two closed doors (north-west and north-east wall), then the same doors open. Fallout's leaf is cut
    straight along its own bottom line, mirrored where its slope differs, stretched onto the shape's parallelogram and
    slanted along Diablo's wall."""
    import props
    images = [fallout_to_diablo(image) for image in props.pictures(master, f2pal, DOOR)]
    closed = images[0]
    alpha = closed.getchannel('A').load()
    W, H = closed.size
    columns = [x for x in range(W) if any(alpha[x, y] for y in range(H))]
    lows = {x: max(y for y in range(H) if alpha[x, y]) for x in columns}
    tall = sorted(lows[x] - min(y for y in range(H) if alpha[x, y]) for x in columns)[len(columns) // 2]
    a, s = bottom_line(lows)
    left, right = min(columns), max(columns)
    frames = []
    for image in (closed, images[DOOR_OPEN_FRAME]):
        data = image.load()
        for shape in shapes:
            flip = (s > 0) != (shape.s > 0)
            across = (right - left + 1) / (shape.right - shape.left + 1)  # Fallout columns per Diablo column.
            up = tall / (shape.height + 1)
            canvas = c.Canvas(DOOR_WIDTH, 160)
            for tx in range(DOOR_WIDTH):
                u = (tx - shape.left + .5) * across
                x = int(right + 1 - u) if flip else int(left + u)
                if u < 0 or not 0 <= x < W:
                    continue
                for ty in range(160):
                    y = round(a + s * x - (shape.base(tx) - ty) * up)
                    if 0 <= y < H and data[x, y][3]:
                        canvas.px[ty * DOOR_WIDTH + tx] = nearest(data[x, y][:3])
            if image is closed:
                shape.fit({(i % DOOR_WIDTH, i // DOOR_WIDTH) for i, v in enumerate(canvas.px) if v is not None})
                shape.lintel = {}  # Column -> the closed leaf's top row: the doorway's top.
                for x, y in shape.rect:
                    shape.lintel[x] = min(shape.lintel.get(x, y), y)
            else:  # Fallout's leaf edge-on reaches above the doorway: the lintel cuts it.
                lowest = max(shape.lintel[x] - shape.base(x) for x in shape.lintel)
                for i, v in enumerate(canvas.px):
                    x, y = i % DOOR_WIDTH, i // DOOR_WIDTH
                    if v is not None and y < shape.lintel.get(x, shape.base(x) + lowest):
                        canvas.px[i] = None
            frames.append(c.encode_cel_frame(canvas))
    return c.build_group(frames)


# Stairs. Diablo's stairs are megatiles (minisets STAIRSUP, STAIRSDOWN in drlg_l1.cpp); the engine finds them by piece
# (L1UpList, L1DownList in trigs.cpp), so ids and collision stay. Pieces used only by stair megas take the picture of
# the piece at the same spot of a plain mega (STAIR_SWAPS: the straight wall 2, the floor 13, the corner of two walls 4),
# then a Fallout picture is painted on the pixels that show in front: down is a hole with a ladder; up, the stairs ran into
# a wall line, which now has a gap (mega 64, where the walkable trigger tiles are) into a niche with a ladder going up.
STAIR_MEGAS = range(57, 69)
# Mega 66 lies behind the wall, solid (the top of Diablo's flight): the niche's floor with its west and back walls; the east
# wall is the arm of the next mega, which Diablo's stairs had too. Behind the niche is void (L5STAIRSUP, next mega 23) or, on
# level 4 with the banner quest, a room (STAIRSUP, next mega 6). Without the back wall a patch of the void case has no pixels
# at all, and as the engine never clears the screen the loading screen stayed visible there.
STAIR_SWAPS = {**{m: 13 for m in range(57, 63)}, 63: 2, 64: 13, 65: 2, 66: 4, 67: 13, 68: 13}
DOWN_LAYOUT = ((62, 57, 58), (61, 59, 60))
STAIR_LADDER_X, STAIR_LADDER_Y = 64, 200  # Foot of the ladder: the back of the niche (tiles (2-3, 0)).
UP_LAYOUT = ((0, 66, 6, 0), (63, 64, 65, 0), (0, 67, 68, 0))
# Layout -> (Fallout picture, its bottom center in screen pixels from the top left of tile (0, 0)'s piece, scale).
STAIR_PICTURES = (
    ('ladrdwn', DOWN_LAYOUT, (96, 254), 1.8),  # Centered on tile (3, 1), the middle of the solid shaft.
    ('ladder', UP_LAYOUT, (STAIR_LADDER_X, STAIR_LADDER_Y), 1.15),
)


def swap_stairs(ts):
    """Pieces used only by stair megas take the blocks of the piece at the same spot of a plain mega."""
    megas = [struct.unpack_from('<4H', ts.til, m * 8) for m in range(len(ts.til) // 8)]
    users = {}
    for m, pieces in enumerate(megas, 1):
        for p in pieces:
            users.setdefault(p, set()).add(m)
    own = {p for p, ms in users.items() if ms <= set(STAIR_MEGAS)}
    for mega, plain in STAIR_SWAPS.items():
        for k, p in enumerate(megas[mega - 1]):
            if p not in own:
                continue
            if plain is None:
                struct.pack_into('<10H', ts.min, p * 20, *[0] * 10)
            elif p != megas[plain - 1][k]:
                struct.pack_into('<10H', ts.min, p * 20, *struct.unpack_from('<10H', ts.min, megas[plain - 1][k] * 20))
    return own


def level_nearest(pal, ramps=STONE_RAMPS + (FLOOR_RAMP, WARM_RAMP)):
    """Fallout RGB -> a color of the level that light can shade: black, our stone and floor ramps (or `ramps`), Diablo's shared grays."""
    candidates = [0] + [r + s for r in ramps for s in range(1, 16)] + list(range(*GRAYS))
    cache = {}

    def nearest(rgb):
        if rgb not in cache:
            r, g, b = rgb
            cache[rgb] = min(candidates, key=lambda i: 3 * (luma(pal[i * 3:i * 3 + 3]) - luma(rgb)) ** 2
                             + (pal[i * 3] - pal[i * 3 + 2] - (r - b)) ** 2)
        return cache[rgb]
    return nearest


def paint_stairs(ts, master, f2pal, pal, own):
    """Paints STAIR_PICTURES on the frontmost pixels of the stair pieces."""
    import props
    source = d1gfx.Tileset(c.build_group(ts.frames.frames), bytes(ts.min), bytes(ts.til), ts.blocks)
    nearest = level_nearest(pal)
    for name, layout, (ax, ay), scale in STAIR_PICTURES:
        tiles = {}
        for my, row in enumerate(layout):
            for mx, mega in enumerate(row):
                if mega:
                    for k, p in enumerate(struct.unpack_from('<4H', ts.til, (mega - 1) * 8)):
                        tiles[(2 * mx + k % 2, 2 * my + k // 2)] = p
        images, owner = {}, {}
        for (i, j) in sorted(tiles, key=lambda t: (t[0] + t[1], t[0])):  # Back to front.
            p = tiles[(i, j)]
            if p not in images:
                img, mask = source.piece_image(p)
                images[p] = (list(img.tobytes()), mask.tobytes())
            sx, sy = (i - j) * 32, (i + j) * 16
            for y in range(160):
                for x in range(64):
                    if images[p][1][y * 64 + x]:
                        owner[(sx + x, sy + y)] = (p, y * 64 + x)
        picture = props.picture(master, f2pal, name)
        picture = picture.resize((round(picture.width * scale), round(picture.height * scale)), Image.LANCZOS)
        x0, y0 = ax - picture.width // 2, ay - picture.height
        changed = set()
        for y in range(picture.height):
            for x in range(picture.width):
                r, g, b, a = picture.getpixel((x, y))
                hit = owner.get((x0 + x, y0 + y))
                if a < 128 or hit is None or hit[0] not in own:
                    continue
                images[hit[0]][0][hit[1]] = nearest((r, g, b))
                changed.add(hit[0])
        if name == 'ladrdwn':
            # Extend the two rails above the opening using the matching
            # Fallout ladder. Keep the rungs on the shaft tile, so a wall
            # in front can hide the pit without hiding the whole descent.
            p = tiles[3, 1]
            px, mask = images[p]
            mask = bytearray(mask)
            images[p] = px, mask
            rails = props.picture(master, f2pal, 'ladder').crop((0, 0, 27, 35)).resize((48, 62), Image.NEAREST)
            for y in range(rails.height):
                for x in range(rails.width):
                    r, g, b, a = rails.getpixel((x, y))
                    if a:
                        i = (64 + y) * 64 + x + 7
                        px[i] = nearest(tuple(min(255, v * 2) for v in (r, g, b)))
                        mask[i] = 255
            changed.add(p)
        for p in changed:
            px, mask = images[p]
            entries = list(struct.unpack_from('<%dH' % ts.blocks, ts.min, p * 2 * ts.blocks))
            for k, entry in enumerate(entries):
                if not entry and name == 'ladrdwn' and p == tiles[3, 1] and 4 <= k <= 7:
                    entry = 1 << 12  # Transparent blocks above the existing floor.
                if entry:
                    bx, by = (k % 2) * 32, (k // 2) * 32
                    entries[k] = ts.frames.add(encode_block(entry >> 12, lambda x, y, bx=bx, by=by: px[(by + y) * 64 + bx + x],
                                                            lambda x, y, bx=bx, by=by: mask[(by + y) * 64 + bx + x] != 0), entry >> 12)
            struct.pack_into('<%dH' % ts.blocks, ts.min, p * 2 * ts.blocks, *entries)
        print('level: stairs %s painted on %d pieces' % (name, len(changed)))


def convert(mpq, master, f2pal):
    ts = Tileset(mpq, master, f2pal, 'l1data', 'l1', 'l1_1.pal', 10)
    pal = mpq.read('levels\\l1data\\l1_1.pal')
    source = d1gfx.Tileset(mpq.read(ts.prefix + '.cel'), mpq.read(ts.prefix + '.min'), mpq.read(ts.prefix + '.til'), 10)
    lut = stone_lut(pal)
    floors = [flagstones(ts.floor_image(name)) for name in FLOOR_TILES]
    cobbles = sorted(luma(pal[v * 3:v * 3 + 3]) for v, m in zip(*(image.tobytes() for image in source.piece_image(3))) if m)
    floor_median = cobbles[len(cobbles) // 2]
    megas = [set(struct.unpack_from('<4H', ts.til, mega * 8)) for mega in range(len(ts.til) // 8)]
    void = set().union(*(megas[m - 1] for m in VOID_MEGAS)) - set().union(*(pieces for m, pieces in enumerate(megas, 1) if m not in VOID_MEGAS))
    plain = set().union(*(megas[m - 1] for m in WALL_SKIP_MEGAS)) - set().union(*(pieces for m, pieces in enumerate(megas, 1) if m not in WALL_SKIP_MEGAS))
    walls = wall_cells(master, f2pal)
    shapes = door_shapes(mpq.read('objects\\l1doors.cel'))
    wood = level_nearest(fallout_palette(pal, TINTS[0]), DOOR_RAMPS)
    doors = fallout_doors(master, f2pal, wood, shapes)  # Fits the shapes to the leaf.
    doorways = doorway_masks(shapes, source, pal)
    print('level: wall pieces', len(walls))
    pictures = {name: cave_art(master, f2pal, name) for name in {art for _, art in DECORATED.values() if art}}
    decor = {piece: (half, pictures.get(art)) for piece, (half, art) in DECORATED.items()}
    nearest = level_nearest(fallout_palette(pal, TINTS[0]))
    scatter = {piece: litter(master, f2pal, nearest, *spec) for piece, spec in LITTER.items()}
    ts.frames = Frames([])  # Original frames of replaced pieces would crowd out the 4095 the format can address.
    for piece in range(ts.first_piece):
        if piece == BRAZIER_PIECE[0]:
            continue
        cracked = CLEAN_TILES + piece // CRACKED_EVERY % (len(floors) - CLEAN_TILES)
        floor = floors[PLAIN_FLOOR.get(piece, cracked if piece % CRACKED_EVERY == 0 else piece % CLEAN_TILES)]
        entries = reskinned_piece(ts, piece, pal, source.piece_image(piece), lut, floor, floor_median, piece in void, None if piece in plain else wall_variant(walls, piece), doorways.get(piece), decor.get(piece), scatter.get(piece))
        struct.pack_into('<10H', ts.min, piece * 20, *entries)
    struct.pack_into('<10H', ts.min, BRAZIER_PIECE[0] * 20, *struct.unpack_from('<10H', ts.min, BRAZIER_PIECE[1] * 20))
    paint_stairs(ts, master, f2pal, fallout_palette(pal, TINTS[0]), swap_stairs(ts))
    ts.save()
    # Arch fronts and doors are drawn over the tiles and must match their stone.
    c.write('levels\\l1data\\l1s.cel', wall_overlays(mpq.read('levels\\l1data\\l1s.cel'), pal, lut, walls, doorways, shapes))
    c.write('objects\\l1doors.cel', doors)
    for n, tint in enumerate(TINTS, 1):
        c.write('levels\\l1data\\l1_%d.pal' % n, fallout_palette(pal, tint))
