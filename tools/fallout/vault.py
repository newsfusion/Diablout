"""L4. Enclave vault interior, cut to the original 456 pieces and their collision grid."""
import math
import struct

from PIL import Image, ImageOps

import convert as c
import level as l
import props
from catacombs import shade

# The engine rotates 1..31 through its light tables on L4. Use only for
# pulsing warning lamps. Keep the sprite, interface and item ramps intact.
FLOOR, PANEL, TRIM, RED, BLUE, BRASS = range(32, 128, 16)
# Security, ward, research and command. Each has its own deck, wall,
# guide stripe and lamp. The same indices still work for shared overlays.
HUES = {
    13: ((.77, .87, .92), (.88, 1.02, 1.12), (.38, .91, 1.29), (.48, .98, 1.3)),
    14: ((.83, .96, .96), (1.13, 1.24, 1.23), (.37, 1.18, .89), (.71, 1.29, 1.12)),
    15: ((.79, .88, .78), (.89, 1.06, .96), (1.29, .92, .36), (.38, 1.31, .62)),
    16: ((.84, .75, .68), (1.10, .95, .88), (1.29, .41, .22), (1.32, .36, .12)),
}


def palette(base, floor):
    out = bytearray(base)
    deck, wall, band, lamp = HUES[floor]
    hues = (deck, wall, (.59, .66, .72), (1.28, .31, .18), band, (1.21, .94, .46))
    # Hell rotates the input slots 1..31, mapping both halves into 1..16.
    # A monotone ramp gives one soft pulse, also readable with cycling off.
    out[3:96] = bytes(round((48 + 142 * min(i, 30 - i) / 15) * channel)
                      for i in range(31) for channel in lamp)
    out[96:384] = bytes(round(v * channel) for hue in hues for v in l.CURVE for channel in hue)
    return bytes(out)


def metal(rgb, factor=1):
    r, g, b = rgb[:3]
    if r > g * 1.65 and r > 64:
        return shade(RED, r * factor)
    if r > b * 1.75 and r > 50:
        return shade(BRASS, r * factor)
    if b > r * 1.38 and b > 68:
        return shade(BLUE, b * factor)
    value = l.luma(rgb) * factor
    return shade(PANEL, value) if value > 75 else shade(TRIM, value * 1.5)


def overlay(image, art, x0, y0, size, flip=False, light=1.27):
    if flip:
        art = ImageOps.mirror(art)
    art = art.resize(size, Image.LANCZOS)
    for y in range(art.height):
        for x in range(art.width):
            px = art.getpixel((x, y))
            if px[3] >= 128:
                image[x0 + x, y0 + y] = metal(px, light)


# Offsets in the 6 x 6 platform. The closed and live variants share a few
# peripheral tiles. Only the inner tiles have state-dependent lights.
def platform_tiles(ts):
    result = {}
    for live in (False, True):
        for i, mega in enumerate((98, 100, 103, 99, 102, 105, 101, 104, 106)):
            for j, piece in enumerate(struct.unpack_from('<4H', ts.til, 8 * (mega + 9 * live - 1))):
                a, b = i % 3 * 2 + j % 2, i // 3 * 2 + j // 2
                result[piece] = (32 * (a - b), 16 * (a + b - 5), live)
    return result


def lift(x, y, live, base):
    """Circular blast hatch over the level 15 command lift."""
    r = math.hypot(x, y * 2)
    if r > 117:
        return base
    if r > 112:
        return shade(TRIM, 45 if r > 115 else 144)
    if r > 101:
        return shade(BRASS, 146) if (x + 2 * y) % 16 < 8 else shade(TRIM, 45)
    if r > 74:
        angle = math.atan2(y * 2, x)
        if 80 < r < 87 and (angle * 8 / math.pi) % 1 < .8:
            return shade(BLUE if live else RED, 180 if live else 95)
        return shade(TRIM, 36 if int(r) % 8 == 3 else 92 + int(r) % 8 * 5)
    if live:
        if r < 57 or y > 0:
            return shade(TRIM, 12)
        return shade(TRIM, 72 if x % 14 < 2 else 32)
    return shade(PANEL, 42 if abs(x) < 2 or (x + 2 * y) % 32 < 2 else 83)


