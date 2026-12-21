"""Main panel, inventory, character panel, stash and visual store in the look of Fallout 2's interface.

`ui.py` gives the other panels Fallout's metal by retexturing Diablo's stone. These three are composed anew instead,
from pieces of Fallout's own interface art (`art/intrface`): metal plates quilted from the inventory box, its screens
(rounded dark glass in a steel bezel) for the item slots, the message window of the main bar around the info text,
the character editor's brass-framed boxes for the stats, screws, the Vault-Tec emblem, labels in Fallout's heading
font (`font3.aaf`). Everything the engine places stays where Diablo has it: flasks, belt, buttons, slots, text.

Pictures are composed in true color and quantized (error diffusion) to the stable palette indices: black and 128-255
except `convert.RESERVED`. Item slots and belt cells use only the gray ramp 240-254: the engine tints those pixels
under an item (`InvDrawSlotBack`).

Engine side (fallout_mod.cpp): the HP and RAD counters under the flasks (`FalloutDrawCounters`, digits from Fallout's
`numbers.frm`, written as `data\\fallout\\counter.clx`; positions `COUNTERS`), button, label and value text in Fallout's
font (`FalloutDialogText` with a style).
"""
import math
import random

from PIL import Image, ImageFilter

GRAYS = list(range(240, 255))
DIFFUSE = .85        # Share of the quantization error passed on (error diffusion); a little less than all keeps it calm.
LABEL = (205, 175, 70)  # Fallout's yellow headings (ARMOR, ITEM1, SKILLS).

# Pieces of Fallout's art: (file, box x0, y0, x1, y1).
SCREEN = ('invbox', (167, 28, 245, 139), (172, 32, 240, 134), 8)  # Small screen: outer, glass, corner rounding.
MONITOR = ('iface', (6, 2, 212, 95), (22, 21, 194, 84), 8)        # Message window of the main bar.
BRASS_BOX = ('edtrcrte', (96, 39, 148, 62))                          # Character editor's trait box: black in brass.
SCREW = ('invbox', (30.5, 26), 4.6)                                 # Center and radius.
EMBLEM = ('invbox', (355, 268, 471, 310))                           # Vault-Tec emblem of the inventory.
NUMBERS = 'numbers'  # Counter digits: 9 x 17 each, 0-9 at x 0, 9, ...; white, yellow, red sets 120 px apart.
DIGIT = (9, 17)


class Art:
    """Fallout interface pictures as RGBA (index 0 transparent)."""

    def __init__(self, master, f2pal):
        self.master, self.pal, self.cache = master, f2pal, {}

    def __call__(self, name):
        if name not in self.cache:
            import frm
            fr = frm.Frm(self.master.read('art/intrface/%s.frm' % name)).dirs[0][0]
            im = Image.new('RGBA', (fr.w, fr.h))
            im.putdata([(*self.pal[p], 0 if p == 0 else 255) for p in fr.px])
            self.cache[name] = im
        return self.cache[name]

    def font(self, name='font3.aaf'):
        if name not in self.cache:
            import fonts
            self.cache[name] = fonts.aaf(self.master.read(name))
        return self.cache[name]


# ----------------------------------------------------------------------------------------------------------------- metal

METAL_SOURCES = (('invbox', (0, 0, 499, 377)), ('opbase', (8, 8, 156, 209)))
METAL_PATCH = 24
METAL_OVERLAP = 8
METAL_LUMA = 72      # Every patch is brought to this mean luminance: an even plate, its rust and scratches kept.
METAL_CHROMA = 10    # Windows whose red exceeds their blue by less than this are screen glass, not metal.
METAL_DETAIL = 28    # Pixels this far from the blurred luminance are fine features (letters, screws, scratches).
METAL_GRIME = .22    # Slow light variation over the plate ...
METAL_RUST = 1.2     # ... and warm rust where a second noise peaks.
METAL_FLAT = 9       # ... and windows whose blurred luminance varies more than this hold rivets, seams, edges.


def noise(w, h, sigma, seed):
    """Gaussian noise around 128, reproducible (Image.effect_noise ignores Python's random seed)."""
    rng = random.Random(seed)
    im = Image.new('L', (w, h))
    im.putdata([clamp(128 + rng.gauss(0, sigma)) for _ in range(w * h)])
    return im


