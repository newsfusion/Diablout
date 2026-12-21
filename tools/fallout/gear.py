"""Gear and skills, which replace Diablo's spells (engine: Source/fallout_gear.cpp).

Scrolls become grenades, chems and devices, spell books become Fallout's skill books, staffs lose their spells. Everything
keeps Diablo's mechanics (belt, hotkeys, count in the spell list); spell and missile ids are Diablo's, most of them unused
ones, so what monsters, traps and shrines cast stays untouched. Rules and numbers are engine constants."""
import os
import tempfile

import convert as c
import frm
from PIL import Image, ImageDraw

# Picture -> Fallout inventory art, drop type (ItemDropNames in items.cpp: the sounds and the length of the fall; what lies there is ground.py's).
CURSORS = {
    'frag': ('grenadeo', 'bombs1'), 'plasma': ('grenadep', 'runes1'), 'pulse': ('grenadeq', 'runes1'), 'holy': ('holygren', 'bombs1'),
    'molotov': ('mola', 'donkys1'), 'aidkit': ('1staid', 'halfps1'), 'disk': ('disk1', 'scroll'), 'card': ('shaftmap', 'scroll'),
    'sensor': ('motion', 'wholeps1'), 'stealth': ('stlthboy', 'wholeps1'), 'turret': ('turretplan', 'scroll'), 'motivator': ('robotplan', 'scroll'),
    'buffout': ('dxboost2', 'mooses1'), 'jet': ('jet', 'mooses1'), 'psycho': ('lastdrug', 'mooses1'), 'radx': ('drg_rad2', 'mooses1'),
    'beer': ('gamabeer', 'fbttledb'), 'rum': ('roenbeer', 'fbttledb'),
    'bookaid': ('frst_bk', 'fbook'), 'bookguns': ('g&a', 'fbook'), 'bookrepair': ('deans', 'fbook'), 'bookscout': ('scout', 'fbook'), 'bookscience': ('science', 'fbook'),
}
FIRST_CURSOR = 10  # Cursor graphic FALLOUT_10: the engine puts 10 and up on Hellfire's unused slots from ICURS 168 on (itemdat.cpp).
TURRET_ART = 'magunn'
# Quest items and modules that need another drop type than Diablo's: cursor graphic -> drop type.
OTHER_GROUND = {'ELIXIR_OF_STRENGTH': 'fbttleor', 'ELIXIR_OF_MAGIC': 'fbttleor', 'ELIXIR_OF_DEXTERITY': 'fbttleor', 'GOLDEN_ELIXIR': 'fbttledb', 'SPECTRAL_ELIXIR': 'fbttleby', 'ARENA_POTION': 'fbttledb'}
# Drop type -> the one whose sounds it makes, where Diablo's bottle, armor or mushroom became something else: memory modules, iguana,
# Healing Powder's pouch, oil can, blunt weapons, molotov, first aid kit, devices.
GROUND_SOUNDS = {'fbttleor': 'ring', 'fbttlewh': 'fmush', 'fbttledy': 'larmor', 'fbttlebl': 'shield', 'mace': 'axe', 'donkys1': 'fbttle',
                 'halfps1': 'armor2', 'wholeps1': 'ring'}

# Row of Diablo's itemdat.tsv -> name, picture, misc id (SCROLLT: the next click picks the target), spell id, monster level, caps, drop rate.
# SpellIDs say what it does (SPELLS); several are Diablo's unused ones. The rows keep their place, so saves stay readable.
FRAG = ('Frag Grenade', 'frag', 'SCROLLT', 'Fireball')
ROWS = {
    'Scroll of Healing': ('First Aid Kit', 'aidkit', 'SCROLL', 'Healing', 1, 100, 1),
    'Scroll of Lightning': ('Gamma Gulp Beer', 'beer', 'SCROLL', 'BloodRitual', 1, 40, 1),
    'Scroll of Identify': ('Data Disk', 'disk', 'SCROLL', 'Identify', 1, 100, 1),
    'Scroll of Resurrect': ('Data Disk', 'disk', 'SCROLL', 'Identify', 1, 100, 0),
    'Scroll of Fire Wall': ('Molotov Cocktail', 'molotov', 'SCROLLT', 'Inferno', 1, 15, 2),
    'Scroll of Inferno': ('Buffout', 'buffout', 'SCROLL', 'Rage', 3, 200, 1),
    'Scroll of Town Portal': ('Maintenance Shaft Map', 'card', 'SCROLL', 'TownPortal', 4, 150, 1),
    'Scroll of Flash': ('Pulse Grenade', 'pulse', 'SCROLLT', 'Flash', 8, 45, 2),
    'Scroll of Infravision': ('Motion Sensor', 'sensor', 'SCROLL', 'Infravision', 8, 800, 1),
    'Scroll of Phasing': ('Jet', 'jet', 'SCROLL', 'Phasing', 5, 200, 1),
    'Scroll of Mana Shield': ('Psycho', 'psycho', 'SCROLL', 'ManaShield', 6, 400, 1),
    'Scroll of Flame Wave': FRAG + (10, 20, 2),
    'Scroll of Fireball': FRAG + (1, 20, 2),
    'Scroll of Stone Curse': ('Rad-X', 'radx', 'SCROLL', 'DoomSerpents', 4, 300, 1),
    'Scroll of Chain Lightning': ('Plasma Grenade', 'plasma', 'SCROLLT', 'Elemental', 16, 60, 2),
    'Scroll of Guardian': ('Turret Blueprint', 'turret', 'SCROLLT', 'Guardian', 12, 1000, 1),
    'Scroll of Nova': ('Roentgen Rum', 'rum', 'SCROLL', 'Invisibility', 4, 90, 1),
    'Scroll of Golem': ('Robot Blueprint', 'motivator', 'SCROLLT', 'Golem', 14, 1000, 1),
    'Scroll of Teleport': ('Stealth Boy', 'stealth', 'SCROLL', 'Etherealize', 14, 1800, 1),
    'Scroll of Apocalypse': ('Holy Hand Grenade', 'holy', 'SCROLLT', 'Apocalypse', 22, 3000, 1),
}

