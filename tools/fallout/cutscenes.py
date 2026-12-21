"""Loading screens between levels: Fallout 2's splash screens instead of Diablo's cutscenes.

Each Diablo loading screen is a 640x480 CEL with its own palette (`.pal`), and DevilutionX adds a wider
picture (`...w.clx`, 1366 px) behind it for wide windows. The engine fills a progress bar in one palette
index at a fixed spot (`BarPos`, `BarColor` in interfac.cpp); our pictures keep a dark slot there and give
that index a Pip-Boy green. Match each splash to the position of its progress bar.
"""
import struct

from PIL import Image, ImageDraw, ImageFilter

import frm

# Diablo screen -> (Fallout RIX number or FRM name, bar top left). The bar sits where the splash has no lettering. The engine fills it in
# BarColor[progress_id] (138 for cutl1d/cut4/cutgate, 254 for cut2, 43 for the others): every bar index is green in every palette.
SCREENS = {
    'gendata\\cut2': ('seq7c', (53, 37)),
    'gendata\\cut3': ('eg_red02', (53, 421)),
    'gendata\\cut4': (5, (53, 37)),
    'gendata\\cutportr': (3, (53, 421)),
    'gendata\\cutgate': (4, (53, 37)),
    'gendata\\cutl1d': (1, (53, 37)),     # Levels 1-4 and their set levels; "PLEASE WAIT..." at the bottom.
    'gendata\\cuttt': (2, (53, 421)),    # Back to town; "STAND BY..." at the top.
    'gendata\\cutstart': (0, (53, 421)),  # New or loaded game: the test card.
    'gendata\\cutportl': (6, (53, 421)),  # Town portal: Vault Boy, "GET READY...".
}
BAR = (534, 22)               # MaxProgress and ProgressHeight in interfac.cpp.
BAR_COLOR = (70, 230, 90)     # Pip-Boy green.
SLOT = ((10, 12, 10), (96, 92, 80), 2)  # Inside of the bar's slot, its rim, the rim's distance from the bar.
RESERVED = (0, 43, 138, 254)  # Black and the three bar colors (BarColor in interfac.cpp): not for the picture.
BAR_INDICES = RESERVED[1:]
WIDE = 1366                   # Width of DevilutionX's wide backgrounds.
SIDE_BLUR, SIDE_DIM = 8, .4   # The wide picture's sides: the splash's edge stretched outward, blurred and dimmed ...
SIDE_SOURCE = 6               # ... from this many columns at each edge (the test card's lettering reaches 24 columns in).


def background(master, source):
    """Use each full-screen FRM's own palette, including its non-cycling high indices."""
    if isinstance(source, int):
        return splash(master, source)
    path = 'art/intrface/' + source
    frame = frm.Frm(master.read(path + '.frm')).dirs[0][0]
    image = Image.frombytes('P', (frame.w, frame.h), frame.px)
    image.putpalette(bytes(min(255, v * 4) for v in master.read(path + '.pal')[:768]))
    return image.convert('RGB')


def splash(master, number):
    """Fallout's splash screen `number` (RIX3: size, 6-bit palette, pixels) as RGB."""
    data = master.read('art/splash/splash%d.rix' % number)
    w, h = struct.unpack_from('<HH', data, 4)
    pal = [tuple(min(255, v * 4) for v in data[10 + i * 3:13 + i * 3]) for i in range(256)]
    image = Image.new('RGB', (w, h))
    image.putdata([pal[p] for p in data[778:778 + w * h]])
    return image


def widened(image):
    """`image` in the middle of a WIDE picture whose sides continue it, mirrored, blurred and dimmed."""
    side = (WIDE - image.width) // 2
    rest = WIDE - side - image.width
    wide = Image.new('RGB', (WIDE, image.height))
    # The outermost columns stretched outward: mirroring would bring lettering into the sides.
    wide.paste(image.crop((0, 0, SIDE_SOURCE, image.height)).transpose(Image.FLIP_LEFT_RIGHT).resize((side, image.height)), (0, 0))
    wide.paste(image.crop((image.width - SIDE_SOURCE, 0, image.width, image.height)).transpose(Image.FLIP_LEFT_RIGHT).resize((rest, image.height)), (side + image.width, 0))
    wide = wide.filter(ImageFilter.GaussianBlur(SIDE_BLUR)).point(lambda v: round(v * SIDE_DIM))
    wide.paste(image, (side, 0))
    return wide, side


def with_slot(image, corner):
    """The bar's dark slot with a thin rim, so the empty bar reads as one."""
    inside, rim, gap = SLOT
    x, y = corner
    draw = ImageDraw.Draw(image)
    draw.rectangle((x - gap - 1, y - gap - 1, x + BAR[0] + gap, y + BAR[1] + gap), fill=rim)
    draw.rectangle((x - gap, y - gap, x + BAR[0] + gap - 1, y + BAR[1] + gap - 1), fill=inside)
    return image


def indexed(image):
    """Pixels and a 256-color palette; the reserved indices stay out of the picture, the bar's are green."""
    free = [i for i in range(256) if i not in RESERVED]
    quantized = image.quantize(colors=len(free), method=Image.MEDIANCUT, dither=Image.FLOYDSTEINBERG)
    colors = quantized.getpalette()[:3 * len(free)]
    pal = [(0, 0, 0)] * 256
    # Low-color splash screens may use fewer palette entries than requested.
    for k, i in enumerate(free[:len(colors) // 3]):
        pal[i] = tuple(colors[3 * k:3 * k + 3])
    for i in BAR_INDICES:
        pal[i] = BAR_COLOR
    return [free[p] for p in quantized.tobytes()], pal


def convert(master):
    import convert as c
    import ui
    for rel, (source, corner) in SCREENS.items():
        image = background(master, source)
        if image.size != (640, 480):
            raise ValueError(f'Unexpected loading screen size for {source}: {image.size}')
        wide, side = widened(with_slot(image, corner))
        with_slot(wide, (corner[0] + side, corner[1]))
        px, pal = indexed(wide)
        centre = c.Canvas(640, 480)
        centre.px = [px[y * WIDE + side + x] for y in range(480) for x in range(640)]
        c.write(rel + '.cel', c.build_group([c.encode_cel_frame(centre)]))
        c.write(rel + '.pal', bytes(v for rgb in pal for v in rgb))
        c.write(rel + 'w.clx', ui.clx((WIDE, 480, px, [True] * len(px))))
    print('cutscenes: %d loading screens' % len(SCREENS))
