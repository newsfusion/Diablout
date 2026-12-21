"""Main panel and button column. Engine: Source/fallout_hud.cpp.

- Magazine: a drum in the right flask's chrome ring (the flask is gone), 12 chambers with the bases of Fallout's loose
  bullets (`bullet.frm`), empty chambers dark, the shots left in the hub. Below it the reserve in a black box labelled AMMO;
  while reloading Fallout's RELOAD lettering (`reload.frm`) lights up yellow in the label's place, a yellow bar fills under
  the reserve and the chambers fill one after the other.
- Geiger counter: Fallout's world map dial (`wmdial.frm`) top right above the skill socket; its scale in the four bands of
  plan 6.2 turns under the fixed notch as the rads rise, a lamp in the band's color, RAD below.
- Buttons: INV and SKILLS join the left column, six buttons of 18 rows, no hazard stripes.

panels.main_panel_rgb draws the still parts (drum with empty chambers and a dark hub, dial at 0 rads, labels, boxes) into
panel8.cel. The engine draws over them what changes, from `data\\fallout\\hud.clx` at the places of
`txtdata\\fallout\\hud.tsv`: per chamber a full and a filling cartridge, the lit RELOAD, the dial in 101 steps of 10 rads,
the font1.aaf digits of the hub, the reserve and the cooldown in five colors. Pouch pictures for the character screen:
`data\\fallout\\pouches.clx` (frame = tier - 1).

Picture coordinates here are those of the panel picture (640 x 144, the panel line at row panels.TOP); the engine's are
16 rows less.
"""
import math

from PIL import Image, ImageDraw

import panels as P

# Left column: sockets 71 x 18 at x 9, the engine's button ids top to bottom (CHAR, QUESTS, INV, SKILLS, MAP, MENU).
LEFT_X = 9
LEFT_ROWS = (19, 40, 61, 82, 103, 124)
LEFT_ORDER = (0, 1, 4, 5, 2, 3)
SOCKET = (71, 18)
BUTTON = (63, 16)  # The plates sit 4 px in, 1 px down.

