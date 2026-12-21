"""Universal ammunition (plan 5.1, 5.2, 5.4, 5.6; engine: Source/fallout_ammo.cpp): one kind of rounds for every gun.

Each gun has a magazine (shots), a cost in rounds per shot and a reload pause, by its category; the reserve of rounds
lives with the hero. Packs of rounds lie with monster loot and in containers and are sold by Slug. Everything here is a
balance value the engine reads from txtdata/fallout/ammo.tsv and ammorules.tsv, so changing it needs no engine build.
The reload and out-of-ammo sounds are Fallout's own for each gun (sound code in its proto: wr<code>1xxx1, wo<code>1xxx1)."""
import os
import re
import struct
import tempfile

import convert as c

# Category -> magazine in shots, rounds per shot, reload pause in ms (plan 5.2, first balance round).
CATEGORIES = {
    'pistol': (12, 1, 800), 'revolver': (6, 1, 1000), 'rifle': (10, 2, 1200),
    'automatic': (24, 1, 1400), 'heavy': (30, 3, 1800), 'energy': (15, 2, 1200),
}
# Every gun by its item name (items.NAMES for Diablo's bow rows, items.GUNS) -> category. Unique guns use their base item's.
GUN_CATEGORY = {
    '10mm Pistol': 'pistol', 'Desert Eagle': 'pistol',
    'Zip Gun': 'revolver', '.44 Magnum': 'revolver',  # The zip gun is a single shot, the magnum a revolver.
    'Hunting Rifle': 'rifle', 'Scoped Hunting Rifle': 'rifle', 'Sniper Rifle': 'rifle', 'Gauss Rifle': 'rifle',
    'Sawed-Off Shotgun': 'rifle', 'Combat Shotgun': 'rifle',  # Shotguns cost two rounds a shot, like rifles.
    'Uzi': 'automatic', 'Assault Rifle': 'automatic', 'Tommy Gun': 'automatic',
    'Bozar': 'heavy',
    'Laser Pistol': 'energy', 'Plasma Pistol': 'energy', 'Laser Rifle': 'energy', 'Plasma Rifle': 'energy',
}
# Single guns that differ from their category: name -> (magazine, rounds per shot, reload ms).
OVERRIDES = {
    'Uzi': (30, 1, 900), 'Tommy Gun': (50, 1, 1100), 'Assault Rifle': (30, 1, 1000),
    'Bozar': (30, 2, 1200), 'Minigun': (120, 1, 1500), 'Avenger Minigun': (180, 1, 1600),
    'Vindicator Minigun': (200, 1, 1600), 'Gatling Laser': (100, 2, 1200),
    'Flamer': (60, 1, 1200), 'Improved Flamer': (90, 1, 1200), 'Rocket Launcher': (6, 10, 1400),
}
# Reserve capacity in rounds: the base, then plan 5.5's pouches and belts (Player::falloutAmmoTier, saved in falloutAmmo).
CAPACITY = (400, 700, 1000, 1500, 2000)
# Pouches and belts (plan 5.5, phase 8), appended to the item table after PACKS (append only): name, inventory art
# (items.inven; 'ammobelt' is composed there, Fallout has no belt), tier (index into CAPACITY), value in caps (also
# the price at Slug's: ammorules pouchPrices), drop type (the ground picture's fall and sounds). A pouch is never carried: picked
# up, bought or found in the backpack it raises the tier if it is better and is gone; a worse one stays where it lies.
POUCHES = (('Small Ammo Pouch', 'bag', 1, 250, 'larmor'), ('Ammo Belt', 'ammobelt', 2, 600, 'ring'),
           ('Large Ammo Pouch', 'bagc', 3, 1200, 'larmor'), ('Military Ammo Belt', '5mmap', 4, 2500, 'ring'))
# Chance per mille that a pouch lies with the loot (rare): a monster's death, a unique monster's, a chest or sarcophagus,
# a weapon rack. The tier follows the depth: the deepest tier whose first level (POUCH_LEVELS) is reached, one less in a
# third of the drops.
POUCH_DROPS = {'pouchMonster': 3, 'pouchUnique': 60, 'pouchContainer': 12, 'pouchRack': 25}
POUCH_LEVELS = (1, 5, 9, 13)
POUCH_SHOP = 40  # Percent: Slug lists the next tier above the hero's when his wares are rolled.
POUCH_WORSE = 'You already carry more ammo than that.'  # Ours, in the manner of Fallout's "You look healthy already."
START = 200  # A new hero, and a hero from a save before the ammunition.
LOW = 80  # The display warns at or below this many rounds in reserve.
# Packs, appended to the item table after items.ARMORS (append only: saves keep item indices): name, inventory art, rounds,
# price in caps, size in inventory cells. Bought packs go straight into the reserve, as do picked up ones.
PACKS = (('Small Ammo Pack', '10mmjhp', 40, 20, (2, 1)), ('Large Ammo Pack', '223fmj', 120, 50, (2, 2)))
# Chance in percent that a pack lies with the loot, (small, large), rolled separately: a monster's death, a unique
# monster's, a chest or sarcophagus when opened, a barrel broken (not an explosive one; a level has many), a weapon rack.
DROPS = {'monster': (16, 5), 'unique': (60, 40), 'container': (35, 12), 'barrel': (6, 1), 'rack': (40, 25)}
# Fallout's own words: (message file, id).
MESSAGES = {'outOfAmmo': ('combat.msg', 101), 'reserveFull': ('inventry.msg', 31), 'ammoLabel': ('inventry.msg', 17)}
RELOAD_PEAK = 22000  # Fallout's reload clacks peak near full scale; the shots are normalized to 30000.
EMPTY_PEAK = 18000


