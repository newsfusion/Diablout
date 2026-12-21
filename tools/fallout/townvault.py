"""Town shortcuts to the mine and the Vault."""
import math

from PIL import Image, ImageDraw, ImageEnhance, ImageOps

import props
import townart

MINE = [(16, 68), (16, 69), (16, 70), (15, 70)]
MINE_OFFSET = (-94, -111)


def vault_shaft(master, pal, opened):
    """Use the Vault's lift markings around Fallout's recessed ladder and steel cover."""
    import vault
    import level

    lift_palette = vault.palette(bytes(768), 13)
    # Both states fit in the 3x3 cover diamonds centred on the level 13 trigger.
    image = Image.new('RGBA', (128, 64))
    shaft = townart.scenery(master, pal, 'traphol').resize((100, 50), Image.BICUBIC)
    shaft = ImageEnhance.Brightness(shaft).enhance(2.2)
    steel = townart.scenery(master, pal, 'trapflr1')
    for j in range(64):
        for i in range(128):
            x, y = i - 64, j - 32
            r = math.hypot(x, 2 * y)
            if r > 63:
                continue
            index = vault.lift(x * 1.9, y * 1.9, opened, 0)
            grain = townart.tile_hash(i, j) % 17 - 8
            if not index:
                rgb = (36, 30, 25)
            else:
                rgb = lift_palette[3 * index:3 * index + 3]
            if r < 41:
                if opened:
                    rgb = shaft.getpixel((x + 50, y + 25))[:3]
                else:
                    # Two sliding plates, with the original riveted floor texture.
                    v = level.luma(steel.getpixel((35 + x % 32 - 16, 16 + y % 12 - 6)))
                    v = 24 if abs(x) < 2 else v * .86
                    rgb = (v, v, v * .95)
            image.putpixel((i, j), tuple(max(0, min(255, int(c + grain))) for c in rgb) + (255,))
    return image


def mine(master, pal):
    """Shored mine mouth with an ore cart parked beside the shaft."""
    def wall(name):
        return ImageOps.mirror(props.pictures(master, pal, 'walls/' + name)[0])

    art = Image.new('RGBA', (154, 147))
    art.alpha_composite(townart.scenery(master, pal, 'rock03'), (22, 0))
    ImageDraw.Draw(art).polygon([(13, 26), (134, 57), (134, 124), (13, 92)], fill=(16, 13, 11))
    art.alpha_composite(wall('mineent1'))
    art.alpha_composite(wall('mineent2'), (0, 17))
    art.alpha_composite(townart.scenery(master, pal, 'minecrt1'), (8, 63))
    return ImageEnhance.Brightness(art.resize((120, 115), Image.LANCZOS)).enhance(1.4)


def stamp(columns, footprint, pic, anchor, offset):
    """Slice the facade into the same depth-sorted columns as the houses."""
    ax, ay = townart.iso(*anchor)
    left, top = ax + offset[0], ay + offset[1]
    for tile in sorted(footprint, key=lambda t: -sum(t)):
        cx, cy = townart.iso(*tile)
        column = columns.get(tile)
        for i in range(64):
            x = cx - 32 + i - left
            if not 0 <= x < pic.width:
                continue
            bottom = cy + 31 - top
            for y in range(max(0, bottom - 255), min(pic.height, bottom + 1 - (31 - min(i, 63 - i)) // 2)):
                r, g, b, a = pic.getpixel((x, y))
                if a >= 128:
                    column[(255 - bottom + y) * 64 + i] = columns.nearest((r, g, b))
                    pic.putpixel((x, y), (0, 0, 0, 0))
