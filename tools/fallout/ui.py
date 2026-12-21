"""Interface panels: Diablo's layout in Fallout's rusty olive metal.

The engine places buttons, belt, flasks, inventory slots and text at fixed spots, so every panel keeps
Diablo's picture and only its stone changes. Diablo draws the stone in the gray ramp 240-254 and the
frames in the khaki ramp 192-207. Gray pixels that are not part of a dark recess (slots, text box,
silhouette) take a texel of Fallout's plate metal (`panels.metal`), shaded by Diablo's blurred light so
bevels and edges stay, its cracks fade (`SHADE_KEEP`), quantized with error diffusion (`panels.quantized`).
Frames and text stay Diablo's. Output colors are the stable indices 128-255.
Main panel, flasks, inventory and character panel are composed anew from Fallout's interface art: panels.py.
"""
from PIL import Image, ImageFilter

SHADE_BLUR = 4       # Radius of the blur over Diablo's light.
SHADE_KEEP = .6     # How much of Diablo's light shapes the metal: 1 = all of it, 0 = flat texture.
RECESS_BLUR = 5      # Radius of the blur that finds dark recesses ...
RECESS_LUMA = 40     # ... which keep Diablo's pixels below this blurred luminance.
GRAY = range(240, 255)
RECESS_CONTRAST = .45  # Gray inside frames (slots, grid, belt) keeps this much of its contrast to the local mean: smooth, not cracked.
RECESS_MEAN_BLUR = 4


METAL_COLORS = list(range(192, 224)) + list(range(240, 255))  # Khaki, rust and gray ramps: Fallout's olive, rusting metal.
FRAME = range(192, 208)


# A frameless region is open stone when it is at least STONE_AREA large and STONE_LUMA bright on average,
# or, for the big dark stone of the main panel, BIG_STONE_AREA large and BIG_STONE_LUMA bright.
# Slots, grid cells, text box and button lettering are smaller or darker (inventory grid: 33000 px at 34).
STONE_AREA = 1000
STONE_LUMA = 55
BIG_STONE_AREA = 20000
BIG_STONE_LUMA = 42


def open_stone(w, h, px, mask, pal):
    """Pixels of large, bright regions not separated by frame pixels (khaki ramp): the panel's open stone.
    Slots, buttons, belt, grid and text box lie inside frames and are small or dark."""
    region = [-1] * (w * h)
    keep = set()
    for start in range(w * h):
        if region[start] >= 0 or not mask[start] or px[start] in FRAME or px[start] == 0:
            continue
        stack, members = [start], []
        region[start] = start
        while stack:
            i = stack.pop()
            members.append(i)
            y, x = divmod(i, w)
            for j, ok in ((i - 1, x > 0), (i + 1, x < w - 1), (i - w, y > 0), (i + w, y < h - 1)):
                if ok and region[j] < 0 and mask[j] and px[j] not in FRAME and px[j] != 0:
                    region[j] = start
                    stack.append(j)
        luma = sum(sum(pal[px[i]]) for i in members) / 3 / len(members)
        if (len(members) >= STONE_AREA and luma >= STONE_LUMA) or (len(members) >= BIG_STONE_AREA and luma >= BIG_STONE_LUMA):
            keep.add(start)
    return [r in keep for r in region]


ORNAMENT_WIDTH = 10   # Diablo's chain ornament: a gray strip at most this wide between two frame lines ...
ORNAMENT_LENGTH = 40  # ... at least this long ...
ORNAMENT_CONTRAST = 45  # ... and this spread of luminance (chains 54-69, plain stone strips between frames 22-31).


