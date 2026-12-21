"""Build the 640x480 front-end screens and the in-game terminal bezels."""
import io
import os

from PIL import Image, ImageDraw, ImageEnhance

import convert as c
import panels
import ui


def write_pcx(name, size, pixels, palette):
    image = Image.frombytes('P', size, bytes(pixels))
    image.putpalette(palette)
    data = io.BytesIO()
    image.save(data, format='PCX')
    c.write('ui_art\\%s.pcx' % name, data.getvalue())


def menu_pointer(art, palette):
    """Both SDL and software cursors use index 0 for transparency and the top left as hotspot."""
    arrow = art(os.path.splitext(os.path.basename(ui.POINTER))[0])
    # Use the gold and yellow ramps shared by the default UI and secondary screens.
    q = panels.Quantizer(palette, {'arrow': [*range(176, 192), *range(130, 136)]})
    px, _ = panels.quantized(arrow, ['arrow'] * (arrow.width * arrow.height), q)
    write_pcx('cursor', arrow.size, px, bytes(v for rgb in palette for v in rgb))
    return {i: palette[i] for i in set(px) if i}


def background(name, image, cursor_colors):
    # Keep black at 0 and slots 1..9 free for FalloutMenuPalette's text inks.
    reserved = dict(cursor_colors)
    if name == 'hero':
        # A blue ramp for the jumpsuit portraits in looks.hero_portraits.
        for i in range(12):
            reserved[244 + i] = (6 + i * 7, 18 + i * 13, 36 + i * 19)
    slots = [i for i in range(10, 256) if i not in reserved]
    indexed = image.convert('RGB').quantize(len(slots))
    palette = bytearray(768)
    for i, rgb in reserved.items():
        palette[3*i:3*i+3] = bytes(rgb)
    colors = indexed.getpalette()
    for i, slot in enumerate(slots[:len(colors) // 3]):
        palette[3*slot:3*slot+3] = bytes(colors[3*i:3*i+3])
    pixels = indexed.tobytes().translate(bytes(slots).ljust(256, b'\0'))
    write_pcx('fo_' + name, image.size, pixels, bytes(palette))


def screens(art, mpq):
    gate_path = os.path.join(c.ROOT, 'Diablout-Gate.png')
    if os.path.isfile(gate_path):
        gate = Image.open(gate_path).convert('RGBA')
    else:
        gate = panels.metal(art, 640, 480).convert('RGBA')
        panels.bevel(gate, (0, 0, 640, 480), 8)
        for x in (20, 619):
            for y in (20, 459):
                panels.put_screw(gate, art, (x, y))
        panels.screen(gate, art, (44, 142, 596, 444))
        panels.glass(gate, (44, 142, 596, 444), 13, .25)

    logo_path = os.path.join(c.ROOT, 'Diablout-Logo.png')
    if os.path.isfile(logo_path):
        logo = Image.open(logo_path).convert('RGBA')
    else:
        logo = Image.new('RGBA', (180, 60))
        panels.text(logo, art, 'DIABLOUT', 90, 12, (244, 189, 84), 'font4.aaf', True)
        panels.text(logo, art, 'ALPHA 1', 90, 38, (112, 235, 131), center=True)

    def brand(img, center, top, width):
        mark = logo.resize((width, round(width * logo.height / logo.width)), Image.LANCZOS)
        img.alpha_composite(mark, (center - width // 2, top))

    # Secondary screens use the shared colors of Diablo's UI palettes.
    palette = c.d1gfx.load_pal(mpq.read('ui_art\\selgame.pcx')[-768:])
    cursor_colors = menu_pointer(art, palette)
    q = panels.Quantizer(palette, {'logo': [0, *range(16, 32), *range(112, 256)]})
    mark = logo.resize((375, 125), Image.LANCZOS)
    c.write('ui_art\\fo_logo.clx', ui.clx(panels.frame_of(mark, ['logo'] * (375 * 125), q)))

    game = c.d1gfx.load_pal(mpq.read('levels\\towndata\\town.pal'))
    q = panels.Quantizer(game, {'logo': c.STABLE})
    mark = logo.resize((288, 96), Image.LANCZOS)
    c.write('data\\fallout\\pause.clx', ui.clx(panels.frame_of(mark, ['logo'] * (288 * 96), q)))

    title = gate.resize((640, 480), Image.LANCZOS)
    brand(title, 320, 6, 378)
    background('title', title, cursor_colors)

    main = Image.new('RGBA', title.size, 'black')
    main.alpha_composite(ImageEnhance.Brightness(gate.resize((576, 432), Image.LANCZOS)).enhance(.57), (159, 10))
    brand(main, 166, 25, 318)
    background('main', main, cursor_colors)

    hero = Image.new('RGBA', title.size, 'black')
    plate = panels.metal(art, 632, 328)
    panels.bevel(plate, (0, 0, 632, 328), 4)
    for x in (10, 621):
        for y in (10, 317):
            panels.put_screw(plate, art, (x, y))
    hero.alpha_composite(plate, (4, 148))

    def display(img, box):
        panels.screen(img, art, box)
        panels.glass(img, box, 13, .25)

    display(hero, (29, 162, 611, 195))
    # selgame draws the logo separately. Preserve its palette and the cursor ramps.
    game = hero.copy()
    for box in [(23, 211, 255, 462), (277, 211, 617, 416), (277, 428, 617, 462)]:
        display(game, box)
    draw = ImageDraw.Draw(game)
    for left, right in [(33, 245), (287, 607)]:
        draw.line((left, 246, right, 246), fill=(61, 89, 49))
    for y in (221, 451):
        panels.put_screw(game, art, (266, y))
    draw.line((444, 434, 444, 455), fill=(61, 89, 49))
    # Slots 32..111 are unused by the logo, cursor and menu text.
    indexed = game.convert('RGB').quantize(80)
    colors = bytearray(v for rgb in palette for v in rgb)
    panel_colors = bytes(indexed.getpalette()[:240]).ljust(240, b'\0')
    colors[3 * 32:3 * 112] = panel_colors
    slots = [32 + i if any(panel_colors[3*i:3*i+3]) else 0 for i in range(80)]
    pixels = indexed.tobytes().translate(bytes(slots).ljust(256, b'\0'))
    write_pcx('selgame', game.size, pixels, bytes(colors))

    brand(hero, 320, 10, 375)
    for box in [(29, 211, 211, 289), (29, 316, 211, 450),
                (234, 211, 618, 417), (234, 428, 618, 462)]:
        display(hero, box)
    draw = ImageDraw.Draw(hero)
    for y in (246, 422):
        draw.line((245, y, 606, y), fill=(61, 89, 49))
    draw.line((39, 350, 200, 350), fill=(61, 89, 49))
    for x in (44, 196):
        panels.put_screw(hero, art, (x, 302))
    panels.text(hero, art, 'VAULT 13', 120, 294, center=True)
    background('hero', hero, cursor_colors)


def dialogs(art, metal, q):
    # DrawSLine also copies the top three rows as the store's horizontal dividers.
    def save(name, images):
        frames = [panels.frame_of(img, ['anyg'] * (img.width * img.height), q) for img in images]
        c.write('data\\%s.cel' % name, c.build_group([c.encode_cel_frame(ui.canvas(f)) for f in frames]))

    frames = []
    for width in (605, 285):
        img = metal.crop((0, 0, width, 317))
        panels.bevel(img, (0, 0, width, 317), 3)
        panels.bevel(img, (7, 7, width - 7, 310), 3, raised=False)
        draw = ImageDraw.Draw(img)
        draw.rectangle((10, 10, width - 11, 306), fill='black')
        for x in (5, width - 6):
            for y in (5, 311):
                panels.put_screw(img, art, (x, y), 7)
        for x in (15, width - 30):
            draw.line((x, 7, x + 14, 7), fill=(40, 200, 70))
        frames.append(panels.frame_of(img, ['anyg'] * (width * 317), q))
    c.write('data\\fallout\\dialogs.clx', ui.clx(*frames))
    sliders = []
    for i in range(14):
        img = metal.crop((0, 0, 12, 12))
        panels.bevel(img, (0, 0, 12, 12), raised=i not in (10, 11, 13))
        draw = ImageDraw.Draw(img)
        if 8 <= i < 12:
            y = 3 if i % 2 else 8
            draw.polygon([(2, 11-y), (5, y), (9, 11-y)], fill=(150, 255, 140))
        elif i == 12:
            for y in (3, 5, 7):
                draw.line((3, y, 8, y), fill=(40, 200, 70))
        else:
            draw.rectangle((2, 0, 9, 11), fill='black')
        sliders.append(img)
    save('textslid', sliders)
