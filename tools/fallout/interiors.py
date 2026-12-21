"""Non-interactive room dressing on solid wall tiles, in depth order."""
from PIL import Image, ImageEnhance, ImageOps

import convert as c
import gear
import props

# On a wall rising to the right, the first prop is uphill of the second.
# Orient the source art here before reflecting the whole scene for the other
# wall. The first pair marks the approach, the last prop can stand alone.
ROOMS = (
    'chair3 table1 char06 flamp1 -chair1 table2 flamp2 -char05',  # Saloon
    '-mdesk1 char03 bedmilt1 boxes1 bed4 flamp2 boxes3 bedmilt1',  # Barracks
    'boxes1 crate1 boxes3 boxes1 -mdesk2 boxes3 crate1 boxes1',  # Stores
    'comp2 char03 -comp1 -char04 -mdesk1 char03 comp5 -comp1',  # Watch
    'comp2 char03 -comp1 -char04 encl40 keybrd02 v13comm comp5',  # Checkpoint
    'comp4 medtbl01 stcomp03 vbed eyechart medtbl01 comp4 vbed',  # Ward
    'gtank01 comp2 gtank02 comp5 holo keybrd02 stcomp02 gtank01',  # Research
    'power1 encl32 glcomp02 power1 encl32 stcomp03 comp2 power1',  # Command
)

# Freestanding lab fixtures replace seven solid decoration slots. Keep their
# original frame counts and widths, including on levels loaded from a save.
LABS = {
    13: 'comp5 keybrd01 encl40 v13comm comp2 preschar scomp1',
    14: 'medtbl01 gtank02 holo medtbl04 gtank01 keybrd02 scomp2',
    15: 'holo glcomp02 medtbl03 stcomp01 comp5 comp7 gtank02',
    16: 'power1 encl32 glcomp01 stcomp02 comp6 stcomp03 comp1',
}