def ornament_band(w, h, px, mask, pal):
    """Pixels of thin, long, high-contrast strips between two parallel frame lines: the chain ornament
    along panel edges. It stays Diablo's, like the gold frames around it."""
    frame = [k and p in FRAME for p, k in zip(px, mask)]
    gray = [k and p not in FRAME for p, k in zip(px, mask)]

    def thin(i, step, limit):
        # Distance to the nearest frame pixel in both directions along `step`, through non-frame pixels.
        total = 0
        for s in (step, -step):
            j, d = i, 0
            while True:
                j += s
                d += 1
                if not limit(j) or d > ORNAMENT_WIDTH or not mask[j]:
                    return False
                if frame[j]:
                    break
            total += d
        return total - 1 <= ORNAMENT_WIDTH

    band = [False] * (w * h)
    for i in range(w * h):
        if not gray[i]:
            continue
        y, x = divmod(i, w)
        band[i] = thin(i, w, lambda j: 0 <= j < w * h) or thin(i, 1, lambda j, y=y: y * w <= j < (y + 1) * w)
    # Only long strips: gaps between buttons and slots are short.
    seen = [False] * (w * h)
    keep = [False] * (w * h)
    for s in range(w * h):
        if not band[s] or seen[s]:
            continue
        stack, members = [s], []
        seen[s] = True
        while stack:
            i = stack.pop()
            members.append(i)
            y, x = divmod(i, w)
            for j, ok in ((i - 1, x > 0), (i + 1, x < w - 1), (i - w, y > 0), (i + w, y < h - 1)):
                if ok and band[j] and not seen[j]:
                    seen[j] = True
                    stack.append(j)
        xs = [i % w for i in members]
        ys = [i // w for i in members]
        luma = [sum(pal[px[i]]) / 3 for i in members]
        mean = sum(luma) / len(luma)
        spread = (sum((v - mean) ** 2 for v in luma) / len(luma)) ** .5
        if max(max(xs) - min(xs), max(ys) - min(ys)) + 1 >= ORNAMENT_LENGTH and spread >= ORNAMENT_CONTRAST:
            for i in members:
                keep[i] = True
    return keep


def reskinned(w, h, px, mask, pal, texture, offset=(0, 0), force=None):
    """Indices of a Diablo panel frame with its open gray stone turned to metal.

    `offset` places the frame in the texture (pictures that are drawn over a part of another).
    `force` marks pixels that become plain metal whatever they show (statues): their light is
    replaced by the stone's mean before blurring, so their relief disappears and the edges blend.
    """
    force = force or [False] * (w * h)
    light = Image.new('L', (w, h))
    own = [round(sum(pal[p]) / 3) if k else 0 for p, k in zip(px, mask)]
    open_ = open_stone(w, h, px, mask, pal)
    plain = [own[i] for i in range(w * h) if open_[i] and not force[i] and mask[i] and px[i] in GRAY]
    level = sum(plain) / max(1, len(plain))
    light.putdata([round(level) if f else v for v, f in zip(own, force)])
    shade = list(light.filter(ImageFilter.GaussianBlur(SHADE_BLUR)).getdata())
    recess = list(light.filter(ImageFilter.GaussianBlur(RECESS_BLUR)).getdata())
    band = ornament_band(w, h, px, mask, pal)
    stone = [f or (k and o and p in GRAY and r >= RECESS_LUMA and not b) for p, k, o, r, f, b in zip(px, mask, open_, recess, force, band)]
    lit = [s for s, st in zip(shade, stone) if st]
    mean = sum(lit) / max(1, len(lit))
    import panels
    tex = texture.load()
    out = list(px)
    target = Image.new('RGBA', (w, h))
    wp = target.load()
    # Local mean of the gray pixels only, so a bright frame does not light up the corners of a slot.
    is_gray = [k and p in GRAY for p, k in zip(px, mask)]
    gray_light = Image.new('L', (w, h))
    gray_light.putdata([v if g else 0 for v, g in zip(own, is_gray)])
    gray_mask = Image.new('L', (w, h))
    gray_mask.putdata([255 if g else 0 for g in is_gray])
    summed = list(gray_light.filter(ImageFilter.GaussianBlur(RECESS_MEAN_BLUR)).getdata())
    weight = list(gray_mask.filter(ImageFilter.GaussianBlur(RECESS_MEAN_BLUR)).getdata())
    local = [s * 255 / max(1, k) for s, k in zip(summed, weight)]
    grays = sorted(GRAY, key=lambda i: pal[i][0])
    for i, st in enumerate(stone):
        if not st:
            if mask[i] and px[i] in GRAY and not open_[i]:  # Dark shapes on open stone (the silhouette) stay.
                want = local[i] + (own[i] - local[i]) * RECESS_CONTRAST
                out[i] = min(grays, key=lambda g: abs(pal[g][0] - want))
            continue
        y, x = divmod(i, w)
        s = (shade[i] * SHADE_KEEP + mean * (1 - SHADE_KEEP)) / mean
        r, g, b = tex[(x + offset[0]) % texture.width, (y + offset[1]) % texture.height][:3]
        wp[x, y] = (min(255, round(r * s)), min(255, round(g * s)), min(255, round(b * s)), 255)
    metal, _ = panels.quantized(target, ['metal' if st else None for st in stone], panels.Quantizer(pal, {'metal': METAL_COLORS}))
    for i, st in enumerate(stone):
        if st:
            out[i] = metal[i]
    return out


SIDE_PANELS = ('data\\quest.cel',)  # The skills panel is built from Fallout art in panels.py.
SIDE_WIDTH = 320
# Diablo's caps split dialog. Stash and visual store are composed in panels.py. Store and NPC dialogs
# (`textbox*.cel`) are only thin frames over the darkened game, spell book tabs and level-up buttons are
# khaki already: they stay.
GOLD_DROP = ('ctrlpan\\golddrop.cel', 261)
POINTER = 'art/intrface/stdarrow.frm'  # Fallout's pointer replaces Diablo's gauntlet (objcurs frame 0, hot spot top left).


# Pip-Boy screen (F4): the screen of Fallout's Pip-Boy 2000 with its bezel, nine-sliced so the bezel keeps
# its look while the screen stretches over the panel's text area. Rectangles are x0, y0, x1, y1 (exclusive).
PIP = 'art/intrface/pip.frm'
PIP_OUTER = (218, 0, 640, 472)   # Bezel around the screen in pip.frm (rows below 472 are black) ...
PIP_INNER = (250, 50, 608, 458)  # ... and the gray screen inside it.
PIP_RIGHT = PIP_INNER[2]         # The left bezel carries cable plugs: it becomes the right one mirrored.
assert PIP_OUTER[2] - PIP_RIGHT == PIP_INNER[0] - PIP_OUTER[0]
PIP_CORNER = 40                  # Rounding of the screen's corners: scaled only with the bezel on its side, not stretched with the screen.
PIP_DITHER = 12                  # Luminance spread of the ordered dither.
BAYER = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))
# Panel -> (outer, inner) in panel pixels: the inner rectangle is Diablo's black text area.
PIP_PANELS = {
    'data\\quest.cel': ((0, 0, 320, 352), (22, 25, 298, 327)),
}