# Straight runs: first the lower strip, then the upper strip. The original
# 48 px Vault / oil rig panels come in two files (32 + 16 px). Project the
# full face across the pair so the X-braces and vent grilles stay intact.
WALL_RUNS = (
    (2, 0, 'va6000'), (5, 4, 'va7000'),
    (22, 20, 'enclav03'), (24, 23, 'enclav03'),
    (164, 162, 'va6000'), (177, 176, 'va5000'),
    (189, 187, 'va5000'), (192, 191, 'enclav01'),
    (197, 195, 'enclav05'), (200, 199, 'enclav05'),
    (205, 203, 'va7000'), (209, 207, 'va5000'),
    (212, 211, 'va6000'), (216, 215, 'va5000'),
    (244, 243, 'enclav01'), (246, 245, 'enclav01'),
)
# The old lava forms a dark service shaft. Pieces
# beside a room carry Diablo's low bone fence on the edge facing the room;
# they get a cut-away wall, low enough to show who stands behind it. Measured
# on generated levels 13-16 (`dPiece` dumps of FALLOUT_AUTOTEST_INTERIORS):
# side 0 = north-west edge, 1 = north-east edge. CORNERS touch a room only at
# their top vertex, where two cut walls meet.
FRONT = ({45, 47, 55, 57, 58, 60, 63, 69, 384, 386, 394, 396, 397, 399, 402, 408, 419},
         {49, 50, 55, 56, 59, 61, 62, 74, 388, 389, 394, 395, 398, 400, 401, 413, 418})
CORNERS = {64, 403, 417}
SHAFT_COVER = {135: -32, 140: 32}
CUT = 32


def void(piece):
    return 45 <= piece <= 80 or 384 <= piece <= 419 or piece >= 452


STATIONS = {
    13: {304: 'comp5', 308: 'v13comm', 314: 'encl09'},
    14: {304: 'medtbl01', 308: 'scomp1', 314: 'encl09'},
    15: {304: 'holo', 308: 'gtank01', 314: 'scomp2'},
    16: {304: 'power1', 308: 'encl33', 314: 'encl09'},
}
# Two digits in the overhead lift indicator, in door coordinates.
DIGITS = {
    1: ('010', '110', '010', '010', '111'),
    3: ('111', '001', '111', '001', '111'),
    4: ('101', '101', '111', '001', '001'),
    5: ('111', '100', '111', '001', '111'),
    6: ('111', '100', '111', '101', '111'),
}
PANELS = {piece: (name, part) for a, b, name in WALL_RUNS for part, piece in enumerate((a, b))}
# Another straight run shares piece 22.
PANELS[259] = PANELS[20]