# Spell id -> name in the lists, picture, sound, flags (Fire: the hero throws, Magic: he reaches down), missile.
SPELLS = {
    'Fireball': ('Frag Grenade', 'frag', 'Swing', 'Fire,Targeted', 'ChainBall'),
    'Elemental': ('Plasma Grenade', 'plasma', 'Swing', 'Fire,Targeted', 'BloodHit'),
    'Flash': ('Pulse Grenade', 'pulse', 'Swing', 'Fire,Targeted', 'BoneHit'),
    'Apocalypse': ('Holy Hand Grenade', 'holy', 'Swing', 'Fire,Targeted', 'MetalHit'),
    'Inferno': ('Molotov Cocktail', 'molotov', 'Swing', 'Fire,Targeted', 'FireOnly'),
    'Healing': ('First Aid Kit', 'aidkit', 'CastHealing', 'Magic,AllowedInTown', 'Healing'),
    'BloodRitual': ('Gamma Gulp Beer', 'beer', 'ItemPotion', 'Magic,AllowedInTown', 'BloodRitual'),
    'Invisibility': ('Roentgen Rum', 'rum', 'ItemPotion', 'Magic,AllowedInTown', 'Invisibility'),
    'Identify': ('Data Disk', 'disk', 'CastSkill', 'Magic,AllowedInTown', 'Identify'),
    'TownPortal': ('Open Maintenance Shaft', 'card', 'CastSkill', 'Magic,Targeted', 'TownPortal'),
    'Infravision': ('Motion Sensor', 'sensor', 'CastSkill', 'Magic', 'Infravision'),
    'Etherealize': ('Stealth Boy', 'stealth', 'CastSkill', 'Magic', 'Etherealize'),
    'Guardian': ('Turret Blueprint', 'turret', 'CastSkill', 'Magic,Targeted', 'Guardian'),
    'Golem': ('Robot Blueprint', 'motivator', 'CastSkill', 'Magic,Targeted', 'Golem'),
    'Rage': ('Buffout', 'buffout', 'CastHealing', 'Magic', 'Rage'),
    'Phasing': ('Jet', 'jet', 'CastHealing', 'Magic', 'Telekinesis'),
    'ManaShield': ('Psycho', 'psycho', 'CastHealing', 'Magic', 'ManaShield'),
    'DoomSerpents': ('Rad-X', 'radx', 'CastHealing', 'Magic,AllowedInTown', 'DoomSerpents'),
}
# Skills: spell id -> name, picture (the book's), sound, flags, missile, dungeon level of the book, Intelligence it asks for, caps, the book's name.
# Their book level must be 1 or more or the skill is lost on loading (loadsave.cpp), and one must be 1 or GetBookSpell never ends.
SKILLS = {
    'Lightning': ('First Aid', 'bookaid', 'CastHealing', 'Magic,AllowedInTown', 'HealOther', 1, 10, 500, 'First Aid Book'),
    'BoneSpirit': ('Small Guns', 'bookguns', 'CastSkill', 'Magic,AllowedInTown', 'TrapDisarm', 1, 10, 750, 'Guns and Bullets'),
    'ItemRepair': ('Repair', 'bookrepair', 'CastSkill', 'Magic,AllowedInTown', 'ItemRepair', 3, 15, 1000, 'Deans Electronics'),
    'TrapDisarm': ('Outdoorsman', 'bookscout', 'CastSkill', 'Magic', 'TrapDisarm', 4, 15, 1000, 'Scout Handbook'),
    'StaffRecharge': ('Science', 'bookscience', 'CastSkill', 'Magic,AllowedInTown', 'StaffRecharge', 6, 20, 2000, 'Big Book of Science'),
}
PASSIVE = {'BoneSpirit'}