def nine_sliced(image, outer, inner, corner, target_outer, target_inner):
    """`image` cropped to `outer` and stretched so `inner` lands on `target_inner`; the bezel and the
    corners scale only with the bezel's width on each side."""
    def knots(o0, i0, i1, o1, t0, ti0, ti1, t1):
        s0 = (ti0 - t0) / (i0 - o0)
        s1 = (t1 - ti1) / (o1 - i1)
        return [o0, i0 + corner, i1 - corner, o1], [t0, round(ti0 + corner * s0), round(ti1 - corner * s1), t1]
    sx, tx = knots(outer[0], inner[0], inner[2], outer[2], target_outer[0], target_inner[0], target_inner[2], target_outer[2])
    sy, ty = knots(outer[1], inner[1], inner[3], outer[3], target_outer[1], target_inner[1], target_inner[3], target_outer[3])
    for k in (tx, ty):
        assert k[0] < k[1] <= k[2] < k[3], 'bezel or screen collapses: %s' % k
    out = Image.new('RGB', (target_outer[2] - target_outer[0], target_outer[3] - target_outer[1]))
    for a in range(3):
        for b in range(3):
            w, h = tx[a + 1] - tx[a], ty[b + 1] - ty[b]
            if w > 0 and h > 0:
                part = image.crop((sx[a], sy[b], sx[a + 1], sy[b + 1])).resize((w, h), Image.LANCZOS)
                out.paste(part, (tx[a] - target_outer[0], ty[b] - target_outer[1]))
    return out


def stable_nearest(pal):
    """Nearest stable color (black and 128-255 but `convert.RESERVED`) to an RGB value, luminance first."""
    import convert as c
    cache = {}

    def nearest(rgb):
        if rgb not in cache:
            r, g, b = rgb
            cache[rgb] = min((0, *c.STABLE), key=lambda i: 3 * (sum(pal[i]) / 3 - (r + g + b) / 3) ** 2
                             + (pal[i][0] - pal[i][1] - (r - g)) ** 2 + (pal[i][1] - pal[i][2] - (g - b)) ** 2)
        return cache[rgb]
    return nearest


