"""Fallout effects in the animation slots shared by skills, gear and monsters."""
import csv
import math

from PIL import Image, ImageEnhance, ImageFilter, ImageOps

import convert as c
import gear
import props


# Source frames point up and right. Angles measured clockwise from screen right.
SHOTS = {
    'Fireball': ('fthro', -69, 32),  # Fire Pulse and the original fireball share this slot.
    'MagmaBall': ('fthro', -69, 38),
    'FireArrow': ('lazrpis', -35, 25),
    'LightningArrow': ('elect', -42, 24),
    'HolyBolt': ('plzmrif', -50, 26),
    'Acid': ('pball2', -41, 22),
}
BLASTS = {
    'MagmaBallExplosion': ('expb', 65), 'BigExplosion': ('expp', 98),
    'DiabloApocalypseBoom': ('roktxpd', 110), 'HolyBoltExplosion': ('explodeg', 64),
    'AcidSplat': ('explodeg', 38), 'ApocalypseBoom': ('empxpld', 86),
    'Resurrect': ('empxpld', 65),
}
COLORS = {'BloodStar': '#5ffaff', 'BloodStarBlue': '#639aff',
          'BloodStarYellow': '#ffcc41', 'BloodStarRed': '#ff5037'}


def tint(image, color):
    out = ImageOps.colorize(image.convert('L'), '#140e09', 'white', mid=color, midpoint=110)
    out.putalpha(image.getchannel('A'))
    return out


def arc(src, size):
    # Give thin EMP filaments a cold rim so they remain visible over pale floors.
    core = src.resize(size, Image.BILINEAR)
    rim = Image.new('RGBA', size, '#6494ed')
    rim.putalpha(core.getchannel('A').filter(ImageFilter.MaxFilter(3)))
    rim.alpha_composite(core)
    return rim