def gun_stats(name):
    if name in OVERRIDES:
        return OVERRIDES[name]
    if name not in GUN_CATEGORY:
        raise SystemExit('ammo: no category for the gun ' + name)
    return CATEGORIES[GUN_CATEGORY[name]]


def guns():
    """(item name, inventory art) of every gun: Diablo's bow rows under their mod names, then items.GUNS."""
    import items
    out = []
    lines = c.read_tsv('items/itemdat.tsv').replace('\r', '').split('\n')
    cols = lines[0].split('\t')
    for line in lines[1:]:
        row = line.split('\t')
        if len(row) != len(cols) or row[cols.index('itemType')] != 'Bow':
            continue
        name = items.NAMES.get(row[cols.index('name')], row[cols.index('name')])
        art = items.CURSOR_ART.get(row[cols.index('cursorGraphic')])
        if art and name not in [n for n, _ in out]:
            out.append((name, art))
    out += [(gun[0], gun[1]) for gun in items.GUNS if gun[0] not in [n for n, _ in out]]
    return out


def sound_codes(master, arts):
    """Inventory art -> the sound code in the proto of the Fallout weapon that wears it."""
    inv = [x.lower() for x in master.read('art/inven/inven.lst').decode('latin1').split()]
    codes = {}
    for name in master.read('proto/items/items.lst').decode('latin1').split():
        data = master.read('proto/items/' + name.lower())
        if struct.unpack_from('>I', data, 0x20)[0] != 3:  # Weapons only.
            continue
        fid = struct.unpack_from('>i', data, 0x34)[0]
        if fid >= 0:
            codes.setdefault(inv[fid & 0xffff].rsplit('.', 1)[0], chr(data[-1]).lower())
    missing = [art for art in arts if art not in codes]
    if missing:
        raise SystemExit('ammo: no weapon proto wears ' + ', '.join(missing))
    return {art: codes[art] for art in arts}


def convert(master):
    """Runs after the last module that appends to the mod's effects.tsv (shrines.convert): reload and empty sounds per
    sound code, the gun and pack table, the rules."""
    import items
    table = guns()
    codes = sound_codes(master, [art for _, art in table])
    path = os.path.join(c.MOD, 'txtdata', 'sound', 'effects.tsv')
    with open(path, encoding='utf-8', newline='') as f:
        lines = f.read().rstrip('\n').split('\n')
    rows = {}
    with tempfile.TemporaryDirectory() as tmp:
        for code in sorted(set(codes.values())):
            for kind, prefix, peak in (('reload', 'wr', RELOAD_PEAK), ('empty', 'wo', EMPTY_PEAK)):
                effect = '%s%s1xxx1' % (prefix, code)
                if 'sound/sfx/%s.acm' % effect not in master.entries:
                    raise SystemExit('ammo: no sound ' + effect)
                rel = 'sfx\\fallout\\%s_%s.wav' % (kind, code if code.isalnum() else 'x%02x' % ord(code))
                c.write(rel, c.normalize(c.decode_acm(master, effect, tmp), peak))
                rows[(kind, code)] = len(lines) - 1  # The engine indexes the rows after the header.
                lines.append('Fallout%s%s\tMisc\t%s' % (kind.capitalize(), code.upper() if code.isalnum() else '%02X' % ord(code), rel))
    c.write('txtdata\\sound\\effects.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))

    out = ['kind\tname\tcategory\tmagazine\tperShot\treloadMs\treloadSound\temptySound\trounds\ttier']
    for name, art in table:
        magazine, per, ms = gun_stats(name)
        category = GUN_CATEGORY.get(name, '') if name not in OVERRIDES else 'custom'
        out.append('gun\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t\t' % (name, category, magazine, per, ms, rows[('reload', codes[art])], rows[('empty', codes[art])]))
    for name, _, rounds, _, _ in PACKS:
        out.append('pack\t%s\t\t\t\t\t\t\t%d\t' % (name, rounds))
    for name, _, tier, _, _ in POUCHES:
        out.append('pouch\t%s\t\t\t\t\t\t\t%d\t%d' % (name, CAPACITY[tier], tier))
    unused = set(GUN_CATEGORY) - {name for name, _ in table}
    if unused:
        raise SystemExit('ammo: GUN_CATEGORY names no gun: ' + ', '.join(sorted(unused)))
    c.write('txtdata\\fallout\\ammo.tsv', ('\n'.join(out) + '\n').encode('utf-8'))

    texts = {}
    for key, (msg, number) in MESSAGES.items():
        found = dict(re.findall(r'\{(\d+)\}\{[^}]*\}\{([^}]*)\}', master.read('text/english/game/' + msg).decode('cp1252')))
        texts[key] = ' '.join(found[str(number)].split())
    rules = [('capacity', ','.join(map(str, CAPACITY))), ('start', START), ('low', LOW)]
    rules += [(kind, '%d,%d' % chances) for kind, chances in DROPS.items()]
    rules += list(texts.items())
    rules += [(key, value) for key, value in POUCH_DROPS.items()]
    rules += [('pouchLevels', ','.join(map(str, POUCH_LEVELS))), ('pouchShop', POUCH_SHOP), ('pouchPrices', ','.join(str(p[3]) for p in POUCHES)),
              ('pouchWorse', POUCH_WORSE)]
    c.write('txtdata\\fallout\\ammorules.tsv', ('\n'.join(['key\tvalue'] + ['%s\t%s' % row for row in rules]) + '\n').encode('utf-8'))
    assert all(1 <= tier < len(CAPACITY) for _, _, tier, _, _ in POUCHES) and len(POUCH_LEVELS) == len(POUCHES)
    print('ammo: %d guns (%s), %d packs, %d pouches, %d sounds' % (len(table), ', '.join('%s %s' % (name, codes[art]) for name, art in table), len(PACKS), len(POUCHES), len(rows)))