def pip_screen(master, f2pal, pal, frame, outer, inner):
    """`frame` (w, h, px, mask) with the Pip-Boy's screen and bezel over `outer`, its screen on `inner`."""
    import frm
    fr = frm.Frm(master.read(PIP)).dirs[0][0]
    image = Image.new('RGB', (fr.w, fr.h))
    image.putdata([f2pal[p] for p in fr.px])
    right = image.crop((PIP_RIGHT, 0, fr.w, fr.h)).transpose(Image.FLIP_LEFT_RIGHT)
    image.paste(right, (PIP_OUTER[0], 0))
    picture = nine_sliced(image, PIP_OUTER, PIP_INNER, PIP_CORNER, outer, inner)
    w, h, px, mask = frame
    px, mask = list(px), list(mask)
    nearest = stable_nearest(pal)
    pp = picture.load()
    for y in range(outer[1], outer[3]):
        for x in range(outer[0], outer[2]):
            # Ordered dither: the screen's soft gradient would show steps of the coarse gray ramp.
            d = (BAYER[y % 4][x % 4] - 7.5) * PIP_DITHER / 16
            px[y * w + x] = nearest(tuple(max(0, min(255, round(v + d))) for v in pp[x - outer[0], y - outer[1]]))
            mask[y * w + x] = True
    return w, h, px, mask


def decoded(data, width, cl2=False):
    import d1gfx
    w, h, px, mask = d1gfx.decode_sprite(data, cl2, width)[0][0]
    return w, h, list(px), list(mask)


def game(frame):
    """An in-game frame (w, h, px, mask) without the automap's reserved colors (`convert.RESERVED`)."""
    import convert as c
    w, h, px, mask = frame
    return w, h, c.unreserved(px), mask


def canvas(frame):
    import convert as c
    w, h, px, mask = frame
    out = c.Canvas(w, h)
    out.px = [p if k else None for p, k in zip(px, mask)]
    return out


def clx(*frames):
    """A CLX list: frame count, offsets, then per frame DevilutionX's header (size 6, width, height) and CL2 rows."""
    import struct
    import convert as c
    bodies = [struct.pack('<3H', 6, f[0], f[1]) + c.encode_cl2_frame(canvas(f))[10:] for f in frames]
    offset = 4 * (len(frames) + 2)
    offsets = []
    for b in bodies:
        offsets.append(offset)
        offset += len(b)
    return struct.pack('<I', len(frames)) + struct.pack('<%dI' % (len(frames) + 1), *offsets, offset) + b''.join(bodies)


def clx_frames(data):
    """All frames of a CLX list [(w, h, px, mask)], widths from the frame headers."""
    import struct
    import d1gfx
    count = struct.unpack_from('<I', data)[0]
    widths = [struct.unpack_from('<H', data, o + 2)[0] for o in struct.unpack_from('<%dI' % count, data, 4)]
    return [(w, h, list(px), list(mask)) for g in d1gfx.decode_sprite(data, True, widths) for w, h, px, mask in g]


def pointer(master, f2pal, cmap, w, h):
    """Fallout's arrow in a `w` x `h` frame, its tip at the top left like Diablo's hand."""
    import convert as c
    import frm
    fr = frm.Frm(master.read(POINTER)).dirs[0][0]
    out = c.Canvas(w, h)
    out.blit(fr, 0, 0, cmap.table)
    return out


def convert(mpq, master, f2pal):
    import convert as c
    import d1gfx
    pal = d1gfx.load_pal(mpq.read('levels\\l1data\\l1_1.pal'))  # Only indices 128-255 are used, the same in every palette.
    import panels
    texture = panels.metal(panels.Art(master, f2pal), 640, 352)
    panels.convert(mpq, master, f2pal, pal, texture)
    for rel in SIDE_PANELS:
        w, h, px, mask = decoded(mpq.read(rel), SIDE_WIDTH)
        frame = (w, h, reskinned(w, h, px, mask, pal, texture), mask)
        if rel in PIP_PANELS:
            frame = pip_screen(master, f2pal, pal, frame, *PIP_PANELS[rel])
        c.write(rel, c.build_group([c.encode_cel_frame(canvas(game(frame)))]))
    rel, width = GOLD_DROP
    w, h, px, mask = decoded(mpq.read(rel), width)
    c.write(rel, c.build_group([c.encode_cel_frame(canvas(game((w, h, reskinned(w, h, px, mask, pal, texture), mask))))]))
    print('ui: %d side panels, caps dialog' % len(SIDE_PANELS))