def lab_objects(master, f2pal, cmap):
    def frame(name, width=128, light=1.27):
        image = props.picture(master, f2pal, name)
        image = image.crop(image.getbbox())
        image = gear.scaled(image, min(1.12, 68 / image.width, 82 / image.height))
        image = ImageEnhance.Brightness(image).enhance(light)
        canvas = Image.new('RGBA', (width, 96))
        canvas.alpha_composite(image, ((width - image.width) // 2, 90 - image.height))
        return c.encode_cel_frame(gear.canvas_of(canvas, cmap))

    # Preserve the door hinge across both states by scaling the full animation bounds.
    for slot, name in (('weapstnd', 'locker2'), ('armstand', 'locker3')):
        poses = props.pictures(master, f2pal, 'items/' + name)
        states = []
        for image in (poses[0], poses[-1]):
            image = gear.scaled(image, min(76 / image.width, 82 / image.height))
            image = ImageEnhance.Brightness(image).enhance(1.35)
            canvas = Image.new('RGBA', (96, 96))
            canvas.alpha_composite(image, ((96 - image.width) // 2, 90 - image.height))
            states.append(c.encode_cel_frame(gear.canvas_of(canvas, cmap)))
        c.write('objects\\v' + slot + '.cel', c.build_group(states * (2 if slot == 'weapstnd' else 1)))

    # Bleed's infirmary keeps the walkable corpses and the blood-stained temple floor.
    for slot, fixtures in (('tnudem', 'medtbl01 medtbl04 gtank02 keybrd02'),
                           ('tnudew', 'stake04 gtank01 medtbl03')):
        c.write('objects\\clinic' + slot + '.cel', c.build_group([frame(name) for name in fixtures.split()]))

    # Using the terminal advances the old cauldron to frame 3.
    terminal = c.build_group([frame('comp3', 96, light) for light in (1.55, 1, .53)])
    for level, row in LABS.items():
        frames = [frame(name) for name in row.split()]
        assert len(frames) == 7
        prefix = f'objects\\v{level}'
        c.write(prefix + 'tnudem.cel', c.build_group(frames[:4]))
        c.write(prefix + 'tnudew.cel', c.build_group(frames[4:]))
        c.write(prefix + 'cauldren.cel', terminal)


def blood_frame(image, cmap):
    """Use L2's red light ramp for stains. Preserve clothing and bone highlights."""
    canvas = gear.canvas_of(image, cmap)
    for i, (r, g, b, a) in enumerate(image.getdata()):
        if a >= 128 and r > 2 * max(g, b) and r >= 36:
            canvas.px[i] = max(1, min(14, 21 - r // 5))
    return c.encode_cel_frame(canvas)


def wall_blood(master, f2pal, cmap):
    """Project Fallout splashes onto each wall, with vertical drips below."""
    for left in (True, False):
        for variant in (0, 1):
            frame = Image.new('RGBA', (96, 68))
            if variant:
                spots = ((5, 36, 25, 21, 10), (3, 50, 16, 9, 8), (2, 44, 21, 6, 6),
                         (1, 34, 35, 7, 4), (2, 56, 10, 4, 3), (3, 42, 38, 5, 5))
            else:
                spots = ((4, 36, 16, 24, 22), (3, 39, 8, 8, 6), (1, 50, 37, 7, 5), (2, 34, 30, 5, 3))
            for n, x, y, w, h in spots:
                splash = props.picture(master, f2pal, f'blood{n:02}').resize((w, h), Image.NEAREST)
                for col in range(w):
                    dx = x + col - 48
                    dy = y + (dx if not left else -dx) // 2
                    frame.alpha_composite(splash.crop((col, 0, col + 1, h)), (x + col, dy))
            for x in range(36, 60):
                bottom = max((y for y in range(55) if frame.getpixel((x, y))[3]), default=0)
                if bottom and (x + variant) % 3 == 0:
                    for y in range(bottom, bottom + 3 + (x * 13 + variant) % 19):
                        frame.putpixel((x, y), (58, 5, 5, 255))
            yield blood_frame(frame, cmap)


def floor_blood(master, f2pal, cmap):
    """HideoutBlood frames 12–20. Keep all marks within the 64×32 diamond."""
    for name in ('blood05', 'blood07', 'blood09'):
        frame = Image.new('RGBA', (64, 32))
        pool = props.picture(master, f2pal, name)
        pool.thumbnail((38, 18), Image.NEAREST)
        frame.alpha_composite(pool, (32 - pool.width // 2, 16 - pool.height // 2))
        yield blood_frame(frame, cmap)
    for kind in ('drag', 'remains', 'drops'):
        for mirror in (False, True):
            frame = Image.new('RGBA', (64, 32))
            if kind == 'remains':
                frame.alpha_composite(props.picture(master, f2pal, 'blood04'), (13, 7))
                body = props.picture(master, f2pal, 'bone04' if mirror else 'dead02')
                frame.alpha_composite(body.resize((36, 15), Image.LANCZOS), (14, 8))
            else:
                for i, x in enumerate((-11, -5, 1, 8, 12)):
                    w = (14, 11, 12, 8, 5)[i] if kind == 'drag' else (7, 5, 3, 4, 2)[i]
                    h = max(2, w // 2)
                    spot = props.picture(master, f2pal, f'blood0{1 + i % 3}')
                    frame.alpha_composite(spot.resize((w, h), Image.NEAREST),
                                          (32 + x - w // 2, 16 + x // 2 - h // 2 + i % 2))
            yield blood_frame(ImageOps.mirror(frame) if mirror else frame, cmap)


def convert(master, f2pal, cmap):
    lab_objects(master, f2pal, cmap)
    floor_details(master, f2pal, cmap)
    frames = []
    for row in ROOMS:
        assert len(row.split()) == 8
        for mirror in (False, True):
            for name in row.split():
                image = props.picture(master, f2pal, name)
                image = image.crop(image.getbbox())
                if mirror:
                    image = ImageOps.mirror(image)
                # Lift the store's brown packing cases out of the brown floor.
                light = 1.65 if name in ('boxes1', 'boxes3', 'crate1') else 1.33
                image = ImageEnhance.Brightness(image).enhance(light)
                image = gear.scaled(image, min(1.2, 52 / image.width, 72 / image.height))
                frame = Image.new('RGBA', (96, 96))
                rise = 37 if name == 'eyechart' else 0
                frame.alpha_composite(image, ((96 - image.width) // 2, 96 - image.height - rise))
                frames.append(c.encode_cel_frame(gear.canvas_of(frame, cmap)))
    assert len(frames) == 128
    # FalloutDrawFurniture draws three fittings per wall direction and hideout.
    # Reverse the perspective of lettering by shifting columns, never flipping text.
    for row in (('wantsign', 'graf03', 'barsign'), ('vent1', 'wantsign', 'graf08'),
                ('sign04', 'graf03', 'vent1'), ('vent1', 'vent2', 'radsign1')):
        for left in (True, False):
            for name in row:
                image = props.picture(master, f2pal, name)
                image = image.crop(image.getbbox())
                image = gear.scaled(image, min(29 / image.width, 36 / image.height))
                image = ImageEnhance.Brightness(image).enhance(1.45)
                frame = Image.new('RGBA', (96, 44))
                slope = .55 if name in ('vent2', 'radsign1') else -.3
                for x in range(image.width):
                    dx = x - image.width // 2
                    dy = round(dx * ((-.5 if left else .5) - slope))
                    frame.alpha_composite(image.crop((x, 0, x + 1, image.height)),
                                          (48 + dx, 22 - image.height // 2 + dy))
                frames.append(c.encode_cel_frame(gear.canvas_of(frame, cmap)))
    frames.extend(wall_blood(master, f2pal, cmap))
    c.write('data\\fallout\\interiors.cel', c.build_group(frames))


def floor_details(master, f2pal, cmap):
    """Small ground marks for the inner temple, freight hall, depot and ward."""
    import level
    from catacombs import shade, STEEL, WOOD
    frames = []
    for name in ('blood04', 'blood02', 'blood03'):
        image = props.picture(master, f2pal, name)
        frame = Image.new('RGBA', (64, 32))
        frame.alpha_composite(image, ((64 - image.width) // 2, (32 - image.height) // 2))
        frames.append(c.encode_cel_frame(gear.canvas_of(frame, cmap)))
    # Worn skids along each plank direction. Break up both tracks so they
    # never read as an edge, rail or a solid line through the room.
    for mirror in (False, True):
        frame = c.Canvas(64, 32)
        for x in range(10, 52):
            for d in (-4, -3, 3, 4):
                if (x * 7 + d * 13) % 17 < 6:
                    continue
                y = 16 + (x - 32) // 2 + d
                frame.px[y * 64 + (63 - x if mirror else x)] = shade(WOOD, 115 if d in (-4, 3) else 38)
        frames.append(c.encode_cel_frame(frame))
    for name, ramp, brightness in (('grt2000', 96, 78), ('stlflr01', 48, 113)):
        tile, mean = level.flagstones(level.rgb_frame(master, 'art/tiles/' + name + '.frm', f2pal))
        frame = c.Canvas(64, 32)
        for y in range(32):
            for x in range(64):
                edge = level.top_edge(x) - 128
                if edge <= y < 32 - edge:
                    value = brightness + tile[y][x] - mean
                    frame.px[y * 64 + x] = shade(ramp, 44 if y in (edge, 31 - edge) else value)
        frames.append(c.encode_cel_frame(frame))
    # Small scraps inside the floor diamond so tile order cannot clip them.
    for name in ('trash1', 'trash2', 'trash3', 'trash4'):
        image = props.picture(master, f2pal, name)
        image = gear.scaled(image, min(1, 32 / image.width, 15 / image.height))
        frame = Image.new('RGBA', (64, 32))
        frame.alpha_composite(image, ((64 - image.width) // 2, (32 - image.height) // 2))
        frames.append(c.encode_cel_frame(gear.canvas_of(frame, cmap)))
    # Recess the Fallout grate inside a beveled steel rim on the watch floor.
    tile, mean = level.flagstones(level.rgb_frame(master, 'art/tiles/grt2000.frm', f2pal))
    frame = c.Canvas(64, 32)
    for y in range(32):
        for x in range(64):
            radius = abs(x - 32) + 2 * abs(y - 16)
            if radius <= 26:
                value = 52 + .7 * (tile[y][x] - mean)
                if radius >= 21:
                    value = 28 if radius >= 25 else 119 if y < 16 else 73
                frame.px[y * 64 + x] = shade(STEEL, value)
    frames.append(c.encode_cel_frame(frame))
    frames.extend(floor_blood(master, f2pal, cmap))
    c.write(r'data\fallout\floor_details.cel', c.build_group(frames))