# Missile id -> columns of misdat.tsv that change.
GRENADE = {'addFn': 'AddFalloutGrenade', 'processFn': 'ProcessFalloutGrenade', 'castSound': '', 'hitSound': '', 'graphic': 'BloodHit', 'flags': 'Physical', 'movementDistribution': ''}
USE = {'addFn': 'AddFalloutUse', 'processFn': '', 'castSound': '', 'hitSound': '', 'graphic': '', 'flags': 'Physical,Invisible', 'movementDistribution': ''}
MISSILES = {
    'ChainBall': GRENADE, 'BloodHit': GRENADE, 'BoneHit': GRENADE, 'MetalHit': GRENADE, 'FireOnly': dict(GRENADE, graphic='MetalHit', flags='Fire'),
    **{name: USE for name in ('Healing', 'BloodRitual', 'Invisibility', 'DoomSerpents', 'Etherealize', 'Infravision', 'Rage', 'Telekinesis', 'ManaShield', 'HealOther', 'StaffRecharge')},
    'Guardian': {'addFn': 'AddFalloutTurret', 'processFn': 'ProcessFalloutTurret', 'castSound': ''},
    'Golem': {'castSound': ''},
    'FireMan': {'addFn': 'AddFalloutTurretShot', 'processFn': 'ProcessFalloutTurretShot', 'graphic': 'Arrow', 'flags': 'Physical', 'movementDistribution': 'Blockable'},
}
# Missile graphic id -> file, width, overhang left of the tile, frame groups, ticks per frame, frames.
TURRET_GROUPS = 13  # Unfolding, then the gun at rest and firing in each of Fallout's six directions (engine: AddFalloutTurret).
GRAPHICS = {
    'BloodHit': ('fgrenade', 96, 16, 1, 1, 6), 'MetalHit': ('fmolotov', 96, 16, 1, 1, 6), 'BoneHit': ('fblast', 160, 48, 1, 1, 15),
    'Spurt': ('fblastg', 160, 48, 1, 2, 9), 'DoomSerpents': ('fpulse', 160, 48, 1, 2, 5), 'Etherealize': ('fholy', 96, 16, 1, 1, 15),
    'Guardian': ('guard', 96, 16, TURRET_GROUPS, 1, None),
}
# Blast picture -> Fallout art, enlargement over the three (holy: five) tiles the blast reaches.
BLASTS = {'fblast': ('misc/expb', 2.3, 9), 'fblastg': ('misc/expp', 2.3, 9), 'fpulse': ('misc/empxpld', 2.4, 5)}
FLYING = {'fgrenade': 'misc/grndtro', 'fmolotov': 'misc/molotov'}
BLAST_HEIGHT = 176
FLOOR = 16  # Rows from a frame's lowest to the middle of its tile.

SOUNDS = {'frag': 'who1xxx1', 'plasma': 'whp1xxx1', 'pulse': 'whq1xxx1', 'holy': 'whp1xxx1', 'molotov': 'flrtrap', 'turret': None, 'power': 'pwrswtch'}
HATCH_SOUND = 'sodoorsd'  # A metal door grinds open; the spell's portal sound in Diablo.
HATCH = 'trapdr'
HOLE = 'hole1'
HATCH_WIDTH = 74  # Pixels: a little more than a tile.
HATCH_FRAMES = 16

# Machines, which the pulse grenade harms and stuns: Fallout critters of monsters.TABLE. Not the hero's own robot ('golem').
MACHINES = ('mafeye', 'macybr', 'marobo', 'marobt')
# Unique staffs whose spell becomes another power (name -> power, two values), and the affixes that gave staffs charges.
UNIQUE_POWERS = {'Gleamsong': ('LIGHT', 4, 4), 'Thundercall': ('FASTATTACK', 2, 2), 'The Protector': ('ALLRES', 15, 15), "Naj's Puzzler": ('DAMP', 75, 75),
                 'Mindcry': ('GETHIT', 4, 4), 'Rod of Onan': ('FASTATTACK', 2, 2)}
SUFFIXES = {'magic': 'learning', 'sorcery': 'logic', 'wizardry': 'genius'}  # They raise Intelligence.
AFFIXES = {'Plentiful': ('Weighted', 'DAMP', 25, 40), 'Bountiful': ('Leaded', 'DAMP', 45, 60), "Angel's": ('Teaching', None, 0, 0), "Arch-Angel's": ('Scholarly', None, 0, 0)}


def cursor(name):
    return 'FALLOUT_%d' % (FIRST_CURSOR + list(CURSORS).index(name))


def patch_items(lines):
    """itemdat.tsv, before items.patch_itemdat: every scroll row becomes gear, staffs carry no spell."""
    cols = lines[0].rstrip('\r').split('\t')
    at = {name: i for i, name in enumerate(cols)}
    done = set()
    for i, line in enumerate(lines[1:], 1):
        end = '\r' if line.endswith('\r') else ''
        row = line.rstrip('\r').split('\t')
        if len(row) != len(cols):
            continue
        name = row[at['name']]
        if name in ROWS:
            title, picture, misc, spell, level, value, rate = ROWS[name]
            for key, v in (('name', title), ('cursorGraphic', cursor(picture)), ('miscId', misc), ('spell', spell), ('minMonsterLevel', level), ('value', value), ('minMagic', 0)):
                row[at[key]] = str(v)
            if row[at['id']] == '' or not rate:
                row[at['dropRate']] = str(rate)
            done.add(name)
        elif row[at['itemType']] == 'Staff' and row[at['miscId']] == 'STAFF':
            if row[at['spell']] not in ('', 'Null'):  # The category stays STAFF: uniques and Garbud's reward look for it.
                row[at['spell']], row[at['minMagic']] = 'Null', '0'
        lines[i] = '\t'.join(row) + end
    if done != set(ROWS):
        raise SystemExit('gear: not in itemdat.tsv: ' + ', '.join(sorted(set(ROWS) - done)))