def convert(master, f2pal, cmap):
    art = {}
    for name in ('fthro', 'lazrpis', 'elect', 'plzmrif', 'pball2', 'plasmab', 'empxpld',
                 'expb', 'roktxpd', 'expp', 'explodeg'):
        frames = props.pictures(master, f2pal, 'misc/' + name)
        art[name] = [im.crop(im.getbbox()) for im in frames if im.getbbox()]
    # Lazarus' lab uses a powered lift, distinct from the radio's hinged hatch.
    platform = props.picture(master, f2pal, 'elevator').resize((88, 49), Image.LANCZOS)
    console = props.picture(master, f2pal, 'comp3').resize((23, 36), Image.LANCZOS)
    beacons = [im.resize((12, 20), Image.LANCZOS) for im in props.pictures(master, f2pal, 'mblight1')]
    shield = props.pictures(master, f2pal, 'inven/tesla')[0]
    shield = shield.crop(shield.getbbox())

    def draw(key, width, group, groups, i, count):
        # The bottom 16 rows are below the tile center. Keep extra room above for smoke.
        out = Image.new('RGBA', (width, 128))
        t = i / max(1, count - 1)

        def put(im, x=0, y=22):
            left = round((width - im.width) / 2 + x)
            top = round(128 - gear.FLOOR - y - im.height / 2)
            if left < 0 or top < 0 or left + im.width > width or top + im.height > 128:
                raise ValueError((key, group, i, im.size, left, top))
            out.alpha_composite(im, (left, top))

        if key in SHOTS:
            name, bearing, size = SHOTS[key]
            angle = math.pi / 2 + math.tau * group / groups
            target = math.degrees(math.atan2(.5 * math.sin(angle), math.cos(angle)))
            src = art[name][0 if name == 'fthro' else i % len(art[name])]
            bolt = gear.scaled(src, (size + i % 3) / max(src.size))
            put(bolt.rotate(bearing - target, Image.BICUBIC, expand=True))
        elif key in BLASTS:
            name, size = BLASTS[key]
            frames = art[name]
            src = frames[round(t * (len(frames) - 1))]
            blast = gear.scaled(src, size / max(max(f.size) for f in frames))
            put(blast, y=max(20, blast.height / 2 - 9) + 10 * t)
        elif key in ('FireWall', 'Inferno'):
            # Offset three ignition sequences so the idle loop never dies down.
            scale = .32 + .68 * t if key == 'FireWall' and group == 0 else 1
            for j, x in enumerate((-16, 16, 0)):
                src = art['expb'][(i + 2 * j) % 4]
                h = (36 + 5 * ((i + j) % 3) + 16 * (x == 0)) * scale
                if key == 'Inferno':
                    h *= .66
                put(src.resize((round(29 * scale), round(h)), Image.LANCZOS), x, h / 2 - 4)
        elif key in ('FlashTop', 'FlashBottom'):
            # The engine draws one half behind the hero and one in front.
            radius = round(23 + 49 * math.sin(math.pi * t))
            src = arc(art['empxpld'][1 + i % 3], (2 * radius, radius))
            half = radius // 2
            if key == 'FlashTop':
                put(src.crop((0, 0, 2 * radius, half)), y=22 + half / 2)
            else:
                put(src.crop((0, half, 2 * radius, radius)), y=22 - (radius - half) / 2)
        elif key in ('Lightning', 'ThinLightning', 'ChargedBolt'):
            size = {'Lightning': 48, 'ThinLightning': 30, 'ChargedBolt': 20}[key]
            src = art['empxpld'][i % 4]
            put(arc(src, (size, size)).rotate(90 * (i % 4)))
        elif key == 'ManaShield':
            put(gear.scaled(shield, 19 / max(shield.size)), y=79)
        elif key == 'RedPortal':
            raised = 1 if group else t
            put(console, -30, 30)
            # The platform rises from a dark well. Both guide lamps flash together.
            put(ImageEnhance.Brightness(platform).enhance(.35 + .95 * raised), y=9 + raised * 4)
            for x in (-34, 34):
                put(beacons[(i // 4) % len(beacons)], x, 12 + raised * 8)
        elif key == 'AcidPuddle':
            size = round(52 * (1 - .8 * t)) if group else 50 + i % 3
            put(art['expp'][2 + i % 2].resize((size, size // 2), Image.LANCZOS), y=0)
        elif key == 'Krull' or key.removesuffix('Explosion') in COLORS:
            color = COLORS.get(key.removesuffix('Explosion'), '#ec8960')
            if key.endswith('Explosion'):
                src = art['expb']
                put(tint(src[round(t * (len(src) - 1))], color))
            else:
                src = art['plasmab'][0]
                put(tint(gear.scaled(src, (17 + i % 4) / src.width), color))
        else:
            raise ValueError('Unmapped effect ' + key)
        if not out.getchannel('A').point(lambda a: 255 if a >= 128 else 0).getbbox():
            raise ValueError(('Empty effect', key, group, i))
        return gear.canvas_of(out, cmap)

    # Keep the existing turret, shaft, scrap, drones, tracers and grenade slots.
    rows = csv.DictReader(c.read_tsv('missiles/missile_sprites.tsv').splitlines(), delimiter='\t')
    for row in rows:
        key = row['id']
        if not row['name'] or key in ('Arrow', 'Guardian', 'TownPortal', 'StoneCurseShatter',
                                      'Elemental', 'BoneSpirit', 'DoomSerpents'):
            continue
        groups = int(row['numFrames'])
        counts = list(map(int, row['frameLength'].split(',')))[:groups]
        gear.cl2(row['name'], [[draw(key, int(row['width']), d, groups, i, count)
                               for i in range(count)] for d, count in enumerate(counts)])


def required_assets():
    """Catch missing overrides before the engine silently falls back to Diablo."""
    from pathlib import Path
    with (Path(c.MOD) / 'txtdata/missiles/missile_sprites.tsv').open(encoding='utf-8') as table:
        for row in csv.DictReader(table, delimiter='\t'):
            if not row['name']:
                continue
            groups = int(row['numFrames'])
            for i in range(groups):
                suffix = str(i + 1) if groups > 1 else ''
                yield 'missiles/' + row['name'].lower() + suffix + '.cl2'

    bosses = {'ButcherGreeting', 'LeoricGreeting', 'LazarusGreeting', 'Warlord', 'DiabloGreeting'}
    for line in c.read_tsv('sound/effects.tsv').splitlines()[1:]:
        if line:
            sid, _, path = line.split('\t')
            if sid.startswith(('Cast', 'Spell')) or (not c.DEMO and sid in bosses):
                yield path.lower().replace('\\', '/')