def metal(art, w, h, seed=1):
    """Fallout's rusty olive plate, `w` x `h`, quilted from flat windows of the inventory box and the options plate."""
    windows = []
    for name, (x0, y0, x1, y1) in METAL_SOURCES:
        src = art(name).convert('RGB')
        luma = src.convert('L')
        blur = luma.filter(ImageFilter.GaussianBlur(3))
        sp, bp, lp = src.load(), blur.load(), luma.load()
        for y in range(y0, y1 - METAL_PATCH, 3):
            for x in range(x0, x1 - METAL_PATCH, 3):
                pts = [(x + i, y + j) for j in range(0, METAL_PATCH, 4) for i in range(0, METAL_PATCH, 4)]
                cols = [sp[q] for q in pts]
                if min(sum(c) for c in cols) < 60:  # Black seams, shadows.
                    continue
                full = [(x + i, y + j) for j in range(METAL_PATCH) for i in range(METAL_PATCH)]
                # Fine features (letters, screws, scratches, edges) stand out from the blurred luminance.
                if sum(abs(lp[q] - bp[q]) > METAL_DETAIL for q in full) > 6:
                    continue
                if sum(c[0] - c[2] for c in cols) / len(cols) < METAL_CHROMA:
                    continue
                b = [bp[q] for q in pts]
                m = sum(b) / len(b)
                if (sum((v - m) ** 2 for v in b) / len(b)) ** .5 > METAL_FLAT:
                    continue
                windows.append((src, (x, y, x + METAL_PATCH, y + METAL_PATCH), m))
    rng = random.Random(seed)
    step = METAL_PATCH - METAL_OVERLAP
    acc = [[0.0, 0.0, 0.0, 0.0] for _ in range(w * h)]
    for ty in range(-METAL_OVERLAP, h, step):
        for tx in range(-METAL_OVERLAP, w, step):
            src, box, m = rng.choice(windows)
            patch = src.crop(box)
            if rng.random() < .5:
                patch = patch.transpose(Image.FLIP_LEFT_RIGHT)
            f = METAL_LUMA / max(1, m)
            pp = patch.load()
            for py in range(METAL_PATCH):
                y = ty + py
                if not 0 <= y < h:
                    continue
                wy = min(1, (py + 1) / METAL_OVERLAP, (METAL_PATCH - py) / METAL_OVERLAP)
                for px in range(METAL_PATCH):
                    x = tx + px
                    if not 0 <= x < w:
                        continue
                    wt = wy * min(1, (px + 1) / METAL_OVERLAP, (METAL_PATCH - px) / METAL_OVERLAP)
                    r, g, b = pp[px, py]
                    a = acc[y * w + x]
                    a[0] += r * f * wt
                    a[1] += g * f * wt
                    a[2] += b * f * wt
                    a[3] += wt
    # Large grime and rust: slow light variation, warmer where darker, as on Fallout's worn plates.
    grime = noise(w // 8 + 2, h // 8 + 2, 70, seed).resize((w + 16, h + 16), Image.BICUBIC).filter(ImageFilter.GaussianBlur(6)).load()
    rust = noise(w // 4 + 2, h // 4 + 2, 90, seed + 1).resize((w + 8, h + 8), Image.BICUBIC).filter(ImageFilter.GaussianBlur(3)).load()
    out = Image.new('RGBA', (w, h))
    data = []
    for i, a in enumerate(acc):
        y, x = divmod(i, w)
        g = 1 + METAL_GRIME * (grime[x + 8, y + 8] - 128) / 128
        r = max(0, (rust[x + 4, y + 4] - 128) / 128 - .35) * METAL_RUST
        data.append((clamp(a[0] / a[3] * g * (1 + r * .6)), clamp(a[1] / a[3] * g * (1 - r * .1)), clamp(a[2] / a[3] * g * (1 - r * .5)), 255))
    out.putdata(data)
    return out


# ---------------------------------------------------------------------------------------------------------------- pixels

def clamp(v):
    return max(0, min(255, int(round(v))))


def scaled(rgb, f):
    return tuple(clamp(c * f) for c in rgb[:3])


def mul_rect(img, box, f):
    x0, y0, x1, y1 = (int(round(v)) for v in box)
    p = img.load()
    for y in range(max(0, y0), min(img.height, y1)):
        for x in range(max(0, x0), min(img.width, x1)):
            p[x, y] = (*scaled(p[x, y], f), 255)


def bevel(img, box, width=2, light=1.45, dark=.5, raised=True):
    """Lit edges of a plate (light from the upper left): bright top and left, dark bottom and right; inverted when sunk."""
    x0, y0, x1, y1 = box
    p = img.load()
    hi, lo = (light, dark) if raised else (dark, light)
    for d in range(width):
        k = 1 - d / width
        top, bottom = 1 + (hi - 1) * k, 1 + (lo - 1) * k
        for x in range(x0 + d, x1 - d):
            for y, f in ((y0 + d, top), (y1 - 1 - d, bottom)):
                if 0 <= x < img.width and 0 <= y < img.height:
                    p[x, y] = (*scaled(p[x, y], f), 255)
        for y in range(y0 + d + 1, y1 - d - 1):
            for x, f in ((x0 + d, top), (x1 - 1 - d, bottom)):
                if 0 <= x < img.width and 0 <= y < img.height:
                    p[x, y] = (*scaled(p[x, y], f), 255)


def outline(img, box, rgb=(12, 12, 10)):
    x0, y0, x1, y1 = box
    p = img.load()
    for x in range(x0, x1):
        for y in (y0, y1 - 1):
            if 0 <= x < img.width and 0 <= y < img.height:
                p[x, y] = (*rgb, 255)
    for y in range(y0, y1):
        for x in (x0, x1 - 1):
            if 0 <= x < img.width and 0 <= y < img.height:
                p[x, y] = (*rgb, 255)


def screw(art, size=9):
    """A round screw head cut from the inventory box, `size` px wide."""
    name, (cx, cy), r = SCREW
    src = art(name)
    big = src.crop((int(cx - r - 1), int(cy - r - 1), int(cx + r + 2), int(cy + r + 2))).convert('RGBA')
    mask = Image.new('L', big.size)
    m = mask.load()
    for y in range(big.height):
        for x in range(big.width):
            d = math.hypot(x + .5 - (cx - int(cx - r - 1)), y + .5 - (cy - int(cy - r - 1)))
            m[x, y] = clamp(255 * max(0, min(1, r + .5 - d)))
    big.putalpha(mask)
    return big.resize((size, size), Image.LANCZOS)


def put_screw(img, art, center, size=9):
    s = screw(art, size)
    # A soft shadow under the head, to the lower right.
    shadow = Image.new('RGBA', s.size, (0, 0, 0, 0))
    shadow.putalpha(s.getchannel('A').point(lambda a: a * 2 // 3))
    x, y = round(center[0] - size / 2), round(center[1] - size / 2)
    img.alpha_composite(shadow, (x + 1, y + 1))
    img.alpha_composite(s, (x, y))


def text(img, art, s, x, y, rgb=LABEL, font='font3.aaf', center=False):
    """Fallout font text; AAF levels (0-7) are the glyph's coverage. Returns the width."""
    height, gap, space, glyphs = art.font(font)
    width = sum(space if ch == ' ' else glyphs[ord(ch)][0] + gap for ch in s) - gap
    if center:
        x -= width // 2
    p = img.load()
    for ch in s:
        if ch == ' ':
            x += space
            continue
        w, h, rows = glyphs[ord(ch)]
        for gy, row in enumerate(rows):
            for gx, v in enumerate(row):
                if not v:
                    continue
                px, py = x + gx, y + height - h + gy
                if 0 <= px < img.width and 0 <= py < img.height:
                    a = min(1, v / 6)
                    old = p[px, py]
                    p[px, py] = tuple(clamp(o * (1 - a) + c * a) for o, c in zip(old[:3], rgb)) + (255,)
                # Engraved: a dark edge below right.
                qx, qy = px + 1, py + 1
                if 0 <= qx < img.width and 0 <= qy < img.height and v >= 5:
                    old = p[qx, qy]
                    p[qx, qy] = (*scaled(old, .7), 255)
        x += w + gap
    return width


def nine(img, src, outer, inner, corner, target_outer, target_inner):
    import ui
    piece = ui.nine_sliced(src.convert('RGB'), outer, inner, corner, target_outer, target_inner)
    img.paste(piece, (target_outer[0], target_outer[1]))


def glass(img, box, base=46, gloss=1.0):
    """Dark screen glass like Fallout's: lighter toward the upper left, a soft gloss band, dark inner shadow at top."""
    x0, y0, x1, y1 = box
    p = img.load()
    w, h = x1 - x0, y1 - y0
    for y in range(y0, y1):
        for x in range(x0, x1):
            u, v = (x - x0 + .5) / w, (y - y0 + .5) / h
            g = base * (1.25 - .55 * (u * .4 + v * .6))
            g += gloss * 10 * max(0, 1 - abs(v - .18) / .12) * (1 - u * .6)  # Gloss band.
            edge = min(x - x0, y - y0) + .5
            g *= min(1, .55 + edge * .12)  # Inner shadow.
            c = clamp(g)
            p[x, y] = (c, c, clamp(g * 1.02), 255)


# ------------------------------------------------------------------------------------------------------------- quantize

class Quantizer:
    """Nearest palette index for RGB, among a class of indices, by luminance first and hue second."""

    def __init__(self, pal, classes):
        self.pal, self.classes, self.cache = pal, classes, {}

    def __call__(self, rgb, cls):
        key = (rgb[0] & ~1, rgb[1] & ~1, rgb[2] & ~1, cls)
        if key not in self.cache:
            r, g, b = key[:3]
            pal = self.pal
            self.cache[key] = min(self.classes[cls], key=lambda i: 3 * ((pal[i][0] + pal[i][1] + pal[i][2] - r - g - b) / 3) ** 2
                                  + (pal[i][0] - pal[i][1] - (r - g)) ** 2 + (pal[i][1] - pal[i][2] - (g - b)) ** 2)
        return self.cache[key]


def quantized(img, classes_map, q, diffuse=DIFFUSE):
    """(px, mask) of an RGBA picture; `classes_map[i]` names the index class of pixel i (None: transparent).
    Floyd-Steinberg error diffusion (`diffuse` of the error passed on), only between pixels of one class: the palette
    has no color between olive and gray, so ordered dither or none leaves blotches of either."""
    w, h = img.size
    src = [list(p) for p in img.getdata()]
    px, mask = [0] * (w * h), [False] * (w * h)
    pal = q.pal
    for y in range(h):
        for x in range(w):
            i = y * w + x
            r, g, b, a = src[i]
            cls = classes_map[i]
            if a < 128 or cls is None:
                continue
            want = (clamp(r), clamp(g), clamp(b))
            k = q(want, cls)
            px[i], mask[i] = k, True
            if cls == 'black' or not diffuse:
                continue
            err = [(want[c] - pal[k][c]) * diffuse for c in range(3)]
            for dx, dy, f in ((1, 0, 7 / 16), (-1, 1, 3 / 16), (0, 1, 5 / 16), (1, 1, 1 / 16)):
                xx, yy = x + dx, y + dy
                if 0 <= xx < w and yy < h:
                    j = yy * w + xx
                    if classes_map[j] == cls:
                        t = src[j]
                        t[0] += err[0] * f
                        t[1] += err[1] * f
                        t[2] += err[2] * f
    return px, mask


GREENS = {128: (150, 255, 140), 136: (40, 200, 70)}  # As FalloutAutomapPalette (fallout_mod.cpp).


def with_greens(pal):
    return [GREENS.get(i, rgb) for i, rgb in enumerate(pal)]


def classes():
    import convert as c
    stable = [0] + c.STABLE
    return {
        'any': stable,
        'gray': GRAYS,
        'black': [0] + GRAYS,
        'red': [0, 255] + [i for i in c.STABLE if 224 <= i < 240 or 137 <= i < 144 or 240 <= i < 255],
        # The only greens: the automap's two slots, which the engine paints in every level palette (`with_greens`). The panel shows on levels only.
        'green': [0, 255, *GREENS] + [i for i in c.STABLE if 240 <= i < 255],
        'anyg': stable + list(GREENS),  # The Geiger dial's green band and lamp (hud.py).
    }


# ------------------------------------------------------------------------------------------------------------ main panel

PANEL = (640, 144)
TOP = 16            # Rows above the panel line: only flask domes.
TEXT_BOX = (177, 62, 465, 126)   # InfoBoxRect, panel image rows.
BELT = (205, 21, 437, 49)
BELT_CELL = 29
BUTTON = (63, 16)   # The engine's button sprites (hud.BUTTON) sit 4 px in, 1 px down in their sockets (hud.LEFT_ROWS).
BUTTONS = [(9, 25), (9, 51), (9, 91), (9, 117), (560, 25), (560, 51)]  # Original layout. See hud.LEFT_ROWS for the current layout.
SPELL = (565, 80, 621, 136)
FLASKS = ((138, 45), (505.5, 45))  # Glass inside the engine's flask columns 96-183 and 464-551.
FLASK_R = 40.5
RING = 6            # Steel ring around the glass.
# Counters under the flasks: top left of the first digit (panel image rows; the engine subtracts TOP).
COUNTERS = ((125, 118), (491, 118))
COUNTER_LABELS = ('HP', 'RAD')


def ring_pixel(dx, dy, d):
    """Chrome ring of a flask: a rounded steel band lit from the upper left, dark seams at both edges."""
    across = (d - FLASK_R) / RING
    if across < .1 or across > .92:
        return (14, 14, 12)
    facing = (-dx * .6 - dy * .8) / d
    round_ = math.sin(across * math.pi)
    v = 55 + 70 * round_ + 55 * facing * (1 if across < .5 else -.4)
    return (clamp(v), clamp(v * .97), clamp(v * .9))


RAD_GLOW = (110, 300, 90)  # Radioactive liquid, over-bright: its palette has no dark green, only black between the dots.


def flask_pixel(dx, dy, full, life, noise):
    """Glass ball: full of glowing liquid (red life, green radiation) or empty dark glass, with the same glint."""
    r = math.hypot(dx, dy) / FLASK_R
    nz = math.sqrt(max(0, 1 - r * r))
    nx, ny = dx / FLASK_R, dy / FLASK_R
    diffuse = max(0, -nx * .45 - ny * .55 + nz * .7)
    spec = max(0, -nx * .38 - ny * .55 + nz * .74) ** 60
    rim = max(0, nx * .5 + ny * .7) * (r ** 6)  # Light caught at the lower right edge.
    if full:
        glow = .35 + .65 * (1 - r) ** .7 * (.75 + .25 * ny)  # Lit from within, deeper at the bottom.
        v = (.25 + .5 * diffuse + .6 * glow) * noise
        base = (225, 40, 30) if life else RAD_GLOW
        rgb = [c * v for c in base]
    else:
        v = (.35 + .45 * diffuse) * (.85 + .15 * noise)
        rgb = [48 * v, 46 * v, 44 * v]  # Smoky glass.
    rgb = [c * (1 - .35 * r ** 4) + 255 * spec * .95 + 150 * rim * .35 for c in rgb]
    return tuple(clamp(c) for c in rgb)


def main_panel_rgb(art, metal, full, pal, greens=None, ammo_label=True):
    """The main panel: HP flask on the left; on the right the phase 8 drum magazine, reserve and Geiger dial, the six
    buttons in the left column (hud.py). `pal`: the level palette with the automap greens. `greens` collects the pixels that may take the automap greens."""
    import hud
    greens = set() if greens is None else greens
    w, h = PANEL
    img = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    img.paste(metal.crop((0, 0, w, h - TOP)), (0, TOP))
    body = (0, TOP, w, h)
    bevel(img, body, 3)
    outline(img, body, (20, 18, 14))
    p = img.load()
    # Belt: a recessed strip of dark glass cells.
    bx0, by0, bx1, by1 = BELT
    mul_rect(img, (bx0 - 4, by0 - 4, bx1 + 4, by1 + 4), .5)
    bevel(img, (bx0 - 4, by0 - 4, bx1 + 4, by1 + 4), 2, raised=False)
    for i in range(8):
        cx = bx0 + i * BELT_CELL
        glass(img, (cx, by0, cx + BELT_CELL - 1, by1), base=44)
        if i < 7:
            for y in range(by0, by1):
                p[cx + BELT_CELL - 1, y] = (10, 10, 10, 255)
    # Message window around the info text.
    name, outer, inner, corner = MONITOR
    tb = TEXT_BOX
    nine(img, art(name), outer, inner, corner, (tb[0] - 9, tb[1] - 8, tb[2] + 9, tb[3] + 9), tb)
    mul_rect(img, tb, .55)  # Darker glass: the text is green.
    # Spell socket.
    sx0, sy0, sx1, sy1 = SPELL
    bevel(img, (sx0 - 6, sy0 - 6, sx1 + 6, sy1 + 6), 3)
    outline(img, (sx0 - 7, sy0 - 7, sx1 + 7, sy1 + 7))
    outline(img, (sx0 - 1, sy0 - 1, sx1 + 1, sy1 + 1))
    # HP counter: label and a black box with a bolt on each side.
    for (cx, cy), label in zip(COUNTERS[:1], COUNTER_LABELS[:1]):
        box = (cx - 3, cy - 3, cx + 3 * DIGIT[0] + 3, cy + DIGIT[1] + 3)
        mul_rect(img, (box[0] - 2, box[1] - 2, box[2] + 2, box[3] + 2), .55)
        bevel(img, (box[0] - 2, box[1] - 2, box[2] + 2, box[3] + 2), 2, raised=False)
        for y in range(box[1], box[3]):
            for x in range(box[0], box[2]):
                p[x, y] = (8, 8, 8, 255)
        outline(img, box, (52, 50, 44))
        for bx in (box[0] - 7, box[2] + 6):
            put_screw(img, art, (bx, (box[1] + box[3]) / 2), 7)
        text(img, art, label, cx + 3 * DIGIT[0] // 2, cy - 22, center=True)
    # HP flask: socket, chrome ring with four screws, glass.
    swirl = noise(96, 96, 60, 3).filter(ImageFilter.GaussianBlur(2.5)).load()
    cx, cy = FLASKS[0]
    for y in range(0, int(cy + FLASK_R + RING + 3)):
        for x in range(int(cx - FLASK_R - RING - 3), int(cx + FLASK_R + RING + 4)):
            dx, dy = x + .5 - cx, y + .5 - cy
            d = math.hypot(dx, dy)
            if d <= FLASK_R:
                n = .8 + .4 * (swirl[int(dx + 48) % 96, int(dy + 48) % 96] - 128) / 128 * 1.6
                p[x, y] = (*flask_pixel(dx, dy, full, True, n), 255)
            elif d <= FLASK_R + RING:
                p[x, y] = (*ring_pixel(dx, dy, d), 255)
            elif d <= FLASK_R + RING + 2 and y >= TOP:
                p[x, y] = (*scaled(p[x, y], .45), 255)  # Shadow around the ring.
    for a in (45, 135, 225, 315):
        put_screw(img, art, (cx + math.cos(math.radians(a)) * (FLASK_R + RING / 2),
                             cy - math.sin(math.radians(a)) * (FLASK_R + RING / 2)), 6)
    # Drum, reserve, Geiger dial, button sockets.
    hud.draw_still(img, art, metal, pal, greens, ammo_label)
    # Above the panel line only the HP flask's dome and the drum's ring show.
    for y in range(TOP):
        for x in range(w):
            if all(math.hypot(x + .5 - cx, y + .5 - cy) > FLASK_R + RING + .5 for cx, cy in FLASKS):
                p[x, y] = (0, 0, 0, 0)
    return img


def main_panel_classes(img, greens=()):
    w, h = img.size
    out = []
    for i in range(w * h):
        y, x = divmod(i, w)
        cls = 'any'
        cx, cy = FLASKS[0]
        if math.hypot(x + .5 - cx, y + .5 - cy) <= FLASK_R:
            cls = 'red'
        bx0, by0, bx1, by1 = BELT
        if bx0 <= x < bx1 and by0 <= y < by1:
            cls = 'gray'
        tb = TEXT_BOX
        if tb[0] <= x < tb[2] and tb[1] <= y < tb[3]:
            cls = 'black'
        if (x, y) in greens:
            cls = 'anyg'
        out.append(cls)
    return out


def button_frames(metal, pressed):
    w, h = BUTTON
    img = Image.new('RGBA', (w, h))
    img.paste(metal.crop((300, 200, 300 + w, 200 + h)))
    mul_rect(img, (0, 0, w, h), .7 if pressed else 1.05)
    bevel(img, (0, 0, w, h), 2, raised=not pressed)
    outline(img, (0, 0, w, h), (16, 15, 12))
    return img


# ------------------------------------------------------------------------------------------------------------ inventory

SIDE = (320, 352)
EQUIPMENT = [(132, 2, 190, 61), (47, 177, 75, 206), (248, 177, 276, 206), (205, 32, 233, 61),
             (17, 75, 75, 161), (248, 75, 306, 162), (132, 75, 190, 162)]  # InvRect: head, rings, amulet, hands, chest.
GRID = (17, 222, 307, 338)
# Match SetScreens in fallout_weapons.cpp. Only the active label gets a green overlay.
WEAPON_SETS = ((12, 45, 80, 66), (243, 45, 311, 66))


def side_plate(art, metal, offset):
    w, h = SIDE
    img = Image.new('RGBA', (w, h))
    img.paste(metal.crop((offset, 0, offset + w, h)))
    bevel(img, (0, 0, w, h), 4)
    outline(img, (0, 0, w, h), (18, 16, 12))
    bevel(img, (6, 6, w - 6, h - 6), 2, raised=False)
    return img


def screen(img, art, box, bezel=5):
    name, outer, inner, corner = SCREEN
    x0, y0, x1, y1 = box
    nine(img, art(name), outer, inner, corner, (x0 - bezel, y0 - bezel, x1 + bezel, y1 + bezel), box)
    glass(img, box)


def emblem(img, art, xy, scale=1.0):
    name, box = EMBLEM
    piece = art(name).crop(box)
    if scale != 1:
        piece = piece.resize((round(piece.width * scale), round(piece.height * scale)), Image.LANCZOS)
    # Feathered edges: the plate around the emblem is the same kind of metal.
    mask = Image.new('L', piece.size)
    m = mask.load()
    for y in range(piece.height):
        for x in range(piece.width):
            e = min(x, y, piece.width - 1 - x, piece.height - 1 - y)
            m[x, y] = clamp(255 * min(1, e / 5))
    piece.putalpha(mask)
    img.alpha_composite(piece, xy)


def inventory_rgb(art, metal):
    img = side_plate(art, metal, 0)
    for xy in ((12, 12), (308, 12), (12, 340), (308, 340)):
        put_screw(img, art, xy)
    emblem(img, art, (14, 10), scale=0.78)
    for box in EQUIPMENT:
        screen(img, art, box, 5 if box[3] - box[1] > 40 else 4)
    screen(img, art, GRID, 5)
    p = img.load()
    x0, y0, x1, y1 = GRID
    for x in range(x0 + 28, x1, 29):
        for y in range(y0, y1):
            p[x, y] = (*scaled(p[x, y], .45), 255)
    for y in range(y0, y1, 29):
        for x in range(x0, x1):
            p[x, y] = (*scaled(p[x, y], .45), 255)
    text(img, art, 'ARMOR', 161, 167, center=True)
    for k, box in enumerate(WEAPON_SETS):
        slot_label(img, art, k, box, LABEL)
    return img


def slot_label(img, art, k, box, rgb):
    text(img, art, 'SLOT %d' % (k + 1), (box[0] + box[2]) // 2, 49, rgb=rgb, center=True)


def weapon_set_frames(inv_rgb, art, q):
    frames = []
    for k, box in enumerate(WEAPON_SETS):
        img = inv_rgb.copy()
        slot_label(img, art, k, box, GREENS[128])
        piece = img.crop(box)
        frames.append(frame_of(piece, ['anyg'] * (piece.width * piece.height), q))
    return frames


def inventory_classes():
    w, h = SIDE
    boxes = EQUIPMENT + [GRID]
    out = []
    for i in range(w * h):
        y, x = divmod(i, w)
        out.append('gray' if any(b[0] <= x < b[2] and b[1] <= y < b[3] for b in boxes) else 'any')
    return out


# ------------------------------------------------------------------------------------------------------------ character

# Groups of the character panel (DevilutionX's charpanel.cpp places labels and boxes): sunk plates. The left column
# (stats, life, mana: boxes to x 180) and the right one (labels from x 182, boxes to 310) split below the level rows.
CHAR_GROUPS = ((5, 5, 315, 44), (5, 47, 315, 103), (5, 106, 183, 276), (186, 106, 315, 155), (186, 158, 315, 247),
               (5, 279, 183, 347), (186, 250, 315, 347))
# Stat boxes (x, y, width; 24 high) where no screw may sit: charpanel.cpp panelEntries.
CHAR_BOXES = ((9, 14, 150), (161, 14, 149), (57, 52, 57), (211, 52, 99), (211, 80, 99), (88, 135, 45), (135, 135, 45),
              (88, 163, 45), (135, 163, 45), (88, 191, 45), (135, 191, 45), (88, 219, 45), (135, 219, 45), (88, 248, 45),
              (211, 127, 99), (253, 163, 57), (253, 191, 57), (253, 219, 57), (88, 284, 45), (135, 284, 45),
              (88, 312, 45), (135, 312, 45), (253, 256, 57), (253, 284, 57), (253, 313, 57))


def char_rgb(art, metal):
    img = side_plate(art, metal, 320)
    for box in CHAR_GROUPS:
        mul_rect(img, box, .82)
        bevel(img, box, 2, raised=False)
    for x0, y0, x1, y1 in CHAR_GROUPS:
        for x, y in ((x0 + 6, y0 + 6), (x1 - 6, y0 + 6), (x0 + 6, y1 - 6), (x1 - 6, y1 - 6)):
            if all(not (bx - 5 <= x <= bx + bw + 5 and by - 5 <= y <= by + 29) for bx, by, bw in CHAR_BOXES):
                put_screw(img, art, (x, y), 7)
    return img


def box_parts(art):
    """The engine's stat boxes (left end 6, middle 284, right end 6; 27 high): the character editor's brass-framed box."""
    name, (x0, y0, x1, y1) = BRASS_BOX
    src = art(name).crop((x0, y0, x1, y1)).convert('RGBA')
    src = src.resize((src.width, 27), Image.LANCZOS)
    left = src.crop((0, 0, 6, 27))
    right = src.crop((src.width - 6, 0, src.width, 27))
    middle = src.crop((6, 0, src.width - 6, 27)).resize((284, 27), Image.BILINEAR)
    return left, middle, right


# ------------------------------------------------------------------------------------------------------- stash, store

# DevilutionX's stash (qol/stash.cpp) and visual store (qol/visual_store.cpp), both 320 x 352 in the left panel spot.
STASH_GRID = (17, 48, 307, 338)      # 10 x 10 cells of 29 px from (17, 48): GetStashSlotCoord.
STASH_PAGE = (132, 0, 189, 13)       # Page number, drawn by the engine.
STASH_GOLD = (120, 17, 234, 35)      # Caps in the stash, drawn right-aligned at (122, 19) 107 x 13.
STASH_BUTTONS = ((19, 19), (56, 19), (93, 19), (242, 19), (279, 19))  # StashButtonRect, 27 x 16: <<, <, caps, >, >>.
STASH_BUTTON = (27, 16)
STORE_GRID = (17, 44, 307, 305)      # 10 x 9 cells: GetVisualStoreSlotCoord.
STORE_TABS = ((14, 21), (87, 21))    # 72 x 22, tabBtnUp.clx: frame 0 the open tab, 1 the other.
STORE_TAB = (72, 22)
STORE_GOLD = (14, 314, 226, 339)     # Caps of the hero, drawn at (20, 320) 280 x 13.
STORE_REPAIR = (('repairAllBtn', (233, 315), (48, 24)), ('repairSingleBtn', (286, 315), (24, 24)))
CELL = 29


def grid_screen(img, art, box):
    """An item grid as one screen with dark cell seams (cells 28 px, seams every 29)."""
    screen(img, art, box, 5)
    p = img.load()
    x0, y0, x1, y1 = box
    for x in range(x0 + CELL - 1, x1, CELL):
        for y in range(y0, y1):
            p[x, y] = (*scaled(p[x, y], .45), 255)
    for y in range(y0 + CELL - 1, y1, CELL):
        for x in range(x0, x1):
            p[x, y] = (*scaled(p[x, y], .45), 255)


def black_box(img, box):
    """Black field in a brass frame, like the character editor's: green text goes in."""
    x0, y0, x1, y1 = box
    p = img.load()
    for y in range(y0, y1):
        for x in range(x0, x1):
            p[x, y] = (6, 8, 6, 255)
    for x in range(x0, x1):
        p[x, y1 - 1] = (190, 150, 70, 255)
        p[x, y0] = (70, 55, 30, 255)
    for y in range(y0, y1):
        p[x0, y] = (150, 118, 55, 255)
        p[x1 - 1, y] = (110, 85, 40, 255)
    outline(img, (x0 - 1, y0 - 1, x1 + 1, y1 + 1))


def plate_button(metal, size, pressed, at=(300, 200)):
    w, h = size
    img = Image.new('RGBA', (w, h))
    img.paste(metal.crop((at[0], at[1], at[0] + w, at[1] + h)))
    mul_rect(img, (0, 0, w, h), .7 if pressed else 1.05)
    bevel(img, (0, 0, w, h), 2, raised=not pressed)
    outline(img, (0, 0, w, h), (16, 15, 12))
    return img


def arrow(img, center, left, double, rgb=(188, 168, 108)):
    """Engraved triangle(s) pointing left or right."""
    p = img.load()
    cx, cy = center
    tips = (cx - 3, cx + 3) if double else (cx,)
    for t in tips:
        for dy in range(-4, 5):
            n = 5 - abs(dy)
            for k in range(n):
                x = (t + 2 - k) if left else (t - 2 + k)  # The base on the far side, the tip toward `left`.
                for xx, yy, col in ((x + 1, cy + dy + 1, (20, 18, 14)), (x, cy + dy, rgb)):
                    if 0 <= xx < img.width and 0 <= yy < img.height:
                        p[xx, yy] = (*col, 255)


def bottle_cap(img, center, rgb=(188, 168, 108)):
    """Engraved bottle cap (caps are the money): a ring with a crimped edge and a dark center."""
    p = img.load()
    cx, cy = center
    for y in range(cy - 7, cy + 8):
        for x in range(cx - 7, cx + 8):
            dx, dy = x + .5 - cx - .5, y + .5 - cy - .5
            d = math.hypot(dx, dy)
            crimp = 5.6 + .9 * math.cos(math.atan2(dy, dx) * 12)
            if d <= crimp and 0 <= x < img.width and 0 <= y < img.height:
                lit = 1.1 - .35 * (dx + dy) / 6 if d > 3.2 else .55 + .15 * (dx + dy) / 4
                p[x, y] = (*scaled(rgb, lit), 255)
            elif d <= crimp + 1 and 0 <= x < img.width and 0 <= y < img.height:
                p[x, y] = (20, 18, 14, 255)


def stash_button(art, metal, k, pressed):
    img = plate_button(metal, STASH_BUTTON, pressed, (100 + 30 * k, 60))
    c = (13 + (1 if pressed else 0), 8 + (1 if pressed else 0))
    if k == 2:
        bottle_cap(img, c)
    else:
        arrow(img, c, k < 2, k in (0, 4))
    return img


def stash_rgb(art, metal, buttons_up):
    img = side_plate(art, metal, 0)
    for xy in ((12, 12), (308, 12)):  # Below, the grid's bezel leaves no room.
        put_screw(img, art, xy, 7)
    for k, (x, y) in enumerate(STASH_BUTTONS):
        mul_rect(img, (x - 2, y - 2, x + STASH_BUTTON[0] + 2, y + STASH_BUTTON[1] + 2), .45)
        img.alpha_composite(buttons_up[k], (x, y))
    black_box(img, STASH_GOLD)
    black_box(img, STASH_PAGE)
    grid_screen(img, art, STASH_GRID)
    return img


def store_rgb(art, metal):
    """Tabs and repair buttons are the engine's sprites, drawn only for vendors that have them (repair: the Smith)."""
    img = side_plate(art, metal, 0)
    for xy in ((12, 12), (308, 12)):
        put_screw(img, art, xy, 7)
    grid_screen(img, art, STORE_GRID)
    black_box(img, STORE_GOLD)
    return img


def store_tab(metal, active):
    img = plate_button(metal, STORE_TAB, not active, (200, 120))
    return img


def repair_button(metal, name, size, pressed, town_pal):
    """A plate with Diablo's white anvil and hammers (the button's icon) in Fallout's button khaki."""
    import ui
    import os
    import convert as c
    frames = ui.clx_frames(open(os.path.join(c.ROOT, 'src', 'assets', 'data', name + '.clx'), 'rb').read())
    w, h, px, mask = frames[0]
    img = plate_button(metal, size, pressed, (400, 250))
    p = img.load()
    for i, (v, k) in enumerate(zip(px, mask)):
        if not k:
            continue
        r, g, b = town_pal[v]
        y, x = divmod(i, w)
        lum = (r + g + b) / 3
        if lum > 120 and abs(r - b) < 40 and 3 <= x < w - 3 and 3 <= y < h - 3:
            f = lum / 255
            xx, yy = x + (1 if pressed else 0), y + (1 if pressed else 0)
            if xx < size[0] and yy < size[1]:
                p[xx, yy] = (clamp(200 * f), clamp(180 * f), clamp(120 * f), 255)
    return img


def grid_classes(box, fields=()):
    """Index classes of a stash or store picture: gray item cells, black inside the brass fields (index 0, no grain)."""
    w, h = SIDE
    out = []
    for i in range(w * h):
        x, y = i % w, i // w
        if box[0] <= x < box[2] and box[1] <= y < box[3]:
            out.append('gray')
        elif any(f[0] < x < f[2] - 1 and f[1] < y < f[3] - 1 for f in fields):
            out.append('black')
        else:
            out.append('any')
    return out


# ------------------------------------------------------------------------------------------------------------ counters

def counter_frames(art):
    """Digits 0-9 in white, yellow, red (30 frames, 9 x 17), opaque."""
    src = art(NUMBERS)
    return [src.crop((c * 120 + d * DIGIT[0], 0, c * 120 + (d + 1) * DIGIT[0], DIGIT[1])) for c in range(3) for d in range(10)]


# ---------------------------------------------------------------------------------------------------------------- write

def frame_of(img, cls_map, q, diffuse=DIFFUSE):
    px, mask = quantized(img, cls_map, q, diffuse)
    return img.width, img.height, px, mask


def convert(mpq, master, f2pal, pal, metal_texture):
    import convert as c
    import ui
    art = Art(master, f2pal)
    q = Quantizer(with_greens(pal), classes())
    import frontend
    frontend.dialogs(art, metal_texture, q)
    metal = metal_texture
    # One recessed display, including the icons. Rows follow DrawSpellBook's 43 px pitch.
    book = side_plate(art, metal, 0)
    screen(book, art, (9, 12, 311, 316), 5)
    for row in range(7):
        y = 16 + 43 * row
        bevel(book, (10, y, 49, y + 41), 1, raised=False)
        if row:
            outline(book, (54, y - 2, 306, y), (25, 45, 28))
    frame = frame_of(book, ['anyg'] * (SIDE[0] * SIDE[1]), q)
    c.write('data\\spellbk.cel', c.build_group([c.encode_cel_frame(ui.canvas(frame))]))
    # Six tabs across the Pip-Boy. Draw the whole row so no old four-tab labels show through.
    tabs = []
    for pressed in (False, True):
        for i in range(6):
            tab = plate_button(metal, (51, 29), pressed, (120 + 51 * i, 28))
            y = (29 - art.font()[0]) // 2 + int(pressed)
            text(tab, art, str(i + 1), 25, y, (96, 255, 96) if pressed else LABEL, center=True)
            tabs.append(c.encode_cel_frame(ui.canvas(frame_of(tab, ['anyg'] * (51 * 29), q))))
    c.write('data\\spellbkb.cel', c.build_group(tabs))
    # Main panel and the empty flasks (88 x 88 at x 96 and 464): the same picture with empty glass. The right one is the
    # drum now (hud.py), which the engine draws itself with the mod: its frame stays for the file's layout.
    import hud
    gpal = with_greens(pal)
    greens = set()
    full = main_panel_rgb(art, metal, True, gpal, greens)
    empty = main_panel_rgb(art, metal, False, gpal)
    cls = main_panel_classes(full, greens)
    w, h, px, mask = frame_of(full, cls, q)
    _, _, epx, emask = frame_of(empty, cls, q)
    c.write('ctrlpan\\panel8.cel', c.build_group([c.encode_cel_frame(ui.canvas((w, h, px, mask)))]))
    # Error diffusion runs differently through the empty glass: only the glass comes from that picture.
    bulbs = []
    for (cx, cy), x0 in zip(FLASKS, (96, 464)):
        bpx, bmask = [], []
        for y in range(88):
            for x in range(88):
                i = y * w + x0 + x
                glass_ = math.hypot(x0 + x + .5 - cx, y + .5 - cy) <= FLASK_R
                bpx.append(epx[i] if glass_ else px[i])
                bmask.append(emask[i] if glass_ else mask[i])
        bulbs.append((88, 88, bpx, bmask))
    c.write('ctrlpan\\p8bulbs.cel', c.build_group([c.encode_cel_frame(ui.canvas(b)) for b in bulbs]))
    hud.convert(full, main_panel_rgb(art, metal, True, gpal, ammo_label=False), art, gpal, q)
    # Buttons: raised plates, pressed sunk; no grime behind the text.
    up = frame_of(button_frames(metal, False), ['any'] * (BUTTON[0] * BUTTON[1]), q)
    down = frame_of(button_frames(metal, True), ['any'] * (BUTTON[0] * BUTTON[1]), q)
    c.write('data\\panel8buc.clx', ui.clx(up, up))
    c.write('data\\panel8bucp.clx', ui.clx(*[down] * 6))
    for name, gh in (('dirtybuc', 12), ('dirtybucp', 10)):
        blank = (BUTTON[0], gh, [0] * (BUTTON[0] * gh), [False] * (BUTTON[0] * gh))
        c.write('data\\%s.clx' % name, ui.clx(blank, blank))
    # Inventory, one picture for all classes (Fallout shows no silhouette).
    inv_rgb = inventory_rgb(art, metal)
    inv = frame_of(inv_rgb, inventory_classes(), q)
    for rel in ('data\\inv\\inv.cel', 'data\\inv\\inv_rog.cel', 'data\\inv\\inv_sor.cel'):
        c.write(rel, c.build_group([c.encode_cel_frame(ui.canvas(inv))]))
    c.write('data\\fallout\\weaponset.clx', ui.clx(*weapon_set_frames(inv_rgb, art, q)))
    # Character panel and its stat boxes.
    ch = char_rgb(art, metal)
    c.write('data\\charbg.clx', ui.clx(frame_of(ch, ['any'] * (SIDE[0] * SIDE[1]), q)))
    for name, part in zip(('boxleftend', 'boxmiddle', 'boxrightend'), box_parts(art)):
        c.write('data\\%s.clx' % name, ui.clx(frame_of(part, ['any'] * (part.width * part.height), q, .5)))
    # Stash and visual store, their buttons and tabs.
    import d1gfx
    town_pal = d1gfx.load_pal(mpq.read('levels\\towndata\\town.pal'))
    full = ['any'] * (STASH_BUTTON[0] * STASH_BUTTON[1])
    ups = [stash_button(art, metal, k, False) for k in range(5)]
    c.write('data\\stashnavbtns.clx', ui.clx(*[frame_of(stash_button(art, metal, k, True), full, q) for k in range(5)]))
    c.write('data\\stash.clx', ui.clx(frame_of(stash_rgb(art, metal, ups), grid_classes(STASH_GRID, (STASH_GOLD, STASH_PAGE)), q)))
    tab = ['any'] * (STORE_TAB[0] * STORE_TAB[1])
    c.write('data\\tabBtnUp.clx', ui.clx(frame_of(store_tab(metal, True), tab, q), frame_of(store_tab(metal, False), tab, q)))
    for name, _, size in STORE_REPAIR:
        frames = [repair_button(metal, name, size, pressed, town_pal) for pressed in (False, True)]
        c.write('data\\%s.clx' % name, ui.clx(*[frame_of(f, ['any'] * (size[0] * size[1]), q) for f in frames]))
    c.write('data\\store.clx', ui.clx(frame_of(store_rgb(art, metal), grid_classes(STORE_GRID, (STORE_GOLD,)), q)))
    # Counter digits for the engine.
    digits = [frame_of(d.convert('RGBA'), ['any'] * (DIGIT[0] * DIGIT[1]), q, 0) for d in counter_frames(art)]
    for d in digits:
        d[3][:] = [True] * len(d[3])  # Opaque, also the black background.
    c.write('data\\fallout\\counter.clx', ui.clx(*digits))
    print('panels: main panel, flasks, buttons, inventory, character panel, stash, store, counters')


def preview(path):
    """Writes the three panels side by side (palette colors) to `path`, without the rest of the mod."""
    import os
    import sys
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path[:0] = [here, os.path.join(os.path.dirname(os.path.dirname(here)), 'tools', 'asset-viewer')]
    import convert as c
    import d1gfx
    import d1mpq
    import f2dat
    import frm
    import ui
    mpq = d1mpq.MpqArchive(os.path.join(c.ROOT, 'DIABDAT.MPQ'))
    master = f2dat.Dat(os.path.join(c.GAMEDATA, 'master.dat'))
    f2pal = frm.load_pal(master.read('color.pal'))
    pal = with_greens(d1gfx.load_pal(mpq.read('levels\\l1data\\l1_1.pal')))
    art = Art(master, f2pal)
    q = Quantizer(pal, classes())
    metal = globals()['metal'](art, 640, 352)

    def show(frame):
        w, h, px, mask = frame
        im = Image.new('RGB', (w, h), (255, 0, 255))
        im.putdata([pal[p] if k else (255, 0, 255) for p, k in zip(px, mask)])
        return im
    import hud
    greens = set()
    full = main_panel_rgb(art, metal, True, pal, greens)
    empty = main_panel_rgb(art, metal, False, pal)
    cls = main_panel_classes(full, greens)
    a, b = show(frame_of(full, cls, q)), show(frame_of(empty, cls, q))
    half = a.copy()
    half.paste(b.crop((0, 0, 640, 60)), (0, 0))  # Flasks half empty.
    inv_rgb = inventory_rgb(art, metal)
    inv = show(frame_of(inv_rgb, inventory_classes(), q))
    lit = weapon_set_frames(inv_rgb, art, q)[1]
    inv.paste(show(lit), WEAPON_SETS[1][:2])  # Set 2 in hand.
    ch = show(frame_of(char_rgb(art, metal), ['any'] * (SIDE[0] * SIDE[1]), q))
    parts = box_parts(art)
    for y in (14, 52, 80, 135, 163):
        x = 160
        for part in parts:
            ch.paste(show(frame_of(part, ['any'] * (part.width * part.height), q, .5)).crop((0, 0, min(part.width, 60), 27)), (x, y))
            x += min(part.width, 60)
    btn = show(frame_of(button_frames(metal, False), ['any'] * (BUTTON[0] * BUTTON[1]), q))
    out = Image.new('RGB', (640, 144 * 2 + 352 + 4), (40, 40, 40))
    out.paste(half, (0, 0))
    out.paste(b, (0, 146))
    for y in hud.LEFT_ROWS:
        out.paste(btn, (hud.LEFT_X + 4, y + 1))
        out.paste(btn, (hud.LEFT_X + 4, 146 + y + 1))
    out.paste(inv, (0, 292))
    out.paste(ch, (320, 292))
    out.save(path)


if __name__ == '__main__':
    import sys
    preview(sys.argv[1])