# Geiger counter: plate, the dial window (wmdial.frm scaled to 70 x 35), lamp, label.
DIAL_PLATE = (556, 18, 637, 74)
DIAL_SIZE = (70, 35)
DIAL_AT = (596 - DIAL_SIZE[0] // 2, 21)
DIAL_STEPS = 101  # Frames for 0, 10, ... 1000 rads.
DIAL_SWEEP = 270  # Degrees of scale for 1000 rads.
RAD_LABEL = ('RAD', 596, 60)
BANDS = ((300, 136), (600, 145), (900, 154), (10 ** 6, 229))  # Plan 6.2: green, yellow, orange, red (palette indices).

# Drum: the right flask's place (panels.FLASKS[1]).
CHAMBERS = 12
CHAMBER_R = 28      # Distance of the chambers from the hub.
CHAMBER_BASE = 13   # Width of a cartridge base.
HUB_R = 15
HUB_TEXT = (505, 36)       # Center x, top of the 2x digits.
RESERVE_BOX = (478, 114, 534, 136)
RESERVE_TEXT = (506, 115)
AMMO_LABEL = ('AMMO', 506, 96)
RELOAD_AT = (506, 97)      # Center x, top of reload.frm.
RELOAD_BAR = (480, 132, 52, 2)
PATCH = (470, 92, 543, 111)  # The label's place: AMMO or RELOAD lit.

# Glyphs (font1.aaf at 2x) for the engine, per color: digits, '-', '?', '/'.
GLYPHS = '0123456789-?/'
GLYPH_COLORS = (128, 136, 145, 229, 0)  # Bright green, green, yellow, red, the cooldown's dark outline (drawn as index 0).
OUTLINE = 0
POUCH_SIZE = 18  # Width of the pouch picture beside Ammo in the character screen.
# Character screen (charpanel.cpp places, 320 x 352): the caps field split into Caps and Ammo (reserve/capacity), the
# labels centered over them (Ammo right of the pouch), the pouch's top left (its bottom stands at y + 16).
CHAR_CAPS = (190, 127, 58)
CHAR_AMMO = (253, 127, 58)
CHAR_CAPS_LABEL = (190, 58)
CHAR_AMMO_LABEL = (272, 36)
CHAR_POUCH = (254, 108)


def band(rads):
    return next(index for limit, index in BANDS if rads < limit)


def frm_rgba(art, path, frame=0):
    import frm
    fr = frm.Frm(art.master.read('art/%s.frm' % path)).dirs[0][frame]
    im = Image.new('RGBA', (fr.w, fr.h))
    im.putdata([(*art.pal[p], 0 if p == 0 else 255) for p in fr.px])
    return im


def cartridge_base(art, size):
    src = frm_rgba(art, 'inven/bullet').crop((6, 38, 26, 62))
    src = src.crop(src.getbbox())
    return src.resize((size, round(size * src.height / src.width)), Image.LANCZOS)


def chamber_xy(i):
    fx, fy = P.FLASKS[1]
    a = math.radians(90 - i * 360 / CHAMBERS)  # Clockwise from the top.
    return fx + math.cos(a) * CHAMBER_R, fy - math.sin(a) * CHAMBER_R


# ------------------------------------------------------------------------------------------------------------ pieces

def plate(img, art, metal, box):
    """A metal housing: the panel's metal, beveled, outlined, screws in the corners."""
    x0, y0, x1, y1 = box
    piece = Image.new('RGBA', (x1 - x0, y1 - y0))
    piece.paste(metal.crop((x0 + 3, y0 + 150, x1 + 3, y1 + 150)))
    P.mul_rect(piece, (0, 0, piece.width, piece.height), .92)
    P.bevel(piece, (0, 0, piece.width, piece.height), 3)
    P.outline(piece, (0, 0, piece.width, piece.height), (16, 15, 12))
    img.alpha_composite(piece, (x0, y0))
    for sx, sy in ((x0 + 5, y0 + 5), (x1 - 6, y0 + 5), (x0 + 5, y1 - 6), (x1 - 6, y1 - 6)):
        P.put_screw(img, art, (sx, sy), 6)


def black_box(img, box, rim=(52, 50, 44)):
    """Recessed black window for the reserve."""
    x0, y0, x1, y1 = box
    P.mul_rect(img, (x0 - 2, y0 - 2, x1 + 2, y1 + 2), .5)
    P.bevel(img, (x0 - 2, y0 - 2, x1 + 2, y1 + 2), 2, raised=False)
    ImageDraw.Draw(img).rectangle((x0, y0, x1 - 1, y1 - 1), (8, 8, 8, 255))
    P.outline(img, box, rim)


def lamp(img, greens, cx, cy, rgb, r=2.6):
    """A lit indicator lamp in its color (`greens` collects the pixels that may take the automap greens)."""
    p = img.load()
    for y in range(int(cy - r - 1), int(cy + r + 2)):
        for x in range(int(cx - r - 1), int(cx + r + 2)):
            dx, dy = x + .5 - cx, y + .5 - cy
            d = math.hypot(dx, dy)
            if d <= r:
                hl = max(0, 1 - math.hypot(dx + r * .35, dy + r * .35) / r)
                p[x, y] = (*map(P.clamp, [c * (.75 + .35 * (1 - d / r)) + 120 * hl ** 2 for c in rgb]), 255)
                greens.add((x, y))
            elif d <= r + 1:
                p[x, y] = (14, 13, 11, 255)


def dial(img, art, pal, rads, greens):
    """Fallout's world map dial as the Geiger counter's window: the band scale turns left as the rads rise, the notch stays.
    Returns the pixels drawn (the frame's mask)."""
    src = frm_rgba(art, 'intrface/wmdial')
    alpha = src.getchannel('A')
    src = src.resize(DIAL_SIZE, Image.LANCZOS)
    src.putalpha(alpha.resize(DIAL_SIZE, Image.NEAREST))
    x0, y0 = DIAL_AT
    cx, cy = x0 + DIAL_SIZE[0] / 2, y0 + DIAL_SIZE[1] + 1
    p = img.load()
    sp = src.load()
    drawn = set()
    for y in range(DIAL_SIZE[1]):
        for x in range(DIAL_SIZE[0]):
            r, g, b, a = sp[x, y]
            X, Y = x0 + x, y0 + y
            dx, dy = X + .5 - cx, Y + .5 - cy
            dist = math.hypot(dx, dy)
            val = (90 - math.degrees(math.atan2(-dy, dx))) / DIAL_SWEEP * 1000 + rads
            if a == 0:
                if dist < 31 and abs(dx) < 6:  # The notch: the pointer, dark.
                    p[X, Y] = (20, 18, 15, 255)
                    drawn.add((X, Y))
                continue
            if 13 < dist < 31.5:
                if 0 <= val <= 1000:
                    k = .8 + .3 * min(1, (r + g + b) / 3 / 140)
                    p[X, Y] = (*(P.clamp(c * k) for c in pal[band(val)]), 255)
                    greens.add((X, Y))
                    if abs((val + 50) % 100 - 50) < 5 and dist > 24:  # Ticks every 100.
                        p[X, Y] = (20, 18, 15, 255)
                else:
                    p[X, Y] = (40, 38, 34, 255)
            else:
                p[X, Y] = (r, g, b, 255)
            drawn.add((X, Y))
    lamp(img, greens, cx, cy - 5, pal[band(rads)])
    r = 2.6
    drawn |= {(x, y) for y in range(int(cy - 5 - r - 1), int(cy - 5 + r + 2)) for x in range(int(cx - r - 1), int(cx + r + 2))
              if math.hypot(x + .5 - cx, y + .5 - cy + 5) <= r + 1}
    return drawn


def drum(img, art):
    """The drum in the flask's chrome ring: ring and screws as the HP flask's, gunmetal face lit from the upper left, a
    groove ring, empty chambers, the dark hub."""
    fx, fy = P.FLASKS[1]
    R = P.FLASK_R
    p = img.load()
    for y in range(0, int(fy + R + P.RING + 3)):
        for x in range(int(fx - R - P.RING - 3), int(fx + R + P.RING + 4)):
            dx, dy = x + .5 - fx, y + .5 - fy
            d = math.hypot(dx, dy)
            if d <= R:
                v = 44 + 26 * max(0, (-dx * .5 - dy * .7) / R) - 10 * (d / R) ** 2
                if abs(d - (R - 4)) < 1.2 or abs(d - 17) < 1:
                    v *= .45
                p[x, y] = (P.clamp(v), P.clamp(v * .98), P.clamp(v * .95), 255)
            elif d <= R + P.RING:
                p[x, y] = (*P.ring_pixel(dx, dy, d), 255)
            elif d <= R + P.RING + 2 and y >= P.TOP:
                p[x, y] = (*P.scaled(p[x, y], .45), 255)
    for a in (45, 135, 225, 315):
        P.put_screw(img, art, (fx + math.cos(math.radians(a)) * (R + P.RING / 2), fy - math.sin(math.radians(a)) * (R + P.RING / 2)), 6)
    d = ImageDraw.Draw(img)
    for i in range(CHAMBERS):
        x, y = chamber_xy(i)
        d.ellipse((x - 5, y - 5, x + 5, y + 5), (14, 13, 12, 255), (70, 68, 62, 255))
    d.ellipse((fx - HUB_R, fy - HUB_R, fx + HUB_R, fy + HUB_R), (8, 8, 8, 255), (60, 58, 52, 255))


def chamber(img, art, i, ghost):
    """A cartridge in chamber i (ghost: one of the chambers filling during a reload, three quarters opaque). Returns its pixels."""
    base = cartridge_base(art, CHAMBER_BASE)
    if ghost:
        base.putalpha(base.getchannel('A').point(lambda a: a * 3 // 4))
    x, y = chamber_xy(i)
    at = (round(x - base.width / 2), round(y - base.height / 2))
    img.alpha_composite(base, at)
    return {(at[0] + bx, at[1] + by) for by in range(base.height) for bx in range(base.width) if base.getpixel((bx, by))[3] >= 32}


def reload_lamp(img, art, lit):
    """Fallout's RELOAD lettering as a warning lamp: yellow while reloading."""
    r = frm_rgba(art, 'intrface/reload')
    tinted = Image.new('RGBA', r.size, (*((230, 215, 70) if lit else (58, 54, 40)), 255))
    tinted.putalpha(r.getchannel('A'))
    img.alpha_composite(tinted, (round(RELOAD_AT[0] - r.width / 2), RELOAD_AT[1]))


# ------------------------------------------------------------------------------------------------------------ panel

def draw_still(img, art, metal, pal, greens, ammo_label=True):
    """The still parts on the main panel picture: left sockets, dial plate with the dial at 0 rads, drum, AMMO and reserve
    box. Runs where panels.main_panel_rgb drew the right flask, its counter and the buttons."""
    for y in LEFT_ROWS:
        x = LEFT_X
        P.mul_rect(img, (x, y, x + SOCKET[0], y + SOCKET[1]), .45)
        P.bevel(img, (x - 1, y - 1, x + SOCKET[0] + 1, y + SOCKET[1] + 1), 2, raised=False)
    plate(img, art, metal, DIAL_PLATE)
    dial(img, art, pal, 0, greens)
    label, cx, y = RAD_LABEL
    P.text(img, art, label, cx, y, center=True)
    drum(img, art)
    black_box(img, RESERVE_BOX)
    if ammo_label:
        label, cx, y = AMMO_LABEL
        P.text(img, art, label, cx, y, center=True)


def frames(full_rgb, unlabelled_rgb, art, pal, q):
    """The engine's pieces (hud.clx) and their places (hud.tsv rows), from the main panel picture `full_rgb` (RGBA, with
    the still parts; `unlabelled_rgb` the same without AMMO). Pieces are quantized in a copy of the panel's surroundings
    so that their dithering meets it."""
    cls_any = 'any'
    out, rows = [], []

    def piece(img, box, mask, greens=()):
        x0, y0, x1, y1 = box
        crop = img.crop(box)
        cmap = [('anyg' if (x0 + i % crop.width, y0 + i // crop.width) in greens else cls_any) for i in range(crop.width * crop.height)]
        w, h, px, m = P.frame_of(crop, cmap, q)
        m = [m[i] and (x0 + i % w, y0 + i // w) in mask for i in range(w * h)]
        return w, h, px, m

    def bbox(points, margin=0):
        xs, ys = [x for x, _ in points], [y for _, y in points]
        return min(xs) - margin, min(ys) - margin, max(xs) + 1 + margin, max(ys) + 1 + margin

    # Chambers: full, then filling.
    for ghost in (False, True):
        for i in range(CHAMBERS):
            img = full_rgb.copy()
            drawn = chamber(img, art, i, ghost)
            box = bbox(drawn)
            out.append(piece(img, box, drawn))
            rows.append(('%s%d' % ('ghost' if ghost else 'chamber', i), box[0], box[1] - P.TOP, box[2] - box[0], box[3] - box[1], len(out) - 1, 1))
    # The label's place with RELOAD lit (AMMO gone).
    img = unlabelled_rgb.copy()
    x0, y0, x1, y1 = PATCH
    reload_lamp(img, art, True)
    out.append(piece(img, PATCH, {(x, y) for y in range(y0, y1) for x in range(x0, x1)}))
    rows.append(('reload', x0, y0 - P.TOP, x1 - x0, y1 - y0, len(out) - 1, 1))
    # Dial in 101 steps.
    first = len(out)
    for step in range(DIAL_STEPS):
        img = full_rgb.copy()
        greens = set()
        drawn = dial(img, art, pal, step * 10, greens)
        box = bbox(drawn)
        out.append(piece(img, box, drawn, greens))
    rows.append(('dial', box[0], box[1] - P.TOP, box[2] - box[0], box[3] - box[1], first, DIAL_STEPS))
    # Glyphs.
    first = len(out)
    height, gap, space, glyphs = art.font('font1.aaf')
    for color in GLYPH_COLORS:
        for ch in GLYPHS:
            w, h, grows = glyphs[ord(ch)]
            fw, fh = 2 * w, 2 * height
            px, m = [color] * (fw * fh), [False] * (fw * fh)
            for gy, row in enumerate(grows):
                for gx, v in enumerate(row):
                    if v >= 6:
                        for dy in range(2):
                            for dx in range(2):
                                m[(2 * (height - h + gy) + dy) * fw + 2 * gx + dx] = True
            out.append((fw, fh, px, m))
    rows.append(('glyphs', 2 * gap, 2 * space, 0, 0, first, len(GLYPH_COLORS) * len(GLYPHS)))
    # Places drawn by the engine without a piece: hub and reserve digits (center x, top), reload bar, the HP counter's twin gone.
    rows.append(('hub', HUB_TEXT[0], HUB_TEXT[1] - P.TOP, 0, 0, -1, 0))
    rows.append(('reserve', RESERVE_TEXT[0], RESERVE_TEXT[1] - P.TOP, 0, 0, -1, 0))
    rows.append(('bar', RELOAD_BAR[0], RELOAD_BAR[1] - P.TOP, RELOAD_BAR[2], RELOAD_BAR[3], -1, 0))
    fx, fy = P.FLASKS[1]
    R = P.FLASK_R + P.RING + 1
    rows.append(('drum', round(fx - R), round(fy - R) - P.TOP, round(2 * R), round(2 * R), -1, 0))
    rows.append(('reservebox', RESERVE_BOX[0], RESERVE_BOX[1] - P.TOP, RESERVE_BOX[2] - RESERVE_BOX[0], RESERVE_BOX[3] - RESERVE_BOX[1], -1, 0))
    rows.append(('geiger', DIAL_PLATE[0], DIAL_PLATE[1] - P.TOP, DIAL_PLATE[2] - DIAL_PLATE[0], DIAL_PLATE[3] - DIAL_PLATE[1], -1, 0))
    rows.append(('capsfield', CHAR_CAPS[0], CHAR_CAPS[1], CHAR_CAPS[2], 24, -1, 0))
    rows.append(('ammofield', CHAR_AMMO[0], CHAR_AMMO[1], CHAR_AMMO[2], 24, -1, 0))
    rows.append(('capslabel', CHAR_CAPS_LABEL[0], 0, CHAR_CAPS_LABEL[1], 0, -1, 0))
    rows.append(('ammolabel', CHAR_AMMO_LABEL[0], 0, CHAR_AMMO_LABEL[1], 0, -1, 0))
    rows.append(('pouch', CHAR_POUCH[0], CHAR_POUCH[1], POUCH_SIZE, 16, -1, 0))
    for engine_id, y in zip(LEFT_ORDER, LEFT_ROWS):
        rows.append(('button%d' % engine_id, LEFT_X, y - P.TOP, SOCKET[0], SOCKET[1], -1, 0))
    return out, rows


# ------------------------------------------------------------------------------------------------------- pouches

POUCH_ART = {}  # Filled from ammo.POUCHES by `pouch_frames`.


def pouch_frames(art, q):
    """The pouch of each tier beside Ammo in the character screen (frame = tier - 1), POUCH_SIZE wide, transparent."""
    import ammo
    import items
    out = []
    for _, picture, *_ in ammo.POUCHES:
        fr = items.inven(art.master, picture)
        im = Image.new('RGBA', (fr.w, fr.h))
        im.putdata([(*art.pal[p], 0 if p == 0 else 255) for p in fr.px])
        im = im.crop(im.getchannel('A').getbbox())
        im = im.resize((POUCH_SIZE, max(1, round(POUCH_SIZE * im.height / im.width))), Image.LANCZOS)
        cmap = ['any' if a >= 128 else None for *_, a in im.getdata()]
        out.append(P.frame_of(im, cmap, q))
    return out


def convert(full_rgb, unlabelled_rgb, art, pal, q):
    import convert as c
    import ui
    pieces, rows = frames(full_rgb, unlabelled_rgb, art, pal, q)
    c.write('data\\fallout\\hud.clx', ui.clx(*pieces))
    c.write('data\\fallout\\pouches.clx', ui.clx(*pouch_frames(art, q)))
    lines = ['key\tx\ty\tw\th\tframe\tcount'] + ['\t'.join(map(str, row)) for row in rows]
    c.write('txtdata\\fallout\\hud.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))
    print('hud: %d pieces (12 chambers full and filling, RELOAD, %d dial steps, %d glyphs), %d pouches' % (
        len(pieces), DIAL_STEPS, len(GLYPH_COLORS) * len(GLYPHS), len(pouch_frames(art, q))))