class Vault:
    def __init__(self, ts, level=13):
        self.level = level
        self.deck = [l.flagstones(ts.floor_image(n)) for n in ('plt1000', 'plt2000', 'plt3000', 'encl01', 'encl03', 'encl04', 'encl05', 'encl06')]
        self.grate = l.flagstones(ts.floor_image('grt2000'))
        self.art = {}
        self.ts = ts
        self.platform = platform_tiles(ts)

    def picture(self, name):
        if name not in self.art:
            self.art[name] = props.picture(self.ts.master, self.ts.f2pal, name)
        return self.art[name]

    def floor(self, piece, solid):
        im = {}
        trench = void(piece)
        # One grate per floor megatile at most: pairs on every second tile were noise.
        grate = piece in (148, 159, 219, 232)
        marker = piece in (81, 82, 119, 420, 421)
        tile, mean = self.deck[4 + piece % 4 if marker else 3 if grate or trench else piece % 3]
        # Alternate whole service bays, never isolated checkerboard squares.
        bay = piece in (148, 152, 153, 154, 158, 159, 160, 161)
        if bay and self.level == 16:
            grate = False
            tile, mean = self.grate
        for y in range(32):
            for x in range(64):
                edge = min(x, 63 - x) // 2
                if not 16 - edge <= y <= 16 + edge:
                    continue
                # Keep the actual plate joints and the Enclave's inset strip lights.
                value = tile[y][x]
                if trench:
                    # Deep cable runs continue through the repeated void
                    # diamonds. Keep them below the darkest walkable deck.
                    cross = (x + 2 * y) % 64
                    along = (x - 2 * y) % 64
                    value = 6
                    if 24 <= cross < 40:
                        value = (16, 29, 36, 24, 16, 6, 6, 6)[cross % 8]
                    if along < 9:
                        value = (16, 36, 24, 24, 24, 24, 24, 16, 6)[along]
                    color = shade(TRIM, value)
                elif marker or grate:
                    if marker and value > mean + 25:
                        color = shade(BLUE, value * 1.22)
                    else:
                        color = shade(TRIM, value * 1.61)
                else:
                    value = 85 + (value - mean) * .74
                    if bay:
                        value += {13: -13, 14: 20, 15: -16, 16: -17}[self.level]
                    if self.level == 14:
                        value += 9
                    if solid or self.ts.sol[piece] == 8:
                        value *= .64 if solid else .84
                    color = shade(FLOOR, value)
                # Give each entrance a recessed caution strip at the sill.
                if marker and -31 <= 2 * y - x < -22:
                    color = shade(BRASS, 155) if (x + y) % 12 < 6 else shade(TRIM, 26)
                # The service island and its flanking intake slots share a 2x2
                # megatile. Shade the deck just outside the housing.
                if piece in (312, 313, 315):
                    dx, dy = {312: (32, -16), 313: (64, 0), 315: (32, 16)}[piece]
                    u, v = x - 32 + dx, 2 * (y - 16 + dy)
                    depth, along = abs(u) + abs(v) - 32, abs(u) - abs(v)
                    if depth < 17:
                        color = shade(TRIM, 38 + depth * 3)
                        if 4 <= depth <= 12 and abs(along) < 27:
                            color = shade(TRIM, 105 if depth == 12 or along % 8 < 2 else 29)
                if piece in self.platform:
                    dx, dy, live = self.platform[piece]
                    color = lift(x - 32 + dx, y - 16 + dy, live, color)
                if piece in (129, 130, 131, 132):
                    # Downward access shaft in the middle of megatile 43.
                    dx, dy = ((0, -16), (32, 0), (-32, 0), (0, 16))[piece - 129]
                    color = lift((x - 32 + dx) * 3, (y - 16 + dy) * 3, True, color)
                if piece in (82, 119, 421):
                    # Previous floor, next floor and town have different silhouettes.
                    u, v = x - 32, 2 * y - 32
                    if abs(u) + abs(v) < 27:
                        color = shade(TRIM, 31)
                        if piece == 421:
                            marked = (abs(u) <= 11 and -4 <= v <= 10 and (abs(u) > 3 or v <= 1)
                                      or -15 <= v <= -4 and abs(u) <= v + 15)
                        else:
                            direction = v if piece == 82 else -v
                            marked = (abs(u) <= 12 and -13 <= direction - abs(u) <= -7
                                      or abs(u) <= 3 and -8 <= direction <= 13)
                        if marked:
                            color = shade(BRASS if piece == 119 else BLUE, 196)
                im[x, 224 + y] = color
        return im

    def parapet(self, im, side):
        """Stand on the room edge so the shaft cannot notch the base."""
        art = self.picture('walls/va1000')
        for u in range(32):
            x = 63 - u if side else u
            base = 240 - u // 2
            top = (art.width - 1 - u + 2) // 4
            for h in range(CUT):
                src = art.getpixel((u, top + (98 - h) * 102 // 98))
                color = metal(src, (.85 if side else 1.04) * min(1, .48 + h / 26))
                if 16 <= h <= 21:
                    color = shade(BLUE, (32, 99, 82, 82, 75, 38)[h - 16])
                im[x, base - h] = color
            for h, value in enumerate((156, 122, 122, 44)):
                im[x, base - CUT - h] = shade(TRIM, value)

    def cap(self, im, height, machinery, piece):
        """Continuous cut surface. Only the outer edges of a run catch light."""
        flags = self.ts.sol[piece] & 48
        for x in range(64):
            rise = min(x, 63 - x) // 2
            for y in range(15 - rise, 16 + rise):
                axis = x - 32 if flags == 16 else 31 - x
                across = abs(axis + 2 * (y - 15))
                value = 21
                if machinery:
                    # Twin runs of conduit on the lift roof, vents on low bases.
                    if height > 24:
                        value = (33, 54, 100, 63, 43, 26, 22, 22)[across % 8] if across < 16 else 32
                    else:
                        value = 32 if y % 3 else 92
                elif flags in (16, 32) and across >= 28:
                    value = 82 if across >= 30 else 43
                im[x, 224 + y - height] = shade(TRIM, value)

    def bulkhead(self, im, piece, height=88, machinery=False):
        """Both exposed faces of a full tile. Neighbours cover the inner faces."""
        style, part = PANELS.get(piece, ('va1000', None))
        for side in range(2):
            name = style if self.ts.sol[piece] & (16 << side) else 'va1000'
            plain = piece in (0, 2, 4, 5)
            if plain:
                name = 'enclav03' if self.level == 16 else 'va1000'
            if machinery:
                name = 'va6000'
            first = self.picture('walls/' + name)
            second = self.picture('walls/' + name[:-1] + str(int(name[-1]) + 1)) if part is not None and name == style and not plain else None
            for u in range(32):
                x = 31 - u if side else 32 + u
                base = 255 - u // 2
                sx = (32 * part + u) * 3 // 4 if second is not None else u
                art = first if sx < 32 else second
                sx %= 32
                top = (art.width - 1 - sx + 2) // 4
                light = .85 if side else 1.06
                if self.level == 14:
                    light *= 1.17
                if name.startswith('enclav'):
                    light *= 1.22
                for h in range(height + 1):
                    sy = top + (height - h) * 102 // height
                    color = metal(art.getpixel((sx, sy)), light * min(1, .46 + h / 29))
                    if h < 9:
                        color = shade(TRIM, (25, 36, 55, 85, 47, 42, 42, 28, 132)[h] * light)
                    elif height - h < 8:
                        color = shade(TRIM, (55, 126, 87, 67, 43, 36, 29, 116)[height - h] * light)
                    elif 16 <= h <= 21:
                        color = shade(BLUE, (32, 99, 82, 82, 75, 38)[h - 16] * light)
                    if plain and 22 <= h < height - 8:
                        if self.level == 14 and h in (45, 46):
                            color = shade(PANEL, (103 if h == 45 else 154) * light)
                        elif self.level == 15 and 39 <= h <= 70:
                            # Smoked observation glass with a reflected strip.
                            value = 44 + (h - 39) * 1.4
                            if h in (39, 40, 69, 70):
                                value = 140 if h == 39 else 23
                            elif 8 <= (u + h // 2) % 32 <= 11:
                                value += 18
                            color = shade(TRIM, value * light)
                        elif self.level == 16 and 59 <= h <= 69:
                            color = shade(TRIM, (23, 50, 95, 62, 33, 20, 49, 112, 78, 45, 24)[h - 59] * light)
                    if u < 2 and not machinery and part is None:
                        color = shade(TRIM, 126 if u == 1 else 40)
                    if machinery and height > 24 and height - 15 <= h <= height - 11 and 7 <= u <= 24:
                        color = shade(BLUE, 186 if 8 <= u <= 23 and height - 14 <= h <= height - 12 else 30)
                    if machinery and height > 24 and h == height - 13 and 9 <= u <= 22:
                        color = 12
                    im[x, base - h] = color
        self.cap(im, height, machinery, piece)

    def elevator(self, im, pos, town):
        # The three solid tiles behind triggers 82 and 421 form one elevator
        # frontage. Deskew the original door and mirror its projection only,
        # so the vault number on the emergency exit remains legible.
        door = self.picture('v13doorf' if town else 'vdoorf')
        for x in range(32):
            u = {91: 0, 92: 1, 87: 2}[pos] * 32 + x
            for h in range(90):
                base = 240 + x // 2
                if 16 <= u < 80 and 4 <= h <= 72:
                    sx = (u - 16) * 52 // 64
                    sy = (51 - sx) // 4 + (72 - h) * 65 // 69
                    px = door.getpixel((sx, sy))
                    color = metal(px, 1.57) if px[3] else shade(TRIM, 24)
                    if u in (47, 48) and not town:
                        color = shade(TRIM, 20 if u == 47 else 143)
                    if 15 < h < 22 and 18 <= u <= 77:
                        color = shade(BRASS, 145) if (u + h) % 8 < 4 else shade(TRIM, 28)
                    if not town and 36 <= h <= 55 and abs(u - 48) <= 10:
                        if 0 <= 55 - h - abs(u - 48) <= 3:
                            color = shade(BLUE, 185)
                elif 78 <= h <= 81 and 25 <= u <= 70:
                    color = shade(BLUE if town else BRASS, 175)
                elif 38 <= h <= 48 and 84 <= u <= 90:
                    color = shade(RED if h > 42 else BLUE, 176)
                else:
                    color = shade(TRIM, 146 if u in (12, 81) or h in (2, 73, 84) else 47)
                # Recessed seal and ribbed steel surround. Round both shoulders
                # in door coordinates before projecting the three pieces.
                dx, dy = max(0, abs(u - 47.5) - 18), max(0, h - 58)
                radius = math.hypot(dx, dy)
                if 13 <= radius < 21:
                    rib = int(14 * math.atan2(dy, dx) if dx and dy else u if dy else h)
                    value = (27, 55, 138, 108, 86, 74, 44, 23)[int(radius) - 13]
                    color = shade(PANEL, value * (.48 if rib % 5 == 0 else 1))
                elif radius >= 21 and 59 < h < 79:
                    color = shade(TRIM, 42)
                if 35 <= u <= 60 and 76 <= h <= 89:
                    color = shade(TRIM, 20)
                    col, row = (u - 40) // 2, (87 - h) // 2
                    if 0 <= row < 5 and 0 <= col < 8 and col % 4 < 3:
                        digit = 1 if col < 4 else self.level % 10
                        if DIGITS[digit][row][col % 4] == '1':
                            color = shade(BLUE, 190)
                if h == 3 and 20 <= u < 76:
                    color = 10 + (u - 20) // 10
                im[x, base - h] = color

    def draw(self, piece):
        # The engine fixes an erroneous SOL flag on 210 when loading.
        solid = piece != 210 and self.ts.sol[piece] & 1
        im = self.floor(piece, solid)
        if piece in SHAFT_COVER:
            # Megatile 44 puts void piece 48 beside the shaft. Both neighbours
            # drawn after it (135 south-east, 140 south-west) lay deck over it.
            shift = SHAFT_COVER[piece]
            for (x, y), color in self.floor(16, False).items():
                if 0 <= x + shift < 64:
                    im[x + shift, y - 16] = color
        if void(piece):
            for side in range(2):
                if piece in FRONT[side]:
                    self.parapet(im, side)
            if piece in CORNERS:
                for x in range(30, 34):
                    for h in range(CUT + 4):
                        im[x, 224 - h] = shade(TRIM, 140 if h >= CUT else 70 + 14 * (x - 30))
            return im
        if not solid:
            return im
        if piece in STATIONS[self.level]:
            # Solid single-tile obstacles are service islands with a common plinth.
            name = STATIONS[self.level][piece]
            pic = self.picture(name)
            pic = pic.crop(pic.getbbox())
            height = 12 if name == 'encl09' else 7
            self.bulkhead(im, piece, height, True)
            if name == 'encl09':
                # The fan lies flat in the extractor grating.
                overlay(im, pic, 11, 230 - height, (42, 20), light=1.65)
            else:
                if name == 'encl33':
                    # Ignore isolated registration pixels beneath the valve.
                    rows = [y for y in range(pic.height) if sum(pic.getpixel((x, y))[3] > 127 for x in range(pic.width)) >= 3]
                    pic = pic.crop((0, rows[0], pic.width, rows[-1] + 1))
                scale = min(46 / pic.width, 51 / pic.height)
                w, h = round(pic.width * scale), round(pic.height * scale)
                overlay(im, pic, (64 - w) // 2, 248 - height - h, (w, h), light=1.55)
                if name == 'scomp2':
                    # A moving readout in the original sample canister.
                    for y in range(209, 229):
                        for x in range(29, 34):
                            im[x, y] = 7 + (y - 209) // 3 if x in (30, 31, 32) else shade(TRIM, 34)
        elif 85 <= piece <= 100 or 424 <= piece <= 439:
            pos = piece - 339 if piece >= 424 else piece
            self.bulkhead(im, piece, 96, True)
            if pos in (91, 92, 87):
                self.elevator(im, pos, piece >= 424)
        elif 125 <= piece <= 141:
            if piece == 135:
                overlay(im, self.picture('comp2'), 6, 185, (52, 60))
            elif piece in (125, 126, 141):
                # Short rail at the shaft lip leaves a view of the opening.
                for x in range(32):
                    base = 240 + x // 2
                    for h in range(25):
                        if h < 6 or h >= 21 or x in (0, 1, 30, 31):
                            im[x, base - h] = shade(BRASS if h >= 21 else TRIM, 145 if h in (5, 24) else 70)
            else:
                self.bulkhead(im, piece, 68, True)
        else:
            self.bulkhead(im, piece)
            # Mount fixtures inside the visible face. A freestanding desk
            # here would be bisected by the following section of wall.
            fittings = {187: 'encl03', 191: 'vent2', 197: 'encl03',
                        203: 'encl03', 209: 'vent1', 216: 'vent2'}
            if piece in fittings:
                right = bool(self.ts.sol[piece] & 16)
                art = self.picture(fittings[piece])
                overlay(im, art.crop(art.getbbox()), 37 if right else 5, 178, (22, 20), light=1.6)
        return im


def landing(vault):
    """Two solid lift jambs and three sections of inlaid service conduit per floor."""
    frames = []
    for left, right, stripe in (('comp5', 'v13comm', BLUE), ('medtbl04', 'scomp2', PANEL),
                                ('gtank01', 'comp2', BRASS), ('power1', 'glcomp02', RED)):
        for slot, name in enumerate((left, right)):
            art = vault.picture(name)
            width = 42 if slot == 0 else 44
            scale = min(width / art.width, 80 / art.height)
            w, h = round(art.width * scale), round(art.height * scale)
            im = {}
            overlay(im, art, 0 if slot == 0 else 64 - w, 95 - h, (w, h), flip=slot == 1, light=1.6)
            frame = c.Canvas(64, 96)
            for (x, y), color in im.items():
                frame.px[y * 64 + x] = color
            frames.append(c.encode_cel_frame(frame))

        for section in ('head', 'run', 'end'):
            frame = c.Canvas(64, 32)
            for y in range(32):
                for x in range(64):
                    u, v = x - 32 + 2 * (y - 16), 32 - x + 2 * (y - 16)
                    if abs(u) > 12 or not -32 <= v < 32 or section == 'end' and v > 9:
                        continue
                    color = shade(TRIM, 34)
                    if abs(u) >= 10:
                        color = shade(PANEL, 114)
                    elif section == 'end' and v > -8:
                        color = shade(stripe, 170) if abs(v) < 4 else shade(TRIM, 64)
                    elif 3 <= abs(u) <= 7:
                        color = shade(stripe, 162 if section == 'head' else 120)
                    if section == 'head' and stripe == PANEL and abs(v) < 14:
                        color = shade(RED, 196) if abs(u) < 4 or abs(v) < 4 else shade(PANEL, 172)
                    frame.px[y * 64 + x] = color
            frames.append(c.encode_cel_frame(frame))
    # The engine keeps the bottom 32 rows when cutting foreground walls.
    # Bridge both faces with the same closed top used by the tall version.
    for piece in (0, 4):
        frame = c.Canvas(64, 64)
        im = {}
        vault.bulkhead(im, piece, 24)
        for (x, y), color in im.items():
            frame.px[(y - 192) * 64 + x] = color
        frames.append(c.encode_cel_frame(frame))
    # Light bars on selected straight wall sections, projected on the
    # front face. Keep a static diffuser when palette cycling is disabled.
    for side in (0, 1):
        frame = c.Canvas(64, 96)
        for u in range(4, 28):
            x = 31 - u if side else 32 + u
            for h in range(70, 79):
                color = shade(TRIM, 132 if h == 78 else 33)
                if 6 <= u <= 25 and 72 <= h <= 76:
                    color = 13 if h == 74 else shade(PANEL, 175 if h in (73, 75) else 102)
                frame.px[(95 - u // 2 - h) * 64 + x] = color
        frames.append(c.encode_cel_frame(frame))
    c.write(r'data\fallout\vaultlanding.cel', c.build_group(frames))


def store(ts, piece, im):
    for k in range(16):
        x0, y0 = k % 2 * 32, k // 2 * 32
        block = {(x - x0, y - y0): v for (x, y), v in im.items() if x0 <= x < x0 + 32 and y0 <= y < y0 + 32}
        entry = 0
        if block:
            data = l.block_transparent(lambda x, y: block.get((x, y)))
            floor = k >= 14 and (piece == 210 or not ts.sol[piece] & 5)
            entry = ts.frames.add(data, 1, k % 2 if floor else None)
        struct.pack_into('<H', ts.min, piece * 32 + k * 2, entry)


def convert(mpq, master, f2pal, cmap):
    for level in HUES:
        ts = l.Tileset(mpq, master, f2pal, 'l4data', 'l4', 'l4_1.pal', 16)
        ts.frames = l.Frames([])
        vault = Vault(ts, level)
        for piece in range(ts.first_piece):
            store(ts, piece, vault.draw(piece))
        if level == 13:
            landing(vault)
            ts.save()
        else:
            prefix = f'{ts.prefix}_{level}'
            c.write(prefix + '.cel', c.build_group(ts.frames.frames))
            c.write(prefix + '.min', bytes(ts.min))
        path = f'{ts.prefix}_{level - 12}.pal'
        c.write(path, palette(mpq.read(path), level))
