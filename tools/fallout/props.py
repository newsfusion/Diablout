"""Fallout props for the objects of levels 1-4: temple fire bowls, coffins, staked bodies in the Butcher's room, theme rooms,
Leoric's crypt, chests and wall traps.

Every object keeps Diablo's file name, frame count and frame size, so placement, collision and animation stay the engine's.
"""
from PIL import Image, ImageDraw

import math

import convert as c
import d1gfx
import frm
import items
import level

# Brazier: Diablo's l1braz.cel holds only the flame, the stand is part of level piece 269 (level.py blanks it).
BOWL = 'tempsf06'
BOWL_FOOT = (32, 147)  # Middle of the tile in the 64x160 frame, where Diablo's stand stood.
BOWL_DIM = 5  # Ramp steps below the usual object brightness: the bowl is rusty iron and always stands in its own light.
# Sarcophagus: a wooden coffin on trestles. Frame 0 is closed, the lid slides off toward the back over the others.
COFFIN = 'coffin07'
COFFIN_SCALE = 1.25  # The sarcophagus blocks two tiles, Fallout's coffin alone would look lost on them.
COFFIN_AT = (72, 93)  # Middle and lowest row of Diablo's sarcophagus in its 128x96 frame.
LID = ((0, 18), (62, 0), (69, 0), (73, 8), (51, 19), (0, 21))  # The lid's top face in the picture: foot end left, shoulders, head end right.
LID_SLIDE = (-4.0, -3.0)  # Pixels per frame, across the coffin toward the back.
LID_DROPPED = (-13, -1)  # In the last frame the lid has fallen off and leans behind the coffin.
COFFIN_DIM = 1  # Ramp steps below the usual object brightness. Its wood lands on the sand ramp, the floor's color (the brown ramp turns salmon when lit); three steps darker it is a black shape a few tiles from the light.
# Contact patches at the feet in coffin07. Leave the paving visible between
# them: the trestles stand clear of the ground, unlike a solid stone tomb.
COFFIN_FEET = ((19, 47), (67, 33))
LID_RIM = 3  # The coffin's wall, seen from above when the lid is off.
INSIDE = (0, 0, 0)  # Black like a cast shadow, so it is not brightened with the wood.
RIM_SHADE = .65
# Torture victims -> bodies on stakes (solid), hanging souls -> bodies on the floor (walkable). '-' mirrors a picture.
STAKED = {'tnudem': ('stake01', 'stake02', 'stake03', 'stake05'), 'tnudew': ('stake04', 'stake06', '-stake02')}
LYING = {'tsoul': ('dead01', 'dead02', 'dead03', 'dead04', 'v13bones', '-dead01')}
SHADOW_LUMA = 24  # Fallout paints cast shadows near black. They stay black here instead of being brightened with the object.
FOOT_RISE = 14  # A pole's foot above the frame's bottom row: the middle of the tile.
LYING_RISE = 22
FIRE_RAMPS = range(144, 160)  # Yellow and orange. Dark browns land on their dark end, which stays bright in the dark.
RED_AND_FIRE = range(136, 160)  # Wood has no blood: its dark edges would land on the red ramp as speckle.


def art_path(name):
    """'name' is a scenery picture, 'items/name' one from another art folder."""
    return 'art/%s.frm' % name if '/' in name else 'art/scenery/%s.frm' % name


def picture(master, f2pal, name):
    """A scenery picture (or 'items/name') as RGBA, '-name' mirrored."""
    mirrored, name = name.startswith('-'), name.lstrip('-')
    fr = frm.Frm(master.read(art_path(name))).dirs[0][0]
    image = Image.new('RGBA', (fr.w, fr.h))
    image.putdata([(0, 0, 0, 0) if p == 0 else f2pal[p] + (255,) for p in fr.px])
    return image.transpose(Image.FLIP_LEFT_RIGHT) if mirrored else image


class Painter:
    """Draws RGBA pictures into Diablo frames, in the colors that are stable across levels."""

    def __init__(self, cmap, avoid=FIRE_RAMPS, shadow=SHADOW_LUMA):
        self.cmap, self.avoid, self.shadow, self.cache = cmap, avoid, shadow, {}

    def color(self, rgb):
        if rgb not in self.cache:
            self.cache[rgb] = 0 if sum(rgb) < 3 * self.shadow else self.nearest(rgb)
        return self.cache[rgb]

    def nearest(self, rgb):
        d1 = self.cmap.d1
        return min((i for i in self.cmap.stable if i not in self.avoid), key=lambda i: 2 * (d1[i][0] - rgb[0]) ** 2 + 4 * (d1[i][1] - rgb[1]) ** 2 + 3 * (d1[i][2] - rgb[2]) ** 2)

    def canvas(self, image, width, height, anchor, at):
        """The picture with its point `anchor` on the frame's point `at`."""
        canvas = c.Canvas(width, height)
        x0, y0 = at[0] - anchor[0], at[1] - anchor[1]
        data = image.load()
        for y in range(image.height):
            for x in range(image.width):
                r, g, b, a = data[x, y]
                if a < 128:
                    continue
                if not (0 <= x0 + x < width and 0 <= y0 + y < height):
                    raise SystemExit('a prop picture does not fit its %dx%d frame' % (width, height))
                canvas.px[(y0 + y) * width + x0 + x] = self.color((r, g, b))
        return canvas


def foot(image):
    """Where a standing picture touches the ground: the middle of its lowest rows."""
    alpha = image.getchannel('A')
    box = alpha.getbbox()
    xs = [x for y in range(box[3] - 3, box[3]) for x in range(box[0], box[2]) if alpha.getpixel((x, y)) >= 128]
    return sum(xs) // len(xs), box[3] - 1


def middle(image):
    box = image.getchannel('A').getbbox()
    return (box[0] + box[2]) // 2, (box[1] + box[3]) // 2


