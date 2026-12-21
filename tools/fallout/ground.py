"""Pictures of items lying on the ground, one per inventory picture (engine: Source/fallout_ground.cpp).

Fallout 2 has 76 ground pictures for 417 items: all rifles look the same, most things are a small box or a medicine can. Where it
has a fitting one of its own (armors, motion sensor, spear ...) that is used, everything else is the inventory picture: things drawn
from above and in front (bottles, books, grenades) as they are, flat side views (guns, blades, tools) turned and foreshortened
so that they lie on the floor. Sizes start from Fallout's ground scale (a pistol 17 pixels long, the hero 70 tall) and are then
spread toward Diablo's (SIZE). The engine draws them at the light level light_rows gives, so that they keep to their floor.

Preview without the game: python3 tools/fallout/ground.py out.png"""
import math

import convert as c
import frm
from PIL import Image, ImageChops

WIDTH, HEIGHT = 96, 80
CENTER = (WIDTH // 2, HEIGHT - 16)  # The middle of the tile the item lies on.
LYING = .58  # Height left of a flat picture that lies on the floor, seen from Diablo's camera.
TURN = 38  # Turned this far (counterclockwise) it lies along one of the map's axes, the other way along the other.

# Picture -> (art, longest side in pixels, turn in degrees or None for art that is drawn lying already). The art is the inventory's
# (items.inven) unless it names a folder: items/ is Fallout's ground art, ground/ Diablo's, for what Fallout has nothing like. A fourth
# value makes it lighter or darker: armors that share one heap in Fallout.
PICTURES = {
    # Guns: pistols, submachine guns, rifles, big guns.
    'pistol': ('pistol', 15, TURN), 'deagle2': ('deagle2', 16, -TURN), 'magnum': ('magnum', 17, TURN), 'needler': ('needler', 15, -TURN), 'gaussptl': ('gaussptl', 15, TURN),
    'mlaspist': ('mlaspist', 15, -TURN), 'plaspst2': ('plaspst2', 18, TURN), 'zipgun': ('items/pistol', 15, None),  # Its inventory art is only a label.
    'uzi': ('uzi', 17, TURN), 'hkg11': ('hkg11', 23, -TURN), 'hrifle': ('hrifle', 26, TURN), 'assrifl2': ('assrifl2', 26, -TURN), 'tommygun': ('tommygun', 25, TURN), 'sniper': ('sniper', 29, -TURN),
    'soshotgn': ('soshotgn', 23, TURN), 'hkcaws': ('hkcaws', 25, -TURN), 'lrifle': ('lrifle', 28, TURN), 'plasma': ('plasma', 28, -TURN), 'm72gauss': ('m72gauss', 29, TURN), 'bozar': ('bozar', 30, -TURN),
    'flamethr': ('flamethr', 30, TURN), 'iflameth': ('iflameth', 32, -TURN), 'rlaunch': ('rlaunch', 34, TURN),
    'minigun': ('minigun', 32, TURN), 'aminigun': ('aminigun', 33, -TURN), 'vminigun': ('vminigun', 34, TURN), 'minilazr': ('minilazr', 32, -TURN),
    # Blades and points.
    'switchbd': ('switchbd', 13, 20), 'knife': ('items/knife', 17, None), 'knife3': ('knife3', 16, 0), 'oknife': ('oknife', 17, 0), 'jknife': ('jknife', 16, 0), 'shiv': ('shiv', 13, 0), 'vblade': ('vblade', 18, 0), 'wknife': ('wknife', 20, 0),
    'spear': ('items/spear', 32, None), 'spear2': ('spear2', 32, 22), 'spear3': ('spear3', 34, -TURN), 'plntspik': ('plntspik', 24, -TURN),
    # Blunt and close-quarters things.
    'club': ('club', 18, 0), 'crowbar': ('crowbar', 17, 0), 'slugger': ('slugger', 20, 0), 'wrench': ('wrench', 16, 0), 'shovel1': ('items/shovel1', 27, None), 'cutter': ('cutter', 16, 0),
    'sledge': ('items/sledge', 23, None), 'ssledge2': ('ssledge2', 24, TURN),
    'brsnuck': ('brsnuck', 10, 0), 'cprod3': ('cprod3', 24, TURN), 'gaunt': ('gaunt', 16, 0), 'mpwrfist': ('mpwrfist', 17, 0),
    # Quest sign.
    'barsign': ('barsign', 28, TURN),
    # Headgear, badges, jewelry, wrist gear and implants.
    'helmet': ('helmet', 13, None), 'helmet2': ('helmet2', 14, None), 'helmet3': ('helmet3', 14, None), 't51helm': ('t51helm', 15, None),
    'pipmed': ('pipmed', 13, None), 'psynull': ('psynull', 13, None), 'glasses': ('glasses', 11, 0), 'sunglass': ('sunglass', 11, 0),
    'band': ('band', 7, 0), 'tag': ('tag', 9, None), 'locket': ('locket', 9, None),
    'talisman': ('talisman', 10, None), 'sbadge': ('sbadge', 9, None), 'ranger1': ('ranger1', 10, None), 'rbadge': ('rbadge', 10, None),
    'tankrfob': ('tankrfob', 10, 0), 'annalock': ('annalock', 10, None), 'vicwatrf': ('vicwatrf', 12, None), 'bbadge': ('bbadge', 10, None), 'voicemod': ('voicemod', 11, None),
    'dice2': ('dice2', 9, None), 'goldwatc': ('goldwatc', 10, None), 'watch3': ('watch3', 10, None), 'chipblu': ('chipblu', 10, 0),
    'mag8ball': ('mag8ball', 10, None), 'exchip': ('exchip', 11, 0),
    # Clothes and armor: Fallout's own heaps, at half their size, so that only power armor is larger than a rifle.
    'ltharmor': ('items/ltharmor', 23, None), 'ltharmr2': ('items/ltharmor', 24, None, .75), 'maxinv': ('items/maxflr', 21, None), 'spleathr': ('items/maxflr', 20, None, 1.3), 'robeinv': ('items/robe', 21, None),
    'mtlarmor': ('items/mtlarmor', 25, None), 'mtlarmr2': ('items/mtlarmor', 26, None, .75), 'tesla': ('items/mtlarmor', 26, None, 1.3), 'cbtarmor': ('items/cmbtflx', 22, None), 'cbtarmr2': ('items/cmbtflx', 23, None, .75),
    'comba2a': ('items/cmbtflx', 24, None, 1.3), 'pwrarmor': ('items/pwrarmor', 29, None), 'parmor2': ('items/parmor2', 30, None),
    # Medicine, drink, food.
    'stimx': ('stimx', 12, None), 'stimpak': ('stimpak', 13, None), 'iv': ('iv', 13, None), 'healpwdr': ('healpwdr', 10, None), 'fedhypo': ('fedhypo', 12, 0), 'iguana': ('iguana', 12, None), 'mutasyrm': ('mutasyrm', 12, 0), 'jetanti': ('jetanti', 10, None),
    'dxboost2': ('dxboost2', 10, None), 'jet': ('jet', 10, None), 'lastdrug': ('lastdrug', 11, None), 'drg_rad2': ('drg_rad2', 9, None), '1staid': ('1staid', 14, None),
    'bottle': ('bottle', 12, None), 'gamabeer': ('gamabeer', 12, None), 'roenbeer': ('roenbeer', 12, None), 'gutrot': ('gutrot', 12, None), 'mola': ('mola', 12, None),
    # Books, disks, electronics.
    'frst_bk': ('frst_bk', 13, None), 'beckbook': ('beckbook', 13, None), 'deans': ('deans', 13, None), 'g&a': ('g&a', 13, None), 'scout': ('scout', 13, None), 'science': ('science', 13, None), 'natr': ('natr', 12, TURN),
    'raidmap': ('raidmap', 14, 0), 'disk1': ('disk1', 9, 0), 'shaftmap': ('shaftmap', 16, 0), 'chipred': ('chipred', 10, None), 'chipyel': ('chipyel', 10, None), 'chipgre': ('chipgre', 10, None),
    'motion': ('items/motion', 14, None), 'stlthboy': ('stlthboy', 11, None), 'robotplan': ('robotplan', 16, 0), 'turretplan': ('turretplan', 16, 0),
    # Grenades and the rest. Caps are small, medium and large piles.
    'grenadeo': ('grenadeo', 8, None), 'grenadep': ('grenadep', 9, None), 'grenadeq': ('grenadeq', 8, None), 'holygren': ('holygren', 9, None),
    'caps': ('caps', 9, None), '10mmjhp': ('10mmjhp', 10, None), '223fmj': ('223fmj', 13, None),  # Ammo packs (ammo.PACKS).
    'caps2': ('caps', 12, None), 'caps3': ('caps', 15, None),
    'bag': ('items/bag', 11, None), 'ammobelt': ('ammobelt', 14, None), 'bagc': ('items/bag2', 15, None), '5mmap': ('5mmap', 14, None),  # Pouches (ammo.POUCHES).
    'oilcan': ('oilcan', 12, None), 'ear1': ('ear1', 8, 0), 'brain2': ('brain2', 11, None), 'rock4': ('rock4', 11, None), 'standard': ('standard', 32, 52), 'dinner': ('dinner', 12, None),
    'anvil': ('ground/fanvil', 34, None), 'mushroom': ('ground/fmush', 11, None), 'bloodstone': ('ground/bldstn', 12, None),
}
PILES = {'GOLD_MEDIUM': 'caps2', 'GOLD_LARGE': 'caps3'}  # Cursor graphics with one inventory picture but ground pictures of their own.
DIABLO = {'ANVIL_OF_FURY': 'anvil', 'BLACK_MUSHROOM': 'mushroom', 'BLOOD_STONE': 'bloodstone'}

# Size: the longest side in PICTURES is Fallout's ground scale. These points map it onto the longest side of what is drawn, about two
# thirds of Diablo's drop pictures (pistol 26 -> 18, rifle and armor 33 -> 22 to 24, helmet 20 -> 12 px); nothing drawn is shorter
# than MIN_LONG nor thinner than MIN_THICK.
SIZE = ((0, 0), (9, 10), (13, 12), (15, 18), (29, 24), (40, 28))
MIN_LONG = 10
MIN_THICK = 4

# Brightness: the pictures are made for the brightest floor, the temple's; items are brought toward MEDIAN, their highlights bent,
# so that none shines and none vanishes; dark things stay a little darker than light ones. On darker floors the engine draws them
# at a lower light level (light_rows).
MEDIAN = 125
PULL = .9  # 1: every median exactly there.
COLOR = .75  # Dusty: Fallout's ground art is paler than its inventory art, and the stable colors have few hues.
WHITE = 205  # Nothing gets brighter than this,
DARK = 36  # nor darker than this.
EDGE = .8  # The lowest pixels of a thing, turned away from the light.

# Mean luma of each level type's floor (walls in view included) at light levels 0-15, measured on the converted levels (town,
# level 1, level 5; dungeon_type ids). Items are drawn at the light level that brings them nearest to GAIN times that: a little
# brighter than the floor, more so on the dark planks of the catacombs. Caves and hell keep Diablo's floors: no row, no change.
FLOORS = {
    0: (67, 64, 58, 54, 52, 47, 43, 37, 32, 29, 25, 20, 16, 12, 7, 0),
    1: (85, 74, 64, 56, 47, 39, 30, 23, 18, 13, 9, 5, 2, 1, 0, 0),
    2: (34, 28, 23, 18, 14, 10, 6, 3, 2, 1, 0, 0, 0, 0, 0, 0),
}
GAIN = {0: 1.1, 1: 2.4, 2: 5}

# The fall: height above the floor per frame (one per tick). Diablo's drop animations last 8 to 20 frames and play their sound in the
# middle, at 4 to 7; every one must end lying, so the bounce is over before the shortest ends.
FALL = (14, 22, 26, 25, 19, 9, 0, 3, 0)
FRAMES = 20
STILL = {'standard'}  # Lasts 8 frames only and never falls.
STAND_HEIGHT = 34  # The Star Shard's frames from 10 on show it on its stand.


def rgba(frame, f2pal):
    image = Image.new('RGBA', (frame.w, frame.h))
    image.putdata([(0, 0, 0, 0) if p == 0 else f2pal[p] + (255,) for p in frame.px])
    return image


def source(mpq, master, dat, f2pal, art):
    """The art in true color, cropped."""
    if art.startswith('ground/'):
        import d1gfx
        w, h, px, mask = d1gfx.decode_sprite(mpq.read('items\\%s.cel' % art[7:]), False, WIDTH)[0][-1]
        pal = d1gfx.load_pal(mpq.read('levels\\towndata\\town.pal'))
        image = Image.new('RGBA', (w, h))
        image.putdata([tuple(pal[p]) + (255,) if m else (0, 0, 0, 0) for p, m in zip(px, mask)])
    elif art.startswith('items/'):
        image = rgba(frm.Frm(master.read('art/%s.frm' % art)).dirs[0][0], f2pal)
    elif art in ('shaftmap', 'robotplan', 'turretplan'):
        import gear
        image = rgba(gear.plan(master, f2pal, art), f2pal)
    else:
        import items
        image = rgba(items.inven(master, art), f2pal)
    return image.crop(image.getchannel('A').getbbox())


def premultiplied(image):
    r, g, b, a = image.split()
    return Image.merge('RGBA', [ImageChops.multiply(x, a) for x in (r, g, b)] + [a])


def laid(image, size, turn, stretch=(1, 1)):
    """The picture lying on the floor, its longest side `size` pixels, then stretched. Colors stay multiplied by the coverage."""
    image = premultiplied(image)
    flat = 1
    if turn is not None:
        image = image.rotate(turn, Image.BICUBIC, expand=True)
        image = image.crop(image.getchannel('A').getbbox())
        flat = LYING
    factor = size / max(image.width, image.height * flat)
    width, height = image.width * factor * stretch[0], image.height * factor * flat * stretch[1]
    return image.resize((max(1, round(width)), max(1, round(height))), Image.LANCZOS if factor < 1 else Image.BICUBIC)


def lying(image, size, turn, lighter):
    """toned(laid(...)) scaled until what is drawn has the longest side SIZE gives and is at least MIN_THICK thick."""
    (a, x), (b, y) = next((p, q) for p, q in zip(SIZE, SIZE[1:]) if size <= q[0])
    target = max(MIN_LONG, x + (y - x) * (size - a) / (b - a))
    stretch = [1, 1]
    for _ in range(6):
        solid = toned(laid(image, size, turn, stretch), *lighter)
        width = max(x for x, _ in solid) - min(x for x, _ in solid) + 1
        height = max(y for _, y in solid) - min(y for _, y in solid) + 1
        if abs(max(width, height) - target) < 1 and min(width, height) >= MIN_THICK:
            break
        scale = target / max(width, height)
        stretch = [v * scale for v in stretch]
        short = 1 if height < width else 0  # Thin things get thicker, not longer.
        if min(width, height) * scale < MIN_THICK:
            stretch[short] *= (MIN_THICK + .5) / (min(width, height) * scale)
    return solid


def luma(rgb):
    return .3 * rgb[0] + .59 * rgb[1] + .11 * rgb[2]


def toned(image, lighter=1):
    """{(x, y): color} of a laid picture: covered pixels, brightness brought to the floor's, the lower edge shaded."""
    data = image.load()
    solid = {}
    for y in range(image.height):
        for x in range(image.width):
            r, g, b, a = data[x, y]
            if a >= 110:  # Blades and shafts are only a pixel or two wide: they must not break.
                solid[x, y] = tuple(min(255, v * 255 / a) for v in (r, g, b))
    values = sorted(luma(v) for v in solid.values())
    gain = lighter * (MEDIAN / max(10, values[len(values) // 2])) ** PULL
    out = {}
    for (x, y), rgb in solid.items():
        old = max(1, luma(rgb))
        new = old * gain
        if new > MEDIAN:  # Bent toward WHITE.
            new = MEDIAN + (WHITE - MEDIAN) * math.tanh((new - MEDIAN) / (WHITE - MEDIAN))
        if (x, y + 1) not in solid:
            new *= EDGE
        new = max(DARK, new)
        out[x, y] = tuple(min(255, (old + (v - old) * COLOR) * new / old) for v in rgb)
    return out


def nearest(cmap, rgb):
    """Never index 0, as `ColorMap.nearest` gives for dark colors: the engine draws no outline around it."""
    cache = getattr(cmap, '_ground_nearest', None)
    if cache is None:
        cache = cmap._ground_nearest = {}
    key = tuple(round(v) // 4 for v in rgb)
    if key not in cache:
        cache[key] = min(c.STABLE, key=lambda i: sum(k * (a - b) ** 2 for k, a, b in zip((2, 4, 3), cmap.d1[i], rgb)))
    return cache[key]


def shadow(solid, height):
    """Pixels of the floor the thing shades, to its right and below (the town's scenery casts its shadows that way, too)."""
    reach = ((0, 0), (1, 0), (0, 1), (1, 1), (2, 1)) + (((3, 1), (2, 2)) if height > 8 else ())
    return {(x + dx, y + dy) for x, y in solid for dx, dy in reach}  # Also under the thing: it shows while that falls.


def canvas(pixels, offset, lift=0):
    out = c.Canvas(WIDTH, HEIGHT)
    for (x, y), value in pixels.items():
        out.px[(offset[1] + y - lift) * WIDTH + offset[0] + x] = value
    return out


def frames(mpq, master, dat, f2pal, cmap, name):
    """The fall, the thing lying, its shadow."""
    art, size, turn, *lighter = PICTURES[name]
    solid = lying(source(mpq, master, dat, f2pal, art), size, turn, lighter)
    x0, x1 = min(x for x, _ in solid), max(x for x, _ in solid)
    y0, y1 = min(y for _, y in solid), max(y for _, y in solid)
    offset = CENTER[0] - (x0 + x1 + 1) // 2, CENTER[1] - (y0 + y1 + 1) // 2
    pixels = {at: nearest(cmap, rgb) for at, rgb in solid.items()}
    shade = canvas({at: 0 for at in shadow(solid, y1 - y0)}, offset)
    if name == 'rock4':
        return [canvas(pixels, offset)] * 10 + [canvas(pixels, offset, STAND_HEIGHT)] * 10 + [c.Canvas(WIDTH, HEIGHT)]  # No shadow: it would lie on the stand.
    fall = [] if name in STILL else [canvas(pixels, offset, lift) for lift in FALL]
    return fall + [canvas(pixels, offset)] * (FRAMES - len(fall)) + [shade]


def light_table(light):
    """Diablo's light table for one light level (engine/light_tables.cpp): each ramp shifts toward its dark end, past it black."""
    if light >= 15:
        return [0] * 256
    out, start = [], 0
    for steps in (16,) * 8 + (8,) * 4 + (16,) * 6:
        shift = light * steps // 16
        out += [0 if start + k == 0 or start + k + shift >= start + steps or start + k + shift == 255 else start + k + shift for k in range(steps)]
        start += steps
    return out


def light_rows(cmap, lying):
    """(level type, light level, light level for items): the items' mean luma, through the shared colors' light tables, nearest to
    GAIN times the floor's, never brighter at less light, and at least one step darker per two light levels (no glow in the dark)."""
    tables = [light_table(light) for light in range(16)]
    pixels = [v for canvas in lying for v in canvas.px if v is not None]
    items = [sum(luma(cmap.d1[t[v]]) for v in pixels) / len(pixels) for t in tables]
    out = []
    for kind, floor in FLOORS.items():
        last = 0
        for light, value in enumerate(floor):
            target = GAIN[kind] * value
            last = 15 if value == 0 else max(last, (light + 1) // 2, min(range(16), key=lambda k: abs(items[k] - target)))
            out.append((kind, light, last))
    return out


def rows():
    """Per inventory picture of the engine (ICURS value): its name in the tables and its picture here. Slots no item uses get the plain box."""
    import gear
    import items
    out = [(value, '', items.FALLBACK_ART) for value in range(items.FIRST_GUN_CURSOR + len(items.GUNS))]
    for name, value in items.icurs_values().items():
        if value < items.FIRST_EXTRA_CURSOR:
            art = DIABLO.get(name) or PILES.get(name) or items.CURSOR_ART.get(name, items.FALLBACK_ART)
            out[value] = (value, name, art)
    for i, (name, (art, _)) in enumerate(gear.CURSORS.items()):
        out[items.FIRST_EXTRA_CURSOR + i] = (items.FIRST_EXTRA_CURSOR + i, name, art or name)
    for i, armor in enumerate(items.ARMORS):
        out[items.armor_cursor_value(i)] = (items.armor_cursor_value(i), armor[0], armor[1])
    import ammo
    for i, pack in enumerate(ammo.PACKS):
        out[items.ammo_cursor_value(i)] = (items.ammo_cursor_value(i), pack[0], pack[1])
    for i, pouch in enumerate(ammo.POUCHES):
        out[items.pouch_cursor_value(i)] = (items.pouch_cursor_value(i), pouch[0], pouch[1])
    for art, _, _, _ in items.EXTRA_CURSORS:
        out[items.extra_cursor_value(art)] = (items.extra_cursor_value(art), art, art)
    for i, gun in enumerate(items.GUNS):
        out[items.FIRST_GUN_CURSOR + i] = (items.FIRST_GUN_CURSOR + i, gun[0], gun[1])
    return out


def convert(mpq, master, dat, f2pal, cmap):
    table = rows()
    used = sorted({picture for _, _, picture in table})
    pictures = {name: frames(mpq, master, dat, f2pal, cmap, name) for name in used}
    files = {name: c.build_group([c.encode_cel_frame(f) for f in pictures[name]]) for name in used}
    if set(files) != set(PICTURES) or len(set(files.values())) != len(files):
        raise SystemExit('ground: pictures no item uses or that look the same: ' + ', '.join(set(PICTURES) - set(files)))
    for name, data in files.items():
        c.write('items\\ground\\%s.cel' % name, data)
    c.write('txtdata\\fallout\\ground.tsv', ('\n'.join(['cursor\tpicture\titem'] + ['%d\t%s\t%s' % (value, picture, name) for value, name, picture in table]) + '\n').encode('utf-8'))
    lights = light_rows(cmap, [pictures[name][-2] for name in used])
    c.write('txtdata\\fallout\\groundlight.tsv', ('\n'.join(['type\tlight\titem'] + ['%d\t%d\t%d' % row for row in lights]) + '\n').encode('utf-8'))
    print('ground pictures:', len(used), 'light levels:', ' '.join('%d:%s' % (kind, ','.join(str(item) for k, _, item in lights if k == kind)) for kind in FLOORS))


def preview(path):
    """Every picture on two floor colors, three times enlarged."""
    import os
    import d1mpq
    import f2dat
    mpq = d1mpq.MpqArchive(os.path.join(c.ROOT, 'DIABDAT.MPQ'))
    master = f2dat.Dat(os.path.join(c.GAMEDATA, 'master.dat'))
    dat = f2dat.Dat(os.path.join(c.GAMEDATA, 'critter.dat'))
    f2pal = frm.load_pal(master.read('color.pal'))
    cmap = c.ColorMap(f2pal, mpq.read('levels\\towndata\\town.pal'))
    names = list(PICTURES)
    columns, cell = 14, (48, 40)
    sheet = Image.new('RGB', (columns * cell[0], -(-len(names) // columns) * cell[1]))
    for n, name in enumerate(names):
        *_, lying, shade = frames(mpq, master, dat, f2pal, cmap, name)
        floor = ((84, 66, 50), (58, 48, 40))[(n + n // columns) % 2]
        for y in range(cell[1]):
            for x in range(cell[0]):
                i = (CENTER[1] - cell[1] // 2 + y) * WIDTH + CENTER[0] - cell[0] // 2 + x
                at = n % columns * cell[0] + x, n // columns * cell[1] + y
                v = lying.px[i] if 0 <= i < len(lying.px) else None
                dark = 0 <= i < len(shade.px) and shade.px[i] is not None
                sheet.putpixel(at, tuple(cmap.d1[v]) if v is not None else tuple(k // 2 for k in floor) if dark else floor)
    sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST).save(path)
    for i in range(0, len(names), columns):
        print(' '.join(names[i:i + columns]))


if __name__ == '__main__':
    import sys
    preview(sys.argv[1])
