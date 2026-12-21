"""Small scenes along the water main. Frame order matches fallout_waterline.cpp."""
from PIL import Image, ImageDraw, ImageEnhance

import convert as c
import gear
import props

# Stencilled pipe and bulkhead numbers, large enough to survive palette reduction.
GLYPHS = dict(zip('0134567P-', ('75557', '26227', '71717', '55711', '74717',
                               '74757', '71111', '75744', '00700')))
AMBER = (245, 188, 74)
BLUE = (61, 178, 253)


def plate(draw, x, y, text, color=AMBER, scale=2):
    w = (4 * len(text) - 1) * scale
    draw.rectangle((x - 3, y - 3, x + w + 2, y + 5 * scale + 2), (25, 28, 27), (131, 117, 91))
    for ch in text:
        for dy, bits in enumerate(GLYPHS[ch]):
            for dx in range(3):
                if int(bits) & (4 >> dx):
                    a, b = x + dx * scale, y + dy * scale
                    draw.rectangle((a, b, a + scale - 1, b + scale - 1), color)
        x += 4 * scale


def convert(master, critters, pal, cmap):
    frames = []

    def start():
        nonlocal image, draw
        image = Image.new('RGBA', (112, 96))
        draw = ImageDraw.Draw(image)

    def put(name, x, base, width, height, light=1.38):
        art = props.picture(master, pal, name) if isinstance(name, str) else name
        art = art.crop(art.getbbox())
        art = gear.scaled(art, min(width / art.width, height / art.height))
        art = ImageEnhance.Brightness(art).enhance(light)
        image.alpha_composite(art, (x - art.width // 2, base - art.height))

    def finish():
        frames.append(c.encode_cel_frame(gear.canvas_of(image, cmap)))

    image = draw = None
    # 0–1. A split standpipe, collection cans and a returned tray of IV bottles.
    for clinic in (False, True):
        start()
        put('garpipe2', 27, 79, 24, 73)
        put('tub1', 42, 87, 45, 28)
        draw.line([(32, 24), (33, 38), (35, 44), (36, 61)], (98, 171, 183), 2)
        for y in (28, 37, 49, 56, 65):
            draw.line((35, y, 35, y + 2), (177, 225, 228))
        draw.ellipse((29, 65, 50, 70), (55, 102, 116), (133, 186, 190))
        for x, y in ((62, 70), (76, 74), (62, 82)):
            put('inven/flask', x, y, 15, 21, 1.65)
        if clinic:
            put('crate1', 85, 89, 29, 22)
            for x in (76, 82, 88, 94):
                draw.rectangle((x, 65, x + 3, 74), (122, 161, 163), (212, 223, 208))
                draw.rectangle((x + 1, 62, x + 2, 64), (171, 195, 190))
            draw.rectangle((83, 78, 89, 80), (193, 52, 29))
            draw.rectangle((85, 76, 87, 82), (193, 52, 29))
        finish()

    # 2. A salvaged keypad serves as Set's till. Each brass tag has a punched hole.
    start()
    put('boxes1', 47, 86, 62, 42)
    put('keybrd01', 42, 61, 32, 31)
    for x, y in ((65, 77), (75, 82), (83, 75)):
        for dy in (0, -3, -6, -9):
            draw.ellipse((x, y + dy, x + 11, y + dy + 5), (184, 126, 48), (241, 196, 103))
            draw.ellipse((x + 4, y + dy + 1, x + 7, y + dy + 3), (49, 39, 28))
    finish()

    def jackal(x, y, k):
        points = [(-12, -14), (-4, -7), (4, -7), (12, -14), (9, -1), (3, 6), (0, 12), (-3, 6), (-9, -1)]
        draw.polygon([(x + dx * k, y + dy * k) for dx, dy in points], (208, 65, 29), (251, 120, 55))
        for side in (-1, 1):
            draw.line((x + side * 6 * k, y - 2 * k, x + side * 2 * k, y), (33, 25, 22), k)
        draw.rectangle((x - k, y + 7 * k, x + k, y + 9 * k), (24, 22, 21))

    # 3–4. A painted-over toll sign and the confiscated tool crates below it.
    start()
    put('vdoorf', 56, 83, 74, 73)
    draw.ellipse((32, 28, 62, 66), outline=(172, 181, 133), width=3)
    for x in (38, 45, 52):
        draw.line((x, 35, x, 60), (172, 181, 133), 2)
    jackal(61, 48, 2)
    finish()
    start()
    put('boxes1', 51, 88, 80, 57)
    put('inven/suprtool', 48, 51, 31, 23)
    put('inven/wrench', 72, 58, 31, 19)
    jackal(40, 70, 1)
    finish()

    # 5–7. Salvaged machinery, then the open eye housing, then its empty cradle.
    eye = gear.rgba(c.Critter(critters, 'mafeye').load('aa')[0][3][0], pal)
    for stage in range(3):
        start()
        put('table1', 56, 89, 78, 57)
        put('inven/motor', 39, 52, 26, 22)
        put('inven/chipred', 69, 57, 22, 15)
        put('inven/wrench', 48, 61, 23, 14)
        if stage == 1:
            put(eye, 63, 44, 46, 39, 2.0)
            draw.line((49, 32, 79, 29), BLUE, 3)
        if stage == 2:
            put('keybrd01', 68, 51, 32, 28)
        if stage:
            draw.line((25, 55, 50, 66), BLUE, 3)
            draw.line((50, 66, 87, 53), BLUE, 3)
        finish()

    # 8. Gnawed hoses at a hot drain. The frayed ends and steam are part of the fixture.
    start()
    put('pipes1', 48, 78, 72, 55)
    put('vent1', 75, 88, 32, 23)
    for x in (30, 43):
        for width, color in ((7, (34, 26, 22)), (4, (149, 100, 54)), (1, (217, 166, 82))):
            draw.line([(x, 57), (x - 11, 72), (x - 6, 82), (x + 6, 85)], color, width)
        for dy in (-3, 0, 3):
            draw.line((x + 6, 85, x + 10, 85 + dy), (205, 182, 128))
    for x in (67, 76, 83):
        draw.line([(x, 68), (x - 3, 60), (x + 1, 51), (x - 2, 43)], (185, 183, 155), 2)
    finish()

    # 9. Two pipes with the same serial plate seen in the Vault.
    start()
    put('garpipe3', 49, 86, 72, 82)
    plate(draw, 44, 44, 'P-17')
    finish()
    for floor in range(13, 17):
        start()
        put('vdoorf', 55, 86, 80, 83)
        put('garpipe2', 23, 89, 17, 81)
        plate(draw, 44, 28, str(floor), (202, 222, 209), 3)
        plate(draw, 39, 55, 'P-17')
        finish()

    # 14–17. Floor overlays along the four isometric axes, then flow arrows.
    for kind in ('prints', 'arrow'):
        for dx, dy in ((1, 1), (-1, 1), (-1, -1), (1, -1)):
            start()
            def xy(u, v):
                return 56 + dx * (u - v), 80 + dy * (u + v) // 2
            if kind == 'prints':
                for u, v in ((-10, -3), (0, 3), (10, -3)):
                    for a, b, width, color in ((-4, -2, 3, (49, 56, 56)), (0, 4, 4, (42, 59, 64)), (1, 3, 1, (129, 165, 165))):
                        draw.line((xy(u + a, v), xy(u + b, v)), color, width)
            else:
                # Keep the tip on the isometric axis, with distinct shaft and head.
                tip = xy(17, 0)
                shaft = xy(-16, 0)
                draw.line((shaft, tip), AMBER, 4)
                draw.polygon([tip, xy(-4, -10), xy(-4, 10)], AMBER)
            finish()
    assert len(frames) == 22
    c.write(r'data\fallout\waterline.cel', c.build_group(frames))