def brazier(mpq, master, f2pal, painter):
    original = original_frames(mpq, "l1braz", 64)
    bowl = picture(master, f2pal, BOWL)
    stand = painter.canvas(bowl, 64, original[0][1], foot(bowl), BOWL_FOOT)
    steps = max(0, items.lift_for(stand) - BOWL_DIM)
    stand.px = [None if v is None else items.unpinked(level.lifted(v, steps)) for v in stand.px]
    flames = fire_frames(master, f2pal, painter, 1)
    rim = BOWL_FOOT[1] - foot(bowl)[1] + bowl.getchannel('A').getbbox()[1] + 11
    save('objects\\l1braz.cel', lit_frames(stand, flames, len(original), [(32, rim, 0)], cycles=2))


def coffin_frames(image, count):
    """The closed coffin, then its lid sliding off the back and the dark inside showing."""
    pad = (int(-LID_SLIDE[0] * count) + 2, int(-LID_SLIDE[1] * count) + 2)
    alpha = image.getchannel('A').load()
    face = Image.new('L', image.size)
    ImageDraw.Draw(face).polygon(LID, fill=255)
    lid = {(x, y) for y in range(image.height) for x in range(image.width) if face.getpixel((x, y)) and alpha[x, y] >= 128}
    reach = range(-LID_RIM, LID_RIM + 1)
    rim = {p for p in lid if any((p[0] + i, p[1] + j) not in lid for i in reach for j in reach)}
    opened, cover = image.copy(), Image.new('RGBA', image.size)
    for p in lid:
        r, g, b, a = image.getpixel(p)
        cover.putpixel(p, (r, g, b, a))
        opened.putpixel(p, (int(r * RIM_SHADE), int(g * RIM_SHADE), int(b * RIM_SHADE), 255) if p in rim else INSIDE + (255,))
    frames = []
    for n in range(count):
        frame = Image.new('RGBA', (image.width + 2 * pad[0], image.height + pad[1] + 4))
        for x, y in COFFIN_FEET:
            for dx in range(-2, 11):
                for dy in range(-1, 2):
                    if dx < 4 or (dx + dy) % 2 == 0:
                        frame.putpixel((pad[0] + x + dx, pad[1] + y + dy - dx // 2), (0, 0, 0, 255))
        if n == count - 1:
            frame.alpha_composite(cover, (pad[0] + LID_DROPPED[0], pad[1] + LID_DROPPED[1]))
        frame.alpha_composite(opened if n else image, pad)
        if 0 < n < count - 1:
            frame.alpha_composite(cover, (pad[0] + round(LID_SLIDE[0] * n), pad[1] + round(LID_SLIDE[1] * n)))
        frames.append(frame)
    return frames, pad


def coffin(mpq, master, f2pal, painter):
    original = d1gfx.decode_sprite(mpq.read('objects\\sarc.cel'), False, 128)[0]
    image = picture(master, f2pal, COFFIN)
    box = image.getchannel('A').getbbox()
    frames, pad = coffin_frames(image, len(original))
    anchor = (round((pad[0] + (box[0] + box[2]) / 2) * COFFIN_SCALE), round((pad[1] + box[3]) * COFFIN_SCALE) - 1)
    canvases = []
    for frame in frames:
        # Nearest neighbor: a smooth filter mixes the edge with the transparent black around it, which leaves dark speckle.
        big = frame.resize((round(frame.width * COFFIN_SCALE), round(frame.height * COFFIN_SCALE)), Image.NEAREST)
        canvas = painter.canvas(big, original[0][0], original[0][1], anchor, COFFIN_AT)
        canvases.append(canvas)
    steps = max(0, items.lift_for(canvases[0]) - COFFIN_DIM)
    c.write('objects\\sarc.cel', c.build_group([items.lit(canvas, steps) for canvas in canvases]))


def bodies(mpq, master, f2pal, painter, table, anchor_of, rise):
    for name, arts in table.items():
        rel = 'objects\\%s.cel' % name
        original = d1gfx.decode_sprite(mpq.read(rel), False, 128)[0]
        if len(arts) != len(original):
            raise SystemExit('%s has %d frames, %d pictures given' % (name, len(original), len(arts)))
        frames = []
        for (w, h, _, _), art in zip(original, arts):
            image = picture(master, f2pal, art)
            canvas = painter.canvas(image, w, h, anchor_of(image), (w // 2, h - rise))
            frames.append(items.lit(canvas, items.lift_for(canvas)))
        c.write(rel, c.build_group(frames))


def pictures(master, f2pal, name):
    """All frames of a scenery or item animation as RGBA pictures of one size, aligned the way Fallout draws them."""
    frames = frm.Frm(master.read(art_path(name))).dirs[0]
    x = y = 0
    boxes = []
    for fr in frames:
        x, y = x + fr.ox, y + fr.oy
        boxes.append((x - fr.w // 2, y - fr.h + 1, fr))
    left, top = min(b[0] for b in boxes), min(b[1] for b in boxes)
    right, bottom = max(b[0] + b[2].w for b in boxes), max(b[1] + b[2].h for b in boxes)
    images = []
    for bx, by, fr in boxes:
        image = Image.new('RGBA', (right - left, bottom - top))
        part = Image.new('RGBA', (fr.w, fr.h))
        part.putdata([(0, 0, 0, 0) if p == 0 else f2pal[p] + (255,) for p in fr.px])
        image.paste(part, (bx - left, by - top))
        images.append(image)
    return images


def scaled(image, factor):
    """Nearest neighbor, see coffin()."""
    if factor == 1:
        return image
    return image.resize((max(1, round(image.width * factor)), max(1, round(image.height * factor))), Image.NEAREST)


def despeckled(image):
    """Only the largest connected part of the picture (pswitch has stray pixels far below the switch)."""
    w, h = image.size
    alpha = image.getchannel('A').load()
    seen, best = set(), set()
    for start in ((x, y) for y in range(h) for x in range(w) if alpha[x, y]):
        if start in seen:
            continue
        part, todo = set(), [start]
        while todo:
            x, y = todo.pop()
            if (x, y) in seen or not (0 <= x < w and 0 <= y < h) or not alpha[x, y]:
                continue
            seen.add((x, y))
            part.add((x, y))
            todo += [(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)]
        if len(part) > len(best):
            best = part
    out = Image.new('RGBA', image.size)
    src, dst = image.load(), out.load()
    for x, y in best:
        dst[x, y] = src[x, y]
    return out


def tinted(image, rgb, amount):
    """The picture's colors moved toward rgb by amount (0-1)."""
    out = image.copy()
    data = out.load()
    for y in range(image.height):
        for x in range(image.width):
            r, g, b, a = data[x, y]
            if a:
                data[x, y] = tuple(round(v + (t - v) * amount) for v, t in zip((r, g, b), rgb)) + (a,)
    return out


def hued(image, rgb, amount):
    """As tinted(), but each pixel keeps its brightness: dark insides stay dark."""
    out = image.copy()
    data = out.load()
    scale = 1 / max(1, sum(rgb) / 3)
    for y in range(image.height):
        for x in range(image.width):
            r, g, b, a = data[x, y]
            if a:
                light = (r + g + b) / 3 * scale
                data[x, y] = tuple(min(255, round(v + (t * light - v) * amount)) for v, t in zip((r, g, b), rgb)) + (a,)
    return out


def flipped(image):
    return image.transpose(Image.FLIP_LEFT_RIGHT)


def bottom(image):
    """The middle of a picture's lowest row: where a lying or squat picture touches the ground."""
    box = image.getchannel('A').getbbox()
    return (box[0] + box[2]) // 2, box[3] - 1


def scene(size, parts):
    """An RGBA frame with each (picture, anchor, at) pasted in order, the picture's point `anchor` on the frame's point `at`."""
    frame = Image.new('RGBA', size)
    for image, anchor, at in parts:
        x, y = at[0] - anchor[0], at[1] - anchor[1]
        box = image.getchannel('A').getbbox()
        if box and (x + box[0] < 0 or y + box[1] < 0 or x + box[2] > size[0] or y + box[3] > size[1]):
            raise SystemExit('a prop picture (%dx%d at %d,%d) does not fit its %dx%d frame' % ((box[2] - box[0], box[3] - box[1], x + box[0], y + box[1]) + size))
        frame.alpha_composite(image, (x, y))
    return frame


def painted(painter, frames, steps=None):
    """Indexed canvases of RGBA frames, all lifted by the first frame's steps so an animation does not flicker."""
    canvases = [painter.canvas(f, f.width, f.height, (0, 0), (0, 0)) for f in frames]
    if steps is None:
        steps = items.lift_for(canvases[0])
    for canvas in canvases:
        canvas.px = [None if v is None else items.unpinked(level.lifted(v, steps)) for v in canvas.px]
    return canvases


def dimmed(painter, frames, dim):
    """As painted(), this many ramp steps darker than the usual object brightness."""
    first = painter.canvas(frames[0], frames[0].width, frames[0].height, (0, 0), (0, 0))
    return painted(painter, frames, max(0, items.lift_for(first) - dim))


def save(rel, canvases):
    c.write(rel, c.build_group([c.encode_cel_frame(canvas) for canvas in canvases]))


def original_frames(mpq, name, width):
    return d1gfx.decode_sprite(mpq.read('objects\\%s.cel' % name), False, width)[0]


# Theme rooms. These files are global: the same objects stand in the catacombs, caves and hell (decap also as the slain hero on
# level 9), in the Temple of Trials look. All colors are the stable ones (128-255); they have no green.
# Shrines: a carved Arroyo stone with a burning offering in a bowl in front. Diablo's file holds two looks of 11 frames; a shrine
# rests on the first frame of its look and plays the rest once when used. Here the stone glows up and fades and the offering goes out.
SHRINES = {'lshrineg': 50, 'rshrineg': 78}  # Middle of the stone's foot in the 128x128 frame: against the wall behind it.
SHRINE_STONES = ('head2', 'head3')  # One per look; the right-hand shrine shows them mirrored.
SHRINE_FOOT = 106
SHRINE_BOWL = (12, 10)  # The bowl stands this far right of and below the stone's foot.
SHRINE_GLOW = (140, 165, 255)  # Pale blue.
SHRINE_GLOW_PEAK = .3
SHRINE_SCALE = .75  # Diablo's shrine is about 80 pixels high.
SHRINE_SHADOW = 8  # Lower than SHADOW_LUMA: the stone's dark crevices would turn to black speckle.
OFFERING_FLAME_SCALE = .3
OFFERING_SINK = 9  # The flame stands this many rows below the top of the bowl's pestle, in the middle of the bowl.
# Candles (shrine and library rooms, Lazarus): there are no candles in Fallout, so a small temple fire bowl with a small flame.
CANDLE_SCALE = .55
CANDLE_FOOT = (48, 86)
CANDLE_FLAME_SCALE = .5
# Skeleton rooms: radiation banners on stands (the ghouls' cult), a burning fire pit, a lectern.
BANNER = 'chdflag3'
BANNER_SCALE = .5
BANNER_FOOT = (48, 84)
SKULL_FIRE = 'firepit'  # 12 frames; skulfire loops the first 11, goatshrn the first 10. The cut is lost in the flicker.
SKULL_FIRE_SCALE = .8
FIRE_FOOT = (48, 86)
FIRE_DIM = 3  # The pit's stone is pale gray; lifted to the usual brightness it shines white.
# Goat shrine: a fire bowl between two bone totems.
GOAT_FIRE = 'firepit'  # firpit01/02 carry a piece of wall behind the fire.
GOAT_FIRE_SCALE = .6
GOAT_TOTEMS = ('sklpole1', '-sklpole2')
GOAT_TOTEM_SCALE = .75
GOAT_TOTEM_FEET = ((24, 80), (72, 80))
# Lecterns: a small table on one foot (two looks: as drawn and mirrored), deskewed, in the dark wood of the bookcases; a book on top, open, or taken.
PODIUMS = ('table1', '-table1')  # A small table on one foot: a book stand. The pulpits ccpodium/bspodium read as boxes.
BOOK = 'items/book'
LECTERN_RAMPS = (192, 176)
PODIUM_SCALE = .75  # Fallout's table is wider than Diablo's lectern.
BOOK_SINK = 7  # The book lies this many rows below the podium's top edge, on its top face.
OPEN_BOOK_SPREAD = 7
PAPER = (230, 220, 185)  # An open book shows its pages.
PAGES = .6
LECTERN_FOOT = (48, 86)
# Frame lists: (podium, book, cover) with book None (taken), 'closed' or 'open', cover a color the book is tinted toward or None.
BLUE, RED, GRAY = (70, 90, 170), (165, 45, 35), (175, 175, 175)  # The story book's three volumes, as in Diablo.
LECTERNS = {
    'book2': ((0, 'closed', None), (0, 'open', None), (0, None, None), (1, 'closed', RED), (1, 'open', RED), (1, None, None)),
    'book1': ((1, 'closed', BLUE), (1, 'open', BLUE), (1, None, None), (1, 'closed', BLUE), (1, 'open', BLUE), (1, None, None)),
    'bkslbrnt': ((1, 'closed', BLUE), (1, 'open', BLUE), (1, 'closed', RED), (1, 'open', RED), (1, 'closed', GRAY), (1, 'open', GRAY)),
}
COVER = .5
# Bookcases: frames 1-4 are left empty, right empty, left full, right full (frames 5-8 repeat them). The library places the left
# one (3) against a wall on the tile's north-west edge, the right one (4) against the north-east edge. Fallout's long shelves
# (`bkshlf1/2`) stand along its shallow wall axis: shortened to one tile, deskewed onto Diablo's slope (`fallout_to_diablo`) and
# mirrored for the other wall. Their wood stays dark and olive like in Fallout (lifted it turns pale yellow).
BOOKCASES = ('items/bkshlf2', 'items/bkshlf1')  # Fewer books, more books.
BOOKCASE_KEEP = (52, 14)  # Columns kept from the shelf's left end (side panel and books) and right end (the other side panel).
BOOKCASE_SCALE = .75
WOOD_RAMPS = (176, 192, 208)  # Blue gray, khaki and brown: the wood's own olive gray, no pink or plain gray.
WOOD_SHADOW = 8  # The dark shelf backs stay colors, not black holes.
# Decapitated bodies: bodies on the floor, like the souls in the torture rooms.
DECAPITATED = ('dead01', 'dead02', 'dead03', 'v13bones', '-dead01', '-dead02', '-dead03', 'bone01')
DECAP_MIDDLE = (48, 74)
# Burning stake with three staggered tongues of fire.
BURNING_STAKE = 'stake01'
STAKE_FOOT = (80, 140)
# Crucified skeletons in Leoric's crypt: bone totems that crumble like the barrels when hit.
CRUX = {'cruxsk1': 'sklpole1', 'cruxsk2': 'sklpole2', 'cruxsk3': 'sklpole3'}
CRUX_FOOT = (48, 110)
CRUX_REMAINS = .25  # Height left after the last frame.
LEVER = 'pswitch'
LEVER_FOOT = (48, 88)
SKULL_PILE = 'bone03'
SKULL_PILE_SCALE = .8
# Fountains: the temple's stone basin, filled. Frames animate ripples spreading from the middle.
BASIN = 'tempsf03'
BASIN_SURFACE = ((52, 24), (45, 15))  # Middle and radii of the liquid in the basin picture, inside the rim.
FOUNTAINS = {  # File: frame width, scale, foot of the basin, liquid color, frames of one loop (animLen in objdat), ramp steps darker.
    'bloodfnt': (96, .8, (48, 88), (150, 25, 25), 10, 0),
    'pfountn': (128, 1.1, (64, 120), (95, 120, 185), 10, 0),
    'mfountn': (128, 1.1, (64, 120), (95, 90, 50), 10, 3),  # Olive and dark: murky.
    'tfountn': (128, .85, (64, 88), (120, 135, 200), 4, 0),  # 8 frames in the file, the engine loops the first 4.
}
RIPPLE_LENGTH = 9  # Pixels between two ripples.
RIPPLE_DEPTH = .2
SURFACE_SHADE = .35  # The back of the surface lies in the rim's shadow.
TEAR_DROPS = ((-.4, -.2), (.3, .1), (-.1, .45), (.5, -.35))  # Where drops hit the tear fountain, as fractions of the radii.
LIQUID_AVOID = range(128, 160)  # The 8-step ramps do not darken with the light, fire colors glow.


def shrine_look(master, f2pal, name, size, frames, at, rest):
    """One look of a shrine: the stone with the bowl, glowing up and fading; the bowl's offering burns until the last frame."""
    stone = scaled(picture(master, f2pal, name), SHRINE_SCALE)
    full, empty = picture(master, f2pal, 'bowl1'), picture(master, f2pal, 'bowl2')
    out = []
    for k in range(frames):
        amount = SHRINE_GLOW_PEAK * math.sin(math.pi * k / (frames - 1))
        glowing = tinted(stone, SHRINE_GLOW, amount) if amount else stone
        bowl = empty if k == frames - 1 else full
        out.append(scene(size, [(glowing, foot(glowing), at), (bowl, foot(bowl), (at[0] + rest[0], at[1] + rest[1]))]))
    return out, full


def shrines(mpq, master, f2pal, painter):
    flame = fire_frames(master, f2pal, painter, OFFERING_FLAME_SCALE)[0]
    stone_painter = Painter(painter.cmap, painter.avoid, SHRINE_SHADOW)
    for name, x in SHRINES.items():
        original = original_frames(mpq, name, 128)
        look = len(original) // 2
        right = name.startswith('r')
        rest = (-SHRINE_BOWL[0] if right else SHRINE_BOWL[0], SHRINE_BOWL[1])
        frames = []
        for stone in SHRINE_STONES:
            part, bowl = shrine_look(master, f2pal, ('-' if right else '') + stone, (128, 128), look, (x, SHRINE_FOOT), rest)
            frames += part
        canvases = painted(stone_painter, frames)
        # The offering: a small flame in the bowl, gone in the last frame of each look.
        box = bowl.getchannel('A').getbbox()
        rim = (x + rest[0] + (box[0] + box[2]) // 2 - foot(bowl)[0], SHRINE_FOOT + rest[1] - (foot(bowl)[1] - box[1]) + OFFERING_SINK)
        px, w, h, base = flame
        for k, canvas in enumerate(canvases):
            if k % look != look - 1:
                overlay(canvas, px, w, h, rim[0] - base[0], rim[1] - base[1])
        save('objects\\%s.cel' % name, canvases)


def overlay(canvas, px, w, h, dx, dy):
    """Indexed pixels in stable colors over a canvas, shifted by (dx, dy)."""
    for y in range(h):
        for x in range(w):
            v = px[y * w + x]
            if v is not None and 0 <= x + dx < canvas.w and 0 <= y + dy < canvas.h:
                canvas.px[(y + dy) * canvas.w + x + dx] = v


def fire_frames(master, f2pal, painter, scale):
    """Isolate Fallout's animated embers and flames from the static stone firepit."""
    fire = Painter(painter.cmap, ())
    frames = []
    w, h = round(26 * scale), round(31 * scale)
    for image in pictures(master, f2pal, 'firepit'):
        core = image.crop((22, 0, 69, 29))
        core.putdata([(r, g, b, a if r >= 110 and r > b * 1.6 else 0) for r, g, b, a in core.getdata()])
        flame = core.resize((w, h), Image.BILINEAR)
        canvas = fire.canvas(flame, w, h, (0, 0), (0, 0))
        frames.append((canvas.px, w, h, (w // 2, h - 1)))
    return frames


def lit_frames(stand, flames, count, anchors, cycles=1):
    frames = []
    for i in range(count):
        canvas = c.Canvas(stand.w, stand.h)
        canvas.px = list(stand.px)
        for x, y, offset in anchors:
            px, w, h, base = flames[(i * cycles * len(flames) // count + offset) % len(flames)]
            overlay(canvas, px, w, h, x - base[0], y - base[1])
        frames.append(canvas)
    return frames


def candle(mpq, master, f2pal, painter):
    bowl = scaled(picture(master, f2pal, BOWL), CANDLE_SCALE)
    stand = scene((96, 96), [(bowl, foot(bowl), CANDLE_FOOT)])
    box = bowl.getchannel('A').getbbox()
    rim = (CANDLE_FOOT[0], CANDLE_FOOT[1] - (foot(bowl)[1] - box[1]) + 2)
    flames = fire_frames(master, f2pal, painter, CANDLE_FLAME_SCALE)
    count = len(original_frames(mpq, 'candle2', 96))
    base = painted(painter, [stand])[0]
    save('objects\\candle2.cel', lit_frames(base, flames, count, [(*rim, 0)]))


def banners(master, f2pal, painter):
    flag = scaled(picture(master, f2pal, BANNER), BANNER_SCALE)
    frames = [scene((96, 96), [(image, foot(image), BANNER_FOOT)]) for image in (flag, flipped(flag), flag)]
    save('objects\\banner.cel', painted(painter, frames))


def looped(mpq, name, frames):
    """The first frames of an animation, as many as Diablo's file has."""
    count = len(original_frames(mpq, name, 96))
    if len(frames) < count:
        raise SystemExit('%s has %d frames, the Fallout animation only %d' % (name, count, len(frames)))
    return frames[:count]


def fires(mpq, master, f2pal, painter):
    fire_painter = Painter(painter.cmap, ())
    pit = [scaled(image, SKULL_FIRE_SCALE) for image in pictures(master, f2pal, SKULL_FIRE)]
    frames = [scene((96, 96), [(image, bottom(pit[0]), FIRE_FOOT)]) for image in looped(mpq, 'skulfire', pit)]
    save('objects\\skulfire.cel', dimmed(fire_painter, frames, FIRE_DIM))
    bowl = [scaled(image, GOAT_FIRE_SCALE) for image in pictures(master, f2pal, GOAT_FIRE)]
    totems = [scaled(picture(master, f2pal, name), GOAT_TOTEM_SCALE) for name in GOAT_TOTEMS]
    frames = [scene((96, 96), [(t, foot(t), at) for t, at in zip(totems, GOAT_TOTEM_FEET)] + [(image, bottom(bowl[0]), FIRE_FOOT)])
              for image in looped(mpq, 'goatshrn', bowl)]
    save('objects\\goatshrn.cel', dimmed(fire_painter, frames, FIRE_DIM))


def lecterns(mpq, master, f2pal, cmap):
    # The table's reddish top lands on the brown ramp as orange specks, and its cast shadow on the blue gray one: khaki only, black shadow.
    painter = wood_painter(cmap, LECTERN_RAMPS, SHADOW_LUMA)
    podiums = [scaled(fallout_to_diablo(picture(master, f2pal, name)), PODIUM_SCALE) for name in PODIUMS]
    closed = picture(master, f2pal, BOOK)
    spread = Image.new('RGBA', (closed.width + OPEN_BOOK_SPREAD, closed.height))
    spread.alpha_composite(flipped(closed), (0, 0))
    spread.alpha_composite(closed, (OPEN_BOOK_SPREAD, 0))
    books = {'closed': closed, 'open': tinted(spread, PAPER, PAGES)}
    for name, layout in LECTERNS.items():
        if len(layout) != len(original_frames(mpq, name, 96)):
            raise SystemExit('%s: frame count differs from Diablo' % name)
        frames = []
        for podium, book, cover in layout:
            stand = podiums[podium]
            parts = [(stand, foot(stand), LECTERN_FOOT)]
            if book:
                image = tinted(books[book], cover, COVER) if cover else books[book]
                top = LECTERN_FOOT[1] - (foot(stand)[1] - stand.getchannel('A').getbbox()[1])
                parts.append((image, bottom(image), (LECTERN_FOOT[0], top + BOOK_SINK)))
            frames.append(scene((96, 96), parts))
        save('objects\\%s.cel' % name, painted(painter, frames, 0))


fallout_to_diablo = level.fallout_to_diablo


def shortened(image, left, right):
    """A long piece of furniture along Fallout's shallow axis with its middle cut out: `left` and `right` columns of its ends."""
    w, h = image.size
    out = Image.new('RGBA', (left + right, h))
    out.paste(image.crop((0, 0, left, h)), (0, 0))
    out.paste(image.crop((w - right, 0, w, h)), (left, (w - left - right) // 4))  # The axis falls 1 per 4 to the left.
    return out


def wood_painter(cmap, ramps=WOOD_RAMPS, shadow=WOOD_SHADOW):
    """For dark furniture (bookcases, lecterns): Fallout's olive wood on the khaki, brown and blue gray ramps, never lifted."""
    return Painter(cmap, [i for i in range(128, 256) if i & 0xF0 not in ramps], shadow)


def bookcases(mpq, master, f2pal, cmap):
    painter = wood_painter(cmap)
    original = original_frames(mpq, 'bcase', 96)
    empty, full = (scaled(fallout_to_diablo(shortened(picture(master, f2pal, name), *BOOKCASE_KEEP)), BOOKCASE_SCALE) for name in BOOKCASES)
    frames = []
    for k, image in enumerate(([empty, flipped(empty), full, flipped(full)] * 2)[:len(original)]):
        # On the spot of Diablo's cabinet: the middle and lowest row of the original frame's picture.
        w, h, px, mask = original[k]
        rows = [i // w for i in range(w * h) if mask[i]]
        cols = [i % w for i in range(w * h) if mask[i]]
        frames.append(scene((w, h), [(image, bottom(image), ((min(cols) + max(cols)) // 2, max(rows)))]))
    save('objects\\bcase.cel', painted(painter, frames, 0))


def burning_cross(mpq, master, f2pal, painter):
    count = len(original_frames(mpq, "burncros", 160))
    stake = picture(master, f2pal, BURNING_STAKE)
    base = painted(painter, [scene((160, 160), [(stake, foot(stake), STAKE_FOOT)])])[0]
    flames = fire_frames(master, f2pal, painter, 1.5)
    save('objects\\burncros.cel', lit_frames(base, flames, count, [(65, 130, 0), (94, 132, 4), (80, 139, 8)]))


def crumbled(image, height):
    """The picture squashed to a fraction of its height with its top torn off unevenly, as items.collapsed does for barrels."""
    w, h = image.width, max(1, round(image.height * height))
    tear = (1 - height) * image.height // 3
    out = Image.new('RGBA', (w, h))
    src, dst = image.load(), out.load()
    for y in range(h):
        row = y * image.height // h
        for x in range(w):
            if y >= tear * ((x * 7) % 5) / 4:
                dst[x, y] = src[x, row]
    return out


def crux(mpq, master, f2pal, painter):
    for name, art in CRUX.items():
        totem = picture(master, f2pal, art)
        count = len(original_frames(mpq, name, 96))
        frames = []
        for k in range(count):
            image = crumbled(totem, 1 - (1 - CRUX_REMAINS) * k / (count - 1))
            frames.append(scene((96, 128), [(image, foot(totem)[0:1] + (image.height - 1,), CRUX_FOOT)]))
        save('objects\\%s.cel' % name, painted(painter, frames))


def small_things(mpq, master, f2pal, painter):
    switch = [despeckled(image) for image in pictures(master, f2pal, LEVER)]
    switch = looped(mpq, 'lever', switch)
    # Anchored on the lowest point of both frames: the thrown handle hangs below the box.
    low = max(image.getchannel('A').getbbox()[3] for image in switch) - 1
    save('objects\\lever.cel', painted(painter, [scene((96, 96), [(image, (foot(switch[0])[0], low), LEVER_FOOT)]) for image in switch]))
    pile = scaled(picture(master, f2pal, SKULL_PILE), SKULL_PILE_SCALE)
    save('objects\\skulpile.cel', painted(painter, [scene((96, 96), [(pile, bottom(pile), FIRE_FOOT)])]))
    frames = []
    for name in looped(mpq, 'decap', list(DECAPITATED)):
        image = picture(master, f2pal, name)
        frames.append(scene((96, 96), [(image, middle(image), DECAP_MIDDLE)]))
    # Each frame its own lift: the engine picks one frame at random and never animates them.
    save('objects\\decap.cel', [painted(painter, [f])[0] for f in frames])


def fountains(mpq, master, f2pal, painter):
    basin = picture(master, f2pal, BASIN)
    liquid_painter = Painter(painter.cmap, LIQUID_AVOID)
    (cx, cy), (rx, ry) = BASIN_SURFACE
    for name, (width, scale, at, color, period, dim) in FOUNTAINS.items():
        original = original_frames(mpq, name, width)
        w, h = original[0][0], original[0][1]
        big = scaled(basin, scale)
        stone = painted(painter, [scene((w, h), [(big, bottom(big), at)])])[0]
        # The surface in frame coordinates.
        ox, oy = at[0] - bottom(big)[0], at[1] - bottom(big)[1]
        mx, my, ax, ay = ox + cx * scale, oy + cy * scale, rx * scale, ry * scale
        surface = [(x, y) for y in range(h) for x in range(w) if ((x - mx) / ax) ** 2 + ((y - my) / ay) ** 2 <= 1]
        liquids = []
        for k in range(period):
            image = Image.new('RGBA', (w, h))
            for x, y in surface:
                d = math.hypot((x - mx), (y - my) * ax / ay)
                shade = 1 - RIPPLE_DEPTH * (.5 + .5 * math.cos(2 * math.pi * (d / RIPPLE_LENGTH - k / period)))
                shade *= 1 - SURFACE_SHADE * max(0, (my - y) / ay)
                if name == 'tfountn':
                    for i, (fx, fy) in enumerate(TEAR_DROPS):
                        ring = math.hypot(x - (mx + fx * ax), (y - (my + fy * ay)) * 2)
                        if abs(ring - ((k + i) % period) * 2.4) < .7:
                            shade = 1.25
                image.putpixel((x, y), tuple(min(255, round(v * shade)) for v in color) + (255,))
            liquids.append(liquid_painter.canvas(image, w, h, (0, 0), (0, 0)))
        values = sorted(v & 15 for v in liquids[0].px if v)
        steps = max(0, values[len(values) // 2] - items.OBJECT_STEP - dim)
        result = []
        for k in range(len(original)):
            canvas = c.Canvas(w, h)
            canvas.px = list(stone.px)
            overlay(canvas, [None if v is None else level.lifted(v, steps) for v in liquids[k % period].px], w, h, 0, 0)
            result.append(canvas)
        save('objects\\%s.cel' % name, result)


# Chests: Diablo's files hold two looks of three frames: closed, open with loot, open and empty. A chest rests on frame 1 or 4,
# opening adds 2 (OperateChest). Fallout's containers have opening animations; closed is their first frame, open their last.
# The second look is the first one mirrored, as Diablo's faces the other way.
# Per chest: picture, scale, ramp steps below the usual object brightness, color it is tinted toward (the ammo crate is green,
# which the stable colors lack: olive drab instead of gray).
CHESTS = {'chest1': ('items/chest1', .85, 3, None), 'chest2': ('items/footlkr1', .9, 3, None), 'chest3': ('items/ammobox1', .7, 4, ((95, 90, 50), .8))}
CHEST_FOOT = (48, 90)
# Wall trap: a hole in the wall that shoots (traphole, frame 1 and 2 for the two wall directions; a vertical slit fits both, so they are the same). Fallout's own spear trap
# (spearhol) is an almost empty marker, so the slit the spears come out of is painted: black, a lit and a shaded stone edge, a spear tip.
SPEAR_SLIT = (3, 18)  # Width and height of the opening.
SPEAR_SLIT_AT = (30, 106)  # Its bottom left pixel. Diablo's round hole spans rows 90-103 around column 31.
SLIT_LIT, SLIT_SHADED, SPEAR_TIP = (175, 145, 105), (85, 68, 50), (150, 150, 155)


def chests(mpq, master, f2pal, painter):
    for name, (art, scale, dim, tint) in CHESTS.items():
        original = original_frames(mpq, name, 96)
        shots = [scaled(hued(image, *tint) if tint else image, scale) for image in pictures(master, f2pal, art)]
        closed, opened = shots[0], shots[-1]
        frames = []
        for look in (closed, opened, opened):
            frames.append(scene((96, 96), [(look, bottom(look), CHEST_FOOT)]))
        frames += [flipped(frame) for frame in frames]
        if len(frames) != len(original):
            raise SystemExit('%s has %d frames, %d made' % (name, len(original), len(frames)))
        save('objects\\%s.cel' % name, dimmed(painter, frames, dim))


def spear_hole(mpq, master, painter):
    original = original_frames(mpq, 'traphole', 64)
    w, h = original[0][0], original[0][1]
    (sw, sh), (x0, y0) = SPEAR_SLIT, SPEAR_SLIT_AT
    image = Image.new('RGBA', (w, h))
    draw = ImageDraw.Draw(image)
    draw.rectangle((x0 - 1, y0 - sh, x0 + sw, y0 + 1), fill=SLIT_SHADED + (255,))  # The edge; the opening covers most of it.
    draw.line((x0 + sw, y0 - sh, x0 + sw, y0 + 1), fill=SLIT_LIT + (255,))  # Light from the front left falls on the right edge.
    draw.line((x0 - 1, y0 + 1, x0 + sw, y0 + 1), fill=SLIT_LIT + (255,))
    draw.rectangle((x0, y0 - sh + 1, x0 + sw - 1, y0), fill=(0, 0, 0, 255))
    draw.line((x0, y0 - sh // 2 - 2, x0 + sw - 1, y0 - sh // 2), fill=SPEAR_TIP + (255,))
    save('objects\\traphole.cel', painted(painter, [image] * len(original)))


# Lazarus (an Enclave preacher here). His set level: magic circles on the floor, two lecterns (book2, done above) and the altar
# with the slain boy (also on level 15 in multiplayer); level 15 in single player: the stand with his staff. These files are global too.
# Circles: mcirl holds circle 1 off and on, circle 2 off and on; a circle is on while the hero stands on it. Here they are stone
# plates with an engraved sign that glows when on: the radiation sign (circle 1) and a toothed ring (circle 2, the one that sends
# the hero away when he reads the book).
CIRCLE = (44.5, 71.5, 39.5, 19)  # Middle and radii of Diablo's circle in the 96x96 frame.
CIRCLE_SUPERSAMPLE = 4
PLATE, PLATE_RIM, ENGRAVED, GLOWING = (125, 118, 106), (78, 72, 66), (50, 46, 42), (235, 70, 35)
CIRCLE_DIM = 2  # Lifted fully, the plate shines white.
# Altar: a bloody operating table with its lamp. Stand: the cult's standard with its banner, then only its foot once the staff is taken.
ALTAR = 'medtbl03'
ALTAR_FOOT = (63, 122)
ALTAR_DIM = 2
STANDARD = 'staff'
STANDARD_SCALE = .75
STANDARD_FOOT = (58, 120)
STANDARD_STUMP = 30  # Rows of the bare pole that stay once the staff is taken: the tile stays solid, so something must show.
STANDARD_LIFT = 2  # Ramp steps above the usual object brightness: a thin dark pole is a quest object on dark level 15.


def circle_sign(draw, size, kind, color):
    """The engraving of one circle in a square of `size` pixels: radiation sign (1) or toothed ring (2)."""
    m, r = size / 2, size / 2
    line = max(1, round(size * .025))
    draw.ellipse((m - r * .86, m - r * .86, m + r * .86, m + r * .86), outline=color, width=line)
    if kind == 1:
        for middle_angle in (90, 210, 330):  # Three blades; PIL's angles run clockwise from east: down, up left, up right, like ☢.
            draw.pieslice((m - r * .7, m - r * .7, m + r * .7, m + r * .7), middle_angle - 30, middle_angle + 30, fill=color)
        draw.ellipse((m - r * .22, m - r * .22, m + r * .22, m + r * .22), fill=PLATE)
        draw.ellipse((m - r * .14, m - r * .14, m + r * .14, m + r * .14), fill=color)
    else:
        draw.ellipse((m - r * .55, m - r * .55, m + r * .55, m + r * .55), outline=color, width=line * 2)
        for k in range(12):
            a = 2 * math.pi * k / 12
            points = [(m + math.cos(a + s) * r * q, m + math.sin(a + s) * r * q) for s, q in ((-.1, .58), (.1, .58), (.08, .74), (-.08, .74))]
            draw.polygon(points, fill=color)
        draw.ellipse((m - r * .2, m - r * .2, m + r * .2, m + r * .2), outline=color, width=line * 2)


def circle_frame(kind, glow, size):
    """One circle as an RGBA picture of the ellipse's size: the plate, its rim and the engraving."""
    big = size[0] * CIRCLE_SUPERSAMPLE
    image = Image.new('RGBA', (big, big))
    draw = ImageDraw.Draw(image)
    draw.ellipse((0, 0, big - 1, big - 1), fill=PLATE_RIM + (255,))
    draw.ellipse((big * .04, big * .04, big * .96, big * .96), fill=PLATE + (255,))
    circle_sign(draw, big, kind, (GLOWING if glow else ENGRAVED) + (255,))
    return image.resize(size, Image.BOX)


def circles(mpq, painter):
    original = original_frames(mpq, 'mcirl', 96)
    w, h = original[0][0], original[0][1]
    cx, cy, rx, ry = CIRCLE
    size = (round(2 * rx), round(2 * ry))
    at = (round(cx - rx), round(cy - ry))
    result = []
    for kind in (1, 2):
        plain = painter.canvas(scene((w, h), [(circle_frame(kind, False, size), (0, 0), at)]), w, h, (0, 0), (0, 0))
        lit = painter.canvas(scene((w, h), [(circle_frame(kind, True, size), (0, 0), at)]), w, h, (0, 0), (0, 0))
        steps = max(0, items.lift_for(plain) - CIRCLE_DIM)
        stone = [None if v is None else items.unpinked(level.lifted(v, steps)) for v in plain.px]
        # The glow: pixels that differ from the plain plate. Red and orange stay where they land (lifted, red turns pink, and the glow
        # only shows in the hero's own light); the blend at their edges is lifted like the stone around it.
        glow = [None if v is None or v == b else v if 208 <= v < 240 else items.unpinked(level.lifted(v, steps)) for v, b in zip(lit.px, plain.px)]
        for on in (False, True):
            canvas = c.Canvas(w, h)
            canvas.px = list(stone)
            if on:
                overlay(canvas, glow, w, h, 0, 0)
            result.append(canvas)
    if len(result) != len(original):
        raise SystemExit('mcirl has %d frames, %d made' % (len(original), len(result)))
    save('objects\\mcirl.cel', result)


def altar(mpq, master, f2pal, painter):
    original = original_frames(mpq, 'altboy', 128)
    table = picture(master, f2pal, ALTAR)
    frames = [scene((original[0][0], original[0][1]), [(table, bottom(table), ALTAR_FOOT)])] * len(original)
    save('objects\\altboy.cel', dimmed(painter, frames, ALTAR_DIM))


def standard(mpq, master, f2pal, painter):
    original = original_frames(mpq, 'lzstand', 128)
    pole = scaled(picture(master, f2pal, STANDARD), STANDARD_SCALE)
    box = pole.getchannel('A').getbbox()
    stump = Image.new('RGBA', pole.size)
    stump.paste(pole.crop((0, box[3] - STANDARD_STUMP, pole.width, box[3])), (0, box[3] - STANDARD_STUMP))
    size = (original[0][0], original[0][1])
    frames = [scene(size, [(pole, bottom(pole), STANDARD_FOOT)]), scene(size, [(stump, bottom(pole), STANDARD_FOOT)])]
    if len(frames) != len(original):
        raise SystemExit('lzstand has %d frames, %d made' % (len(original), len(frames)))
    first = painter.canvas(frames[0], size[0], size[1], (0, 0), (0, 0))
    save('objects\\lzstand.cel', painted(painter, frames, items.lift_for(first) + STANDARD_LIFT))


def convert(mpq, master, f2pal, cmap):
    painter = Painter(cmap)
    brazier(mpq, master, f2pal, painter)
    coffin(mpq, master, f2pal, Painter(cmap, RED_AND_FIRE))
    bodies(mpq, master, f2pal, painter, STAKED, foot, FOOT_RISE)
    bodies(mpq, master, f2pal, painter, LYING, middle, LYING_RISE)
    shrines(mpq, master, f2pal, painter)
    candle(mpq, master, f2pal, painter)
    banners(master, f2pal, painter)
    fires(mpq, master, f2pal, painter)
    lecterns(mpq, master, f2pal, cmap)
    bookcases(mpq, master, f2pal, cmap)
    burning_cross(mpq, master, f2pal, painter)
    crux(mpq, master, f2pal, painter)
    small_things(mpq, master, f2pal, painter)
    fountains(mpq, master, f2pal, painter)
    chests(mpq, master, f2pal, painter)
    spear_hole(mpq, master, painter)
    circles(mpq, painter)
    altar(mpq, master, f2pal, Painter(cmap, RED_AND_FIRE))
    standard(mpq, master, f2pal, Painter(cmap, shadow=SHRINE_SHADOW))
    print('props: fire bowl, coffin,', sum(map(len, STAKED.values())), 'staked and', sum(map(len, LYING.values())), 'lying bodies;',
          'theme rooms: shrines, candles, banners, fires, lecterns, bookcases, burning stake, totems, lever, fountains; chests, wall trap; Lazarus: circles, altar, standard')
