"""Trap plates and triggered effects for fallout_trap_art.cpp, in Diablo's stable palette."""
from PIL import Image

import convert as c
import gear
import props
import ui


def convert(master, f2pal, cmap):
    def pictures(name):
        return props.pictures(master, f2pal, name)

    def center(frame, image, x, y):
        frame.alpha_composite(image, (x - image.width // 2, y - image.height // 2))

    def encode(frame):
        canvas = gear.canvas_of(frame, cmap)
        return canvas.w, canvas.h, [v or 0 for v in canvas.px], [v is not None for v in canvas.px]

    # The Temple's steel pressure plate carries the payload shown by the corresponding skill.
    plate = gear.scaled(pictures('scenery/stltrap1')[0], 1.3)
    frames = []
    for sid in ('LightningWall', 'Immolation', 'Warp'):
        frame = Image.new('RGBA', (48, 36))
        center(frame, plate, 24, 21)
        charge = pictures('inven/' + gear.ABILITY_ART[sid])[0]
        charge.thumbnail((23, 16), Image.LANCZOS)
        center(frame, charge, 24, 16)
        frames.append(encode(frame))

    # Blasts and arcs use the same Fallout sources as the frag and pulse grenades.
    for name in ('fblast', 'fpulse'):
        frames.extend(encode(image) for image in gear.blast(master, f2pal, name))

    # Small staggered flame fronts above the coals. Keep the brightest frames of the explosion.
    flames = [im.crop(im.getbbox()) for im in pictures('misc/expb')[:4]]
    coals = pictures('scenery/woodfire')[0]
    for i in range(12):
        frame = Image.new('RGBA', (112, 80))
        center(frame, coals, 56, 55)
        for j, (x, y) in enumerate(((56, 42), (32, 54), (80, 54), (56, 63))):
            flame = gear.scaled(flames[(i + j) % 4], (0.95, 0.75, 0.85)[(i + j) % 3])
            center(frame, flame, x, y - flame.height // 2)
        frames.append(encode(frame))

    assert len(frames) == 29
    c.write('data\\fallout\\traps.clx', ui.clx(*frames))