def patch_rows(rel, changes, key='id', out=None):
    """Writes a table of Diablo's into the mod with some cells changed: {value of the key column: {column: value}}."""
    lines = c.read_tsv(rel).split('\n')
    cols = lines[0].rstrip('\r').split('\t')
    left = dict(changes)
    for i, line in enumerate(lines[1:], 1):
        end = '\r' if line.endswith('\r') else ''
        row = line.rstrip('\r').split('\t')
        row += [''] * (len(cols) - len(row)) if line.strip() else []
        if len(row) < len(cols) or row[cols.index(key)] not in left:
            continue
        for column, value in left.pop(row[cols.index(key)]).items():
            row[cols.index(column)] = str(value)
        lines[i] = '\t'.join(row) + end
    if left:
        raise SystemExit('gear: not in %s: %s' % (rel, ', '.join(left)))
    c.write('txtdata\\' + rel.replace('/', '\\'), '\n'.join(lines).encode('utf-8'))


def tables():
    free = {'manaCost': 0, 'minMana': 0, 'manaMultiplier': 0, 'staffLevel': -1}
    spells = {}
    for line in c.read_tsv('spells/spelldat.tsv').split('\n')[1:]:
        if line.strip():
            spells[line.split('\t')[0]] = {'bookLevel': -1, **free}  # Nobody learns or finds the others.
    for sid, (name, _, sound, flags, missile) in SPELLS.items():
        spells[sid].update(name=name, soundId=sound, flags=flags, missiles=missile, minIntelligence=0)
    for sid, (name, _, sound, flags, missile, level, intelligence, caps, _) in SKILLS.items():
        spells[sid].update(name=name, soundId=sound, flags=flags, missiles=missile, bookLevel=level, minIntelligence=intelligence, bookCost10=caps // 10)
    import skills
    skills.tables(spells)
    patch_rows('missiles/misdat.tsv', MISSILES)
    graphics = {}
    for gid, (name, width, left, groups, ticks, frames) in GRAPHICS.items():
        lengths = [frames] * groups if frames else turret_lengths()
        graphics[gid] = {'width': width, 'width2': left, 'name': name, 'numFrames': groups, 'flags': '', 'frameDelay': ','.join([str(ticks)] * 16),
                         'frameLength': ','.join(str(n) for n in (lengths + [0] * 16)[:16])}
    graphics['TownPortal'] = {'width': 128, 'width2': 32}  # hatch_frames
    patch_rows('missiles/missile_sprites.tsv', graphics)

    head = c.read_tsv('items/unique_itemdat.tsv').split('\n')[0].rstrip('\r').split('\t')
    uniques = {}
    for line in c.read_tsv('items/unique_itemdat.tsv').split('\n')[1:]:
        row = line.rstrip('\r').split('\t')
        if row[0] in UNIQUE_POWERS:
            at = row.index('SPELL')
            uniques[row[0]] = dict(zip(head[at:at + 3], UNIQUE_POWERS[row[0]]))
    if set(uniques) != set(UNIQUE_POWERS):
        raise SystemExit('gear: unique staffs changed')
    import items
    for old, name in items.QUEST_UNIQUES.items():
        uniques[old] = {head[0]: name}
    # Keep the neural interface from the base item instead of the helmet override.
    uniques['The Undead Crown']['cursorGraphic'] = ''
    uniques["Griswold's Edge"] = {head[0]: "Slug's Edge"}  # town.PEOPLE
    uniques['Thinking Cap'] = {head[0]: 'Thinking Band'}  # Caps are the money.
    patch_rows('items/unique_itemdat.tsv', uniques, head[0])
    # Keep unique item indices stable by replacing the six shield uniques in place.
    path = os.path.join(c.MOD, 'txtdata', 'items', 'unique_itemdat.tsv')
    with open(path, encoding='utf-8') as f:
        rows = f.read().rstrip('\r\n').splitlines()

    shield_bases = {'BUCKLER', 'SMALLSHIELD', 'LARGESHIELD', 'KITESHIELD', 'GOTHSHIELD'}
    base_column = head.index('uniqueBaseItem')
    shield_rows = [i for i, row in enumerate(rows[1:], 1) if row.split('\t')[base_column] in shield_bases]
    if len(shield_rows) != len(items.EXTRA_UNIQUES):
        raise SystemExit('gear: shield unique count does not match accessory replacements')
    for i, (title, art, ubase, min_lvl, price, powers) in zip(shield_rows, items.EXTRA_UNIQUES):
        fields = [title, items.extra_cursor(art), ubase, str(min_lvl), str(price)]
        for power, v1, v2 in powers:
            fields += [power, str(v1), str(v2)]
        rows[i] = '\t'.join(fields + [''] * (len(head) - len(fields)))

    for title, base, power, value in (('The Last Word', 'Vindicator Minigun', 'DAMP', 60),
                                      ('Red Shift', 'Gatling Laser', 'TOHIT', 35)):
        fields = [title, '', items.UNIQUE_GUNS[base], '28', '24000', power, str(value), str(value), 'INDESTRUCTIBLE']
        rows.append('\t'.join(fields + [''] * (len(head) - len(fields))))
    c.write('txtdata\\items\\unique_itemdat.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))
    head = c.read_tsv('items/item_suffixes.tsv').split('\n')[0].rstrip('\r').split('\t')
    patch_rows('items/item_suffixes.tsv', {old: {head[0]: name} for old, name in SUFFIXES.items()}, head[0])
    head = c.read_tsv('items/item_prefixes.tsv').split('\n')[0].rstrip('\r').split('\t')
    patch_rows('items/item_prefixes.tsv', {old: dict(zip(head[:4] if power else head[:1], (name, power, low, high))) for old, (name, power, low, high) in AFFIXES.items()}, head[0])

    def write(name, rows):
        c.write('txtdata\\fallout\\%s.tsv' % name, ('\n'.join(rows) + '\n').encode('utf-8'))
    import items
    armors = ['%s\tarmor2' % items.armor_cursor(n) for n in range(len(items.ARMORS))]  # Heavy armor's drop: sound and fall.
    import ammo
    armors += ['%s\tring' % items.ammo_cursor(n) for n in range(len(ammo.PACKS))]  # Ammo packs: the ring's drop sounds like Fallout's ammo.
    armors += ['%s\t%s' % (items.pouch_cursor(n), pouch[4]) for n, pouch in enumerate(ammo.POUCHES)]  # Pouches: leather or cartridges.
    armors += ['%s\t%s' % (items.extra_cursor(art), ground) for art, _, _, ground in items.EXTRA_CURSORS]
    write('gearcursors', ['graphic\tground'] + ['%s\t%s' % (cursor(k), ground) for k, (_, ground) in CURSORS.items()] + armors + ['%s\t%s' % v for v in OTHER_GROUND.items()])
    write('groundsounds', ['ground\tsounds like'] + ['%s\t%s' % v for v in GROUND_SOUNDS.items()])
    import monsters
    write('robots', ['monster'] + [suffix for suffix, v in monsters.TABLE.items() if v[0] in MACHINES and suffix != 'golem\\golem'])


def sounds(mpq, master):
    """More rows of the mod's effects.tsv (after rads.convert), named in txtdata/fallout/gearsounds.tsv, and the hatch in place of the portal's sound."""
    path = os.path.join(c.MOD, 'txtdata', 'sound', 'effects.tsv')
    with open(path, encoding='utf-8', newline='') as f:
        lines = f.read().rstrip('\n').split('\n')
    portal = next(line.split('\t')[2] for line in c.read_tsv('sound/effects.tsv').replace('\r', '').split('\n') if line.startswith('SpellPortal\t'))
    rows = ['name\teffect']
    with tempfile.TemporaryDirectory() as tmp:
        for name, effect in SOUNDS.items():
            effect = effect or turret_sound(master)
            if 'sound/sfx/%s.acm' % effect not in master.entries:
                raise SystemExit('gear: no sound ' + effect)
            rel = 'sfx\\fallout\\gear_%s.wav' % name
            c.write(rel, c.normalize(c.decode_acm(master, effect, tmp), 20000 if name in ('turret', 'power') else 30000))
            rows.append('%s\t%d' % (name, len(lines) - 1))
            lines.append('FalloutGear%s\tMisc\t%s' % (name.capitalize(), rel))
        c.write(portal, c.matched(c.decode_acm(master, HATCH_SOUND, tmp), c.sound_reference(mpq, portal), 1.5))
    c.write('txtdata\\sound\\effects.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))
    c.write('txtdata\\fallout\\gearsounds.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))


def turret_sound(master):
    """The sound code in the proto of Fallout's gun turret weapon."""
    import struct
    inv = [x.lower() for x in master.read('art/inven/inven.lst').decode('latin1').split()]
    for name in master.read('proto/items/items.lst').decode('latin1').split():
        data = master.read('proto/items/' + name.lower())
        fid = struct.unpack_from('>i', data, 0x34)[0]
        if struct.unpack_from('>I', data, 0x20)[0] == 3 and fid >= 0 and inv[fid & 0xffff] == 'gunturet.frm':
            effect = 'wa%s1xxx1' % chr(data[-1]).lower()
            if 'sound/sfx/%s.acm' % effect in master.entries:
                return effect
    return 'wal1xxx1'


# ---------------------------------------------------------------------------------------------------------------- art

def rgba(frame, f2pal):
    image = Image.new('RGBA', (frame.w, frame.h))
    image.putdata([(0, 0, 0, 0) if p == 0 else f2pal[p] + (255,) for p in frame.px])
    return image


def scaled(image, factor):
    size = max(1, round(image.width * factor)), max(1, round(image.height * factor))
    return image.resize(size, Image.LANCZOS)


def canvas_of(image, cmap):
    """A picture of the whole frame as a canvas; nearly black pixels become index 0, which light never changes."""
    out = c.Canvas(*image.size)
    cache = canvas_of.cache
    for i, (r, g, b, a) in enumerate(image.getdata()):
        if a >= 128:
            key = (r, g, b)
            if key not in cache:
                cache[key] = 0 if max(key) < 14 else cmap.nearest(key)
            out.px[i] = cache[key]
    return out


canvas_of.cache = {}


def placed(image, width, height, center):
    frame = Image.new('RGBA', (width, height))
    frame.paste(image, (round(center[0] - image.width / 2), round(center[1] - image.height / 2)), image)
    return frame


def cl2(rel, groups):
    """One file per frame group, as the engine names them; a single group has no number."""
    if len(groups) == 1:
        c.write('missiles\\%s.cl2' % rel, c.build_group([c.encode_cl2_frame(f) for f in groups[0]]))
        return
    for n, frames in enumerate(groups, 1):
        c.write('missiles\\%s%d.cl2' % (rel, n), c.build_group([c.encode_cl2_frame(f) for f in frames]))


def turret_critter(dat):
    return c.Critter(dat, TURRET_ART)


TURRET_REST, TURRET_FIRE = 'aa', 'lk'
TURRET_RISE = 10
TURRET_FIRE_FRAMES = 6


def turret_lengths():
    return [TURRET_RISE] + [1] * 6 + [TURRET_FIRE_FRAMES] * 6


def turret_groups(dat, cmap):
    """Group 0: the turret rises out of the floor. 1-6: at rest, 7-12: firing, in Fallout's directions."""
    critter = turret_critter(dat)

    def frames(code):
        dirs, _, shift = critter.load(code)
        return [[on_tile(f, x, y) for f, x, y in pts] for pts in c.placed(dirs, shift, False)]

    def on_tile(frame, x, y):
        canvas = c.Canvas(96, 96)
        canvas.blit(frame, 48 + x - frame.w // 2, 96 - FLOOR + 6 + y - frame.h, cmap.table)
        return canvas
    rest, fire = frames(TURRET_REST), frames(TURRET_FIRE)
    rise = []
    for i in range(TURRET_RISE):
        sunk = round((TURRET_RISE - 1 - i) / TURRET_RISE * 70)
        whole, canvas = rest[2][0], c.Canvas(96, 96)
        floor = 96 if not sunk else 96 - FLOOR + 6
        for y in range(floor - sunk):
            canvas.px[(y + sunk) * 96:(y + sunk + 1) * 96] = whole.px[y * 96:(y + 1) * 96]
        rise.append(canvas)
    picks = [i * len(fire[0]) // TURRET_FIRE_FRAMES for i in range(TURRET_FIRE_FRAMES)]
    return [rise] + [[rest[d][0]] for d in range(6)] + [[fire[d][i] for i in picks] for d in range(6)]


def steel(image):
    """Fallout's trapdoor is wooden; a maintenance hatch is steel."""
    out = image.copy()
    out.putdata([(round(min(255, v * 1.55 + 6)), round(min(255, v * 1.55 + 8)), round(min(255, v * 1.5 + 8)), a)
                 for r, g, b, a in image.getdata() for v in [(r * 3 + g * 5 + b) / 9]])
    return out


def closed_hatch(master, f2pal):
    """The town's end of the shaft while no shaft is open (townart.paint_ground)."""
    start = hatch_frames(master, f2pal)[0][0]
    middle = start.height - FLOOR
    return start.crop((0, middle - 32, start.width, middle + 32))


def sunk(hole):
    """The shaft falls off into the dark: black in its middle, its rim as it is."""
    out = hole.copy()
    cx, cy = hole.width / 2, hole.height / 2 + 2
    for y in range(hole.height):
        for x in range(hole.width):
            r, g, b, a = hole.getpixel((x, y))
            d = abs(x - cx) / (hole.width / 2) + abs(y - cy) / (hole.height / 2)  # 1 at the rim of the diamond.
            k = min(1, max(0, (d - .38) / .34))
            out.putpixel((x, y), (round(r * k), round(g * k), round(b * k), a))
    return out


def hatch_frames(master, f2pal):
    """16 frames of the hatch folding up from the shaft, then the open shaft with its hatch leaning behind."""
    import props
    import townart
    doors = [steel(i) for i in props.pictures(master, f2pal, 'scenery/' + HATCH)]
    hole = townart.scenery(master, f2pal, HOLE)
    factor = HATCH_WIDTH / hole.width
    hole = sunk(scaled(hole, factor))
    box = doors[0].getchannel('A').getbbox()
    doors = [scaled(d, factor * .82) for d in doors]
    ax, ay = (box[0] + box[2]) / 2 * factor * .82, (box[1] + box[3]) / 2 * factor * .82
    width, height = 128, 128  # The open hatch leans out past its tile.
    cx, cy = width / 2, height - FLOOR

    def frame(door, opened=True):
        out = placed(hole, width, height, (cx, cy)) if opened else Image.new('RGBA', (width, height))
        if door is not None:
            out.alpha_composite(shifted(doors[door], (cx - ax, cy - ay), width, height))
        return out
    start = []
    for i in range(HATCH_FRAMES):
        start.append(frame(min(len(doors) - 1, i * (len(doors) + 1) // HATCH_FRAMES)))
    return start, [frame(len(doors) - 1)] * HATCH_FRAMES


def shifted(image, at, width, height):
    out = Image.new('RGBA', (width, height))
    out.paste(image, (round(at[0]), round(at[1])), image)
    return out


def blast(master, f2pal, name):
    import props
    art, factor, count = BLASTS[name]
    images = props.pictures(master, f2pal, art)[:count]
    box = images[2].getchannel('A').getbbox()  # The frames drift as the smoke grows: the full fireball sits on the target.
    gid = next(g for g in GRAPHICS.values() if g[0] == name)
    center = ((box[0] + box[2]) / 2 * factor, box[3] * factor)
    return [shifted(scaled(i, factor), (gid[1] / 2 - center[0], BLAST_HEIGHT - 4 - center[1]), gid[1], BLAST_HEIGHT) for i in images]


PLANS = {'shaftmap': (205, 184, 124), 'turretplan': (145, 66, 26), 'robotplan': (32, 83, 129)}


def plan(master, f2pal, art):
    """Rolled Fallout stationery with a schematic legible even in a belt slot."""
    import ground
    paper = ground.source(None, master, None, f2pal, 'paper1').convert('L')
    grain = paper.crop((14, 8, 34, 36)).resize((40, 42))
    sheet = Image.new('RGB', grain.size)
    sheet.putdata([tuple(max(0, min(255, v + shade - 90)) for v in PLANS[art])
                   for shade in grain.getdata()])
    im = Image.new('RGBA', (56, 56))
    im.paste(sheet, (9, 7))
    draw = ImageDraw.Draw(im)
    for x, y in ((7, 2), (4, 44)):
        draw.rounded_rectangle((x, y, x + 44, y + 9), 4, '#885330', '#39241b', 2)
        draw.line((x + 4, y + 3, x + 40, y + 3), '#ffe3a2', 3)
        draw.ellipse((x, y, x + 7, y + 9), '#57321d', '#dbb074', 2)
    ink = '#292019' if art == 'shaftmap' else '#fff3ba'
    if art == 'shaftmap':
        draw.line([(16, 36), (26, 36), (26, 20), (37, 20)], ink, 4)
        draw.ellipse((12, 31, 21, 40), '#ac3116', ink, 2)
        for y in (14, 26):
            draw.line((32, y, 44, 40 - y), ink, 4)
    elif art == 'turretplan':
        draw.rectangle((15, 19, 30, 30), ink)
        draw.rectangle((30, 21, 44, 25), ink)
        draw.line((23, 30, 23, 37), ink, 5)
        draw.line((14, 38, 35, 38), ink, 4)
    else:
        draw.line((29, 14, 29, 21), ink, 3)
        draw.rounded_rectangle((15, 20, 42, 39), 5, ink)
        for x in (20, 32):
            draw.rectangle((x, 25, x + 5, 30), '#142239')
        draw.line((23, 35, 34, 35), '#142239', 2)
    colors = {rgb: min(range(1, 229), key=lambda i: sum((a - b) ** 2 for a, b in zip(rgb, f2pal[i])))
              for rgb in set(im.getdata()) if rgb[3]}
    return frm.Frame(*im.size, 0, 0, bytes(colors.get(px, 0) for px in im.getdata()))


def picture(master, dat, f2pal, name):
    art = CURSORS[name][0]
    if art in PLANS:
        return plan(master, f2pal, art)
    return frm.Frm(master.read('art/inven/%s.frm' % art)).dirs[0][0]


def cursor_frames(master, dat, f2pal, cmap):
    """Inventory pictures for objcurs2 from its first slot on (items.gun_cursors)."""
    return [c.encode_cel_frame(c.fit_frame(picture(master, dat, f2pal, name), f2pal, cmap, 28, 28)) for name in CURSORS]


# Fallout inventory art used by the learned skills. Keep consumable icons in a separate bank
# so e.g. a plasma explosion never looks like the frag grenade that shares its numeric id.
ABILITY_ART = {
    'Firebolt': 'flareon', 'Healing': 'pulsepst', 'Lightning': 'frst_bk', 'Flash': 'flare',
    'Identify': 'pipling', 'FireWall': 'flmfuel2', 'TownPortal': 'radio3', 'StoneCurse': 'psynull',
    'Infravision': 'motionon', 'Phasing': 'trans01', 'ManaShield': 'tesla', 'Fireball': 'grenadep',
    'Guardian': 'turret', 'ChainLightning': 'pulserif', 'FlameWave': 'iflameth', 'DoomSerpents': 'robotprt',
    'BloodRitual': 'stimx', 'Nova': 'grenadeq', 'Invisibility': 'stlthon', 'Inferno': 'flamethr',
    'Golem': 'motivatr', 'Rage': 'dxboost2', 'Teleport': 'switchbd', 'Apocalypse': 'ufogun',
    'Etherealize': 'cbtarmr2', 'ItemRepair': 'deans', 'StaffRecharge': 'science', 'TrapDisarm': 'scout',
    'Elemental': 'robtrock', 'ChargedBolt': 'catprod2', 'HolyBolt': 'geigon', 'Resurrect': 'carbatry',
    'Telekinesis': 'elecpic', 'HealOther': 'suprtool', 'BloodStar': 'plaspst2', 'BoneSpirit': 'g&a',
    'Mana': 'ccells', 'Magi': 'wrench', 'Jester': 'navcom',
    'LightningWall': 'dynamit', 'Immolation': 'minepart', 'Warp': 'plastion', 'Reflect': 'rubrboot',
}


def spell_icons(master, dat, f2pal, cmap, mpq):
    """Steel plates for consumables and learned skills in the quick list, HUD and Pip-Boy."""
    import panels
    import ui
    import d1gfx
    pal = d1gfx.load_pal(mpq.read('levels\\l1data\\l1_1.pal'))
    metal = panels.metal(panels.Art(master, f2pal), 160, 120, seed=3)
    q = panels.Quantizer(pal, panels.classes())
    ids = ['Null'] + [line.split('\t')[0] for line in c.read_tsv('spells/spelldat.tsv').split('\n')[1:] if line.strip()]
    ids += ['Mana', 'Magi', 'Jester', 'LightningWall', 'Immolation', 'Warp', 'Reflect']
    assert set(ids[1:]) == set(ABILITY_ART)
    gear = {sid: picture(master, dat, f2pal, v[1]) for sid, v in SPELLS.items()}
    abilities = {sid: turret_critter(dat).load(TURRET_REST)[0][2][0] if art == 'turret' else
                 frm.Frm(master.read('art/inven/%s.frm' % art)).dirs[0][0] for sid, art in ABILITY_ART.items()}
    for rel, (w, h) in (('ctrlpan\\spelicon.cel', (56, 56)), ('data\\spelli2.cel', (37, 38))):
        plate = panels.plate_button(metal, (w, h), True, (20, 20))
        frames = []
        for source in [bank.get(sid) for bank in (gear, abilities) for sid in ids]:
            canvas = ui.canvas(panels.frame_of(plate, ['any'] * (w * h), q))
            if source is not None:
                margin = w // 8
                item = c.fit_frame(source, f2pal, cmap, w - 2 * margin, h - 2 * margin)
                for i, v in enumerate(item.px):
                    if v is not None:
                        canvas.px[(i // item.w + margin) * w + i % item.w + margin] = v
            frames.append(c.encode_cel_frame(canvas))
        c.write(rel, c.build_group(frames))


def convert(mpq, master, dat, f2pal, cmap):
    """Pictures of gear and what it throws, builds and opens. Runs after items.convert."""
    import d1gfx
    import props
    for name, art in FLYING.items():
        images = props.pictures(master, f2pal, art)
        cl2(name, [[canvas_of(placed(scaled(i, 2.2 if name == 'fgrenade' else 1.4), 96, 64, (48, 64 - FLOOR)), cmap) for i in images]])
    # Dedicated slots keep these original effects separate from the reskinned spells.
    for slot, source in (('fblast', 'bigexp'), ('fholy', 'newexp')):
        c.write('missiles\\%s.cl2' % slot, mpq.read('missiles\\%s.cl2' % source))
    for name in ('fblastg', 'fpulse'):
        cl2(name, [[canvas_of(i, cmap) for i in blast(master, f2pal, name)]])
    cl2('guard', turret_groups(dat, cmap))
    cl2('portal', [[canvas_of(i, cmap) for i in group] for group in hatch_frames(master, f2pal)])
    # A stunned machine that is destroyed bursts and leaves scrap (Diablo's stone statue shatters; the last frame is its corpse).
    burst = blast(master, f2pal, 'fblast')
    frames = [canvas_of(i.crop((16, 0, 144, BLAST_HEIGHT)), cmap) for i in burst]
    scrap = c.fit_frame(frm.Frm(master.read('art/scenery/%s.frm' % SCRAP)).dirs[0][0], f2pal, cmap, 128, BLAST_HEIGHT, BLAST_HEIGHT - 6, 46)
    cl2('shatter1', [[frames[min(i, 8)] for i in range(11)] + [scrap]])
    spell_icons(master, dat, f2pal, cmap, mpq)
    import traps
    traps.convert(master, f2pal, cmap)
    import drones
    drones.convert(dat, master, f2pal, cmap)
    print('gear: pictures', len(CURSORS), 'gear rows', len(ROWS), 'skills', len(SKILLS))


SCRAP = 'junk1'
