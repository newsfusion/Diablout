"""Fallout names, inventory pictures and ground pictures for Diablo's items."""
import convert as c
import d1gfx
import frm
import level
import os
import struct

from PIL import Image, ImageDraw

# cursorGraphic -> Fallout art: art/inven, or a piece of other art (CUTS). Unique items have graphics of their own.
CURSOR_ART = {
    'POTION_OF_HEALING': 'stimx', 'POTION_OF_FULL_HEALING': 'stimpak', 'POTION_OF_MANA': 'bottle', 'POTION_OF_FULL_MANA': 'iv',
    'POTION_OF_REJUVENATION': 'healpwdr', 'POTION_OF_FULL_REJUVENATION': 'fedhypo', 'ELIXIR_OF_STRENGTH': 'chipred',
    'ELIXIR_OF_MAGIC': 'chipyel', 'ELIXIR_OF_DEXTERITY': 'chipgre', 'ELIXIR_OF_VITALITY': 'iguana', 'OIL': 'oilcan',
    'SCROLL_OF': 'disk1', 'BOOK_RED': 'frst_bk', 'BOOK_BLUE': 'beckbook', 'BOOK_GREY': 'deans',
    'GOLD_SMALL': 'caps', 'GOLD_MEDIUM': 'caps', 'GOLD_LARGE': 'caps',
    'DAGGER': 'switchbd', 'SHORT_SWORD': 'knife3', 'SABRE': 'vblade', 'SCIMITAR': 'shiv', 'FALCHION': 'jknife', 'BLADE': 'wknife',
    'LONG_SWORD': 'oknife', 'BROAD_SWORD': 'spear', 'BASTARD_SWORD': 'spear2', 'CLAYMORE': 'spear3', 'TWO_HANDED_SWORD': 'sledge', 'GREAT_SWORD': 'ssledge2',
    'GONNAGALS_DIRK': 'knife', 'WIZARDSPIKE': 'knife', 'BLACK_RAZOR': 'switchbd', 'THE_EXECUTIONERS_BLADE': 'jknife', 'GRYPHONS_CLAW': 'shiv', 'THE_GRIZZLY': 'sledge', 'THE_GRANDFATHER': 'ssledge2',
    'CLUB': 'club', 'MACE': 'crowbar', 'SPIKED_CLUB': 'slugger', 'MORNING_STAR': 'wrench', 'WAR_HAMMER': 'slugger', 'FLAIL': 'shovel1', 'MAUL': 'sledge',
    'SMALL_AXE': 'cutter', 'AXE': 'sledge', 'CLEAVER': 'sledge', 'LARGE_AXE': 'ssledge2', 'BROAD_AXE': 'sledge', 'BATTLE_AXE': 'ssledge2', 'GREAT_AXE': 'sledge',
    'STONECLEAVER': 'sledge', 'MESSERSCHMIDTS_REAVER': 'ssledge2',
    'SHORT_BOW': 'pistol', 'HUNTERS_BOW': 'hrifle', 'COMPOSITE_BOW': 'deagle2', 'SHORT_BATTLE_BOW': 'uzi', 'LONG_BATTLE_BOW': 'assrifl2', 'SHORT_WAR_BOW': 'tommygun', 'LONG_WAR_BOW': 'sniper',
    'THE_NEEDLER': 'needler', 'DEADLY_HUNTER': 'gaussptl', 'WINDFORCE': 'hkg11',
    'SHORT_STAFF': 'spear', 'LONG_STAFF': 'spear2', 'COMPOSITE_STAFF': 'spear3', 'WAR_STAFF': 'plntspik', 'THE_PROTECTOR': 'plntspik',
    'CAP': 'glasses', 'SKULL_CAP': 'sunglass', 'HELM': 'helmet', 'FULL_HELM': 'helmet2', 'CROWN': 'psynull', 'GREAT_HELM': 'helmet3',
    'HARLEQUIN_CREST': 'sunglass', 'THINKING_CAP': 'psynull', 'HELM_OF_SPIRITS': 'helmet', 'FOOLS_CREST': 'helmet', 'OVERLORDS_HELM': 'helmet2', 'VEIL_OF_STEEL': 'helmet3', 'THE_UNDEAD_CROWN': 'psynull', 'ROYAL_CIRCLET': 'psynull',
    'RING': 'band', 'EMPYREAN_BAND': 'band', 'RING_OF_TRUTH': 'band', 'RING_OF_REGHA': 'band', 'RING_OF_ENGAGEMENT': 'band', 'CONSTRICTING_RING': 'band', 'THE_BLEEDER': 'band', 'BRAMBLE': 'band',
    'AMULET': 'tag', 'OPTIC_AMULET': 'locket',
    'RAGS': 'spleathr', 'CAPE': 'spleathr', 'CLOAK': 'robeinv', 'ROBE': 'robeinv', 'QUILTED_ARMOR': 'ltharmor', 'LEATHER_ARMOR': 'maxinv', 'HARD_LEATHER_ARMOR': 'ltharmor', 'STUDDED_LEATHER_ARMOR': 'ltharmr2',
    'RING_MAIL': 'mtlarmor', 'CHAIN_MAIL': 'mtlarmor', 'SCALE_MAIL': 'tesla', 'SPLINT_MAIL': 'mtlarmr2', 'BREAST_PLATE': 'cbtarmor', 'FIELD_PLATE': 'cbtarmr2', 'GOTHIC_PLATE': 'comba2a', 'FULL_PLATE_MAIL': 'pwrarmor',
    'TORN_FLESH_OF_SOULS': 'spleathr', 'THE_RAINBOW_CLOAK': 'robeinv', 'ARKAINES_VALOR': 'mtlarmr2', 'NAJS_LIGHT_PLATE': 'cbtarmr2',
    'MAGIC_ROCK': 'rock4', 'BRAIN': 'brain2', 'FUNGAL_TOME': 'natr', 'MAP_OF_THE_STARS': 'raidmap', 'TAVERN_SIGN': 'barsign', 'STAFF_OF_LAZARUS': 'standard',
    'GOLDEN_ELIXIR': 'jetanti', 'SPECTRAL_ELIXIR': 'mutasyrm', 'ARENA_POTION': 'gutrot',
    'EAR_WARRIOR': 'ear1', 'EAR_ROGUE': 'ear1', 'EAR_SORCERER': 'ear1',
}
# Quest items Fallout 2 has nothing like keep Diablo's picture, also on the ground (ground.py).
DIABLO_ART = {'ANVIL_OF_FURY', 'BLACK_MUSHROOM', 'BLOOD_STONE'}
# Any other slot (the Diablo game uses none): a plain small box, no currency, no clothing.
FALLBACK_ART = 'dinner'
# Pieces of other art, as file and outline (None: all of it), for helmets and rings, which have no inventory art.
HELMET = ((0, 40), (3, 38), (4, 30), (10, 26), (17, 23), (24, 22), (32, 24), (39, 28), (44, 34), (46, 41), (45, 46), (40, 49), (38, 57), (33, 61), (22, 61), (16, 58), (12, 64), (5, 61), (2, 48))
T51HELM = ((15, 0), (38, 0), (48, 12), (51, 25), (53, 38), (50, 56), (20, 58), (14, 46), (11, 35), (6, 26), (9, 11))
CUTS = {
    'caps': ('inven/botlcaps', ((0, 42), (4, 35), (14, 33), (21, 34), (19, 28), (22, 22), (30, 20), (44, 21), (50, 26), (49, 33), (48, 39), (51, 43), (51, 50), (40, 50), (30, 47), (29, 54), (20, 58), (6, 57), (0, 50))),  # Without their bag: small, it reads as a hat.
    'helmet': ('inven/cbtarmor', ((0, 38), (3, 37), (3, 30), (8, 25), (15, 22), (22, 21), (30, 23), (37, 29), (41, 36), (41, 41), (36, 45), (35, 52), (32, 57), (23, 57), (14, 57), (10, 61), (6, 60), (2, 48))),
    'helmet2': ('inven/cbtarmr2', HELMET), 'helmet3': ('inven/comba2a', HELMET),  # Each lies in front of its armor.
    't51helm': ('inven/pwrarmor', T51HELM),
    'band': ('inven/brsnuck', ((8, 49), (9, 43), (13, 38), (19, 35), (25, 34), (31, 35), (36, 38), (40, 43), (41, 49), (39, 55), (35, 60), (30, 63), (24, 64), (18, 62), (12, 58), (9, 54))),  # A finger hole of the brass knuckles.
    'barsign': ('scenery/barsign', None), 'standard': ('scenery/staff', None),
}

QUEST_UNIQUES = {
    "The Butcher's Cleaver": "Creature's Sledge",
    'The Undead Crown': "Set's Neural Interface",
    'Empyrean Band': 'Meteorite Band',
    'Ring of Truth': "Water Merchant's Ring",
    'Harlequin Crest': "Cardsharp's Shades",
}

NAMES = {
    **QUEST_UNIQUES,
    'Tavern Sign': 'Bar Sign',
    'Staff of Lazarus': "Reverend Ward's Staff",
    'Magic Rock': 'Star Shard', 'Fungal Tome': 'Fungal Manual',
    'Golden Elixir': 'Gold Serum', 'Spectral Elixir': 'Catalyst Serum',
    "Griswold's Edge": "Slug's Edge",
    'Gold': 'Caps', 'Potion of Healing': 'Stimpak', 'Potion of Full Healing': 'Super Stimpak', 'Potion of Mana': 'Nuka-Cola',
    'Potion of Full Mana': 'RadAway', 'Potion of Rejuvenation': 'Healing Powder', 'Potion of Full Rejuvenation': 'Hypo',
    'Elixir of Strength': 'Red Memory Module', 'Elixir of Magic': 'Yellow Memory Module', 'Elixir of Dexterity': 'Green Memory Module', 'Elixir of Vitality': 'Iguana-on-a-Stick',
    'Short Bow': '10mm Pistol', 'Long Bow': 'Hunting Rifle', "Hunter's Bow": 'Scoped Hunting Rifle', 'Composite Bow': 'Desert Eagle', 'Short Battle Bow': 'Uzi',
    'Long Battle Bow': 'Assault Rifle', 'Short War Bow': 'Tommy Gun', 'Long War Bow': 'Sniper Rifle',
    'Dagger': 'Switchblade', 'Short Sword': 'Combat Knife', 'Sabre': 'Ripper', 'Scimitar': 'Shiv', 'Falchion': 'Jack Knife', 'Blade': 'Wakizashi',
    'Sword': 'Knife', 'Long Sword': 'Sharp Knife', 'Broad Sword': 'Spear', 'Bastard Sword': 'Sharpened Spear', 'Claymore': 'Long Spear', 'Two-Handed Sword': 'Sledge', 'Great Sword': 'Super Sledge',
    'Club': 'Club', 'Mace': 'Crowbar', 'Spiked Club': 'Wooden Bat', 'Morning Star': 'Wrench', 'War Hammer': 'Slugger', 'Flail': 'Shovel', 'Maul': 'Sledgehammer',
    'Small Axe': 'Bolt Cutter', 'Axe': 'Steel Sledge', 'Cleaver': 'Heavy Sledge', 'Large Axe': 'Spiked Sledge', 'Broad Axe': 'Rock Sledge', 'Battle Axe': 'War Sledge', 'Great Axe': 'Mega Sledge',
    'Short Staff of Mana': 'Pipe Spear of Decontamination',
    'Short Staff': 'Pipe Spear', 'Quarter Staff': 'Pipe Staff', 'Long Staff': 'Long Pike', 'Composite Staff': 'Composite Pike', 'War Staff': 'War Pike',
    'Cap': 'Glasses', 'Skull Cap': 'Mirrored Shades', 'Helm': 'Combat Helmet', 'Full Helm': 'Combat Helmet Mk II', 'Crown': 'Neural Interface', 'Great Helm': 'Brotherhood Helmet',  # Nothing called "Cap": Caps are the money.
    'Rags': 'Rags', 'Cape': 'Poncho', 'Cloak': 'Duster', 'Robe': 'Robe', 'Quilted Armor': 'Padded Vest', 'Leather Armor': 'Leather Jacket', 'Hard Leather Armor': 'Leather Armor', 'Studded Leather Armor': 'Studded Leather',
    'Ring Mail': 'Metal Mesh', 'Chain Mail': 'Metal Armor', 'Scale Mail': 'Tesla Plate', 'Splint Mail': 'Heavy Metal Armor', 'Breast Plate': 'Combat Vest', 'Field Plate': 'Combat Armor', 'Plate Mail': 'Combat Armor Mk II', 'Gothic Plate': 'Brotherhood Armor', 'Full Plate Mail': 'Power Armor',
    'Ring': 'Ring', 'Amulet': 'Dog Tags',
}
DAMAGE = {'SHORT_BOW': (5, 12)}
# Appended to Diablo's item table: name, inventory art, inventory height, monster level, durability, damage, strength, dexterity, value. Bows to the engine.
# Append only: saves store these by index past Diablo's own items, so reordering turns saved guns into others.
# Gun cursors start at 229. Keep the gear namespace independent.
GUNS = (('Zip Gun', 'zipgun', 56, 1, 20, 2, 5, 0, 0, 50), ('.44 Magnum', 'magnum', 56, 4, 30, 5, 11, 15, 25, 500),
        ('Sawed-Off Shotgun', 'soshotgn', 84, 1, 35, 7, 13, 20, 20, 700), ('Laser Pistol', 'mlaspist', 56, 10, 40, 7, 15, 20, 35, 1200),
        ('Combat Shotgun', 'hkcaws', 84, 9, 50, 9, 18, 35, 32, 1800), ('Plasma Pistol', 'plaspst2', 56, 15, 45, 10, 20, 30, 45, 2400),
        ('Laser Rifle', 'lrifle', 84, 18, 55, 12, 24, 45, 50, 3200), ('Plasma Rifle', 'plasma', 84, 21, 60, 14, 28, 60, 55, 4500),
        ('Gauss Rifle', 'm72gauss', 84, 26, 65, 18, 36, 75, 60, 8000), ('Bozar', 'bozar', 84, 21, 70, 20, 40, 70, 45, 6000),
        ('Flamer', 'flamethr', 84, 12, 60, 9, 17, 40, 25, 2000),
        ('Minigun', 'minigun', 84, 16, 90, 8, 15, 55, 35, 3500),
        ('Rocket Launcher', 'rlaunch', 84, 16, 60, 45, 80, 55, 30, 4000),
        ('Improved Flamer', 'iflameth', 84, 21, 80, 16, 26, 60, 35, 5500),
        ('Avenger Minigun', 'aminigun', 84, 24, 100, 12, 20, 70, 40, 7500),
        ('Gatling Laser', 'minilazr', 84, 25, 100, 15, 22, 75, 45, 9000),
        ('Vindicator Minigun', 'vminigun', 84, 28, 120, 17, 25, 85, 50, 12000))  # Dexterity stays within the hero's maximum of 60.
assert len(GUNS) <= 17
# Body armor appended after GUNS (append only, as GUNS): name, inventory art (also the look, looks.py), monster level, durability,
# armor class, strength, value. Its pictures take the cursor graphics after gear.py's (armor_cursor).
ARMORS = (('Advanced Power Armor', 'parmor2', 26, 100, 65, 80, 100, 12000),)  # Above Power Armor (Full Plate Mail: 60-75, 90).
# Extra Fallout items replacing shields in the loot pool: headgear, badges/amulets, wrist/implant rings, iconic close-quarters melee,
# plus dedicated cursor art for Fallout unique accessories. Cursor slots follow ammo.POUCHES inside objcurs2 before FIRST_GUN_CURSOR.
EXTRA_CURSORS = (
    # Headgear (2x2).
    ('pipmed', 56, 56, 'helmut'), ('t51helm', 56, 56, 'helmut'),
    # Amulets / badges / fobs (1x1).
    ('talisman', 28, 28, 'ring'), ('sbadge', 28, 28, 'ring'), ('ranger1', 28, 28, 'ring'),
    ('rbadge', 28, 28, 'ring'), ('tankrfob', 28, 28, 'ring'),
    ('annalock', 28, 28, 'ring'), ('vicwatrf', 28, 28, 'ring'), ('bbadge', 28, 28, 'ring'), ('voicemod', 28, 28, 'ring'),
    # Rings / wrist / implants / charms (1x1).
    ('dice2', 28, 28, 'ring'), ('goldwatc', 28, 28, 'ring'), ('watch3', 28, 28, 'ring'), ('chipblu', 28, 28, 'ring'),
    ('mag8ball', 28, 28, 'ring'), ('exchip', 28, 28, 'ring'),
    # Close-quarters Fallout weapons (one-handed, fit Slot 1 or Slot 2).
    ('brsnuck', 28, 28, 'mace'), ('cprod3', 28, 84, 'mace'), ('gaunt', 56, 56, 'mace'), ('mpwrfist', 56, 56, 'mace'),
)
# Appended to itemdat.tsv after extra_guns (append only).
# (name, shortName, art, class, equipType, itemType, uniqueBaseItem, minMLvl, dur, minDam, maxDam, minAC, maxAC, minStr, miscId, value)
EXTRA_ITEMS = (
    ('Tactical Med-Visor', 'Visor', 'pipmed', 'Armor', 'Helm', 'Helm', 'HELM', 14, 40, 0, 0, 7, 11, 20, 'NONE', 280),
    ('T-51b Power Helmet', 'Helmet', 't51helm', 'Armor', 'Helm', 'Helm', 'GREATHELM', 22, 70, 0, 0, 14, 19, 60, 'NONE', 650),
    ('Tribal Talisman', 'Talisman', 'talisman', 'Misc', 'Amulet', 'Amulet', 'AMULET', 2, 0, 0, 0, 0, 0, 0, 'AMULET', 600),
    ("Sheriff's Badge", 'Badge', 'sbadge', 'Misc', 'Amulet', 'Amulet', 'AMULET', 7, 0, 0, 0, 0, 0, 0, 'AMULET', 1100),
    ('Ranger Pin', 'Pin', 'ranger1', 'Misc', 'Amulet', 'Amulet', 'AMULET', 12, 0, 0, 0, 0, 0, 0, 'AMULET', 1500),
    ('Rad Medallion', 'Medallion', 'rbadge', 'Misc', 'Amulet', 'Amulet', 'AMULET', 17, 0, 0, 0, 0, 0, 0, 'AMULET', 2000),
    ('Tanker Fob', 'Fob', 'tankrfob', 'Misc', 'Amulet', 'Amulet', 'AMULET', 21, 0, 0, 0, 0, 0, 0, 'AMULET', 2600),
    ('Lucky Dice', 'Dice', 'dice2', 'Misc', 'Ring', 'Ring', 'RING', 3, 0, 0, 0, 0, 0, 0, 'RING', 700),
    ('Gold Watch', 'Watch', 'goldwatc', 'Misc', 'Ring', 'Ring', 'RING', 8, 0, 0, 0, 0, 0, 0, 'RING', 1200),
    ('Wrist Chrono', 'Chrono', 'watch3', 'Misc', 'Ring', 'Ring', 'RING', 14, 0, 0, 0, 0, 0, 0, 'RING', 1800),
    ('Memory Implant', 'Implant', 'chipblu', 'Misc', 'Ring', 'Ring', 'RING', 19, 0, 0, 0, 0, 0, 0, 'RING', 2500),
    ('Brass Knuckles', 'Knuckles', 'brsnuck', 'Weapon', 'One-handed', 'Mace', 'NONE', 2, 30, 3, 7, 0, 0, 0, 'NONE', 120),
    ('Cattle Prod', 'Prod', 'cprod3', 'Weapon', 'One-handed', 'Mace', 'NONE', 9, 45, 7, 15, 0, 0, 25, 'NONE', 650),
    ('Power Fist', 'Fist', 'gaunt', 'Weapon', 'One-handed', 'Mace', 'NONE', 15, 65, 12, 22, 0, 0, 45, 'NONE', 1800),
    ('Mega Power Fist', 'Fist', 'mpwrfist', 'Weapon', 'One-handed', 'Mace', 'NONE', 22, 85, 18, 32, 0, 0, 65, 'NONE', 4200),
)
# Six defensive/atmospheric Fallout unique accessories replacing the six shield uniques in place.
# (name, art, uniqueBaseItem, minLevel, value, ((power, v1, v2), ...))
EXTRA_UNIQUES = (
    ("Anna's Gold Locket", 'annalock', 'AMULET', 2, 3200, (('SETAC', 10, 10), ('ALLRES', 15, 15), ('LIFE', 10, 10), ('LIGHT', 1, 1))),
    ('Magic 8-Ball', 'mag8ball', 'RING', 4, 4800, (('ATTRIBS', 5, 5), ('TOHIT', 20, 20), ('LIFE', 15, 15))),
    ('Vault 13 Canteen', 'vicwatrf', 'AMULET', 6, 9500, (('SETAC', 15, 15), ('VIT', 15, 15), ('GETHIT', 2, 2), ('FIRERES', 20, 20))),
    ('Voice Module', 'voicemod', 'AMULET', 10, 14500, (('SETAC', 15, 15), ('MAG', 10, 10), ('LIGHTRES', 30, 30), ('SPLLVLADD', 1, 1))),
    ('Brotherhood Emblem', 'bbadge', 'AMULET', 14, 24000, (('SETAC', 25, 25), ('STR', 5, 5), ('ALLRES', 25, 25), ('FASTRECOVER', 2, 2))),
    ('Subdermal Armor', 'exchip', 'RING', 18, 38000, (('SETAC', 35, 35), ('GETHIT', 3, 3), ('ALLRES', 20, 20), ('VIT', 10, 10))),
)
FIRST_GUN_CURSOR = 229  # ICURS values past the engine's own table; ItemCAnimTbl continues with bows there.
FIRST_EXTRA_CURSOR = 168  # objcurs2 holds this ICURS value and up; its slots before FIRST_GUN_CURSOR are Hellfire's, unused here.


def armor_cursor(n):
    """Cursor graphic name of ARMORS[n]: the next FALLOUT_ number after gear.py's."""
    import gear
    return 'FALLOUT_%d' % (gear.FIRST_CURSOR + len(gear.CURSORS) + n)


def armor_cursor_value(n):
    """ICURS value of ARMORS[n] (engine FalloutCursorGraphic: FALLOUT_10 and up start at FIRST_EXTRA_CURSOR)."""
    import gear
    value = FIRST_EXTRA_CURSOR + len(gear.CURSORS) + n
    assert value < FIRST_GUN_CURSOR, 'no free cursor slot before the guns'
    return value


def ammo_cursor(n):
    """Cursor graphic name of ammo.PACKS[n]: the next FALLOUT_ numbers after ARMORS'."""
    import gear
    return 'FALLOUT_%d' % (gear.FIRST_CURSOR + len(gear.CURSORS) + len(ARMORS) + n)


def ammo_cursor_value(n):
    """ICURS value of ammo.PACKS[n]."""
    import gear
    value = FIRST_EXTRA_CURSOR + len(gear.CURSORS) + len(ARMORS) + n
    assert value < FIRST_GUN_CURSOR, 'no free cursor slot before the guns'
    return value
def pouch_cursor(n):
    """Cursor graphic name of ammo.POUCHES[n]: the next FALLOUT_ numbers after the packs'."""
    import ammo
    import gear
    return 'FALLOUT_%d' % (gear.FIRST_CURSOR + len(gear.CURSORS) + len(ARMORS) + len(ammo.PACKS) + n)


def pouch_cursor_value(n):
    """ICURS value of ammo.POUCHES[n]."""
    import ammo
    import gear
    value = FIRST_EXTRA_CURSOR + len(gear.CURSORS) + len(ARMORS) + len(ammo.PACKS) + n
    assert value < FIRST_GUN_CURSOR, 'no free cursor slot before the guns'
    return value


def extra_cursor(art):
    """Cursor graphic name of EXTRA_CURSORS entry `art`."""
    import ammo
    import gear
    n = next(i for i, entry in enumerate(EXTRA_CURSORS) if entry[0] == art)
    return 'FALLOUT_%d' % (gear.FIRST_CURSOR + len(gear.CURSORS) + len(ARMORS) + len(ammo.PACKS) + len(ammo.POUCHES) + n)


def extra_cursor_value(art):
    """ICURS value of EXTRA_CURSORS entry `art`."""
    import ammo
    import gear
    n = next(i for i, entry in enumerate(EXTRA_CURSORS) if entry[0] == art)
    value = FIRST_EXTRA_CURSOR + len(gear.CURSORS) + len(ARMORS) + len(ammo.PACKS) + len(ammo.POUCHES) + n
    assert value < FIRST_GUN_CURSOR, 'no free cursor slot before the guns'
    return value


OBJECTS = {'barrel': 'barrel3', 'barrelex': 'barrel6'}  # barrel6 has the radiation mark. Chests are in props.py: they open.
OBJECT_STEP = 5  # Median step on the palette ramps. Each light level moves a color one step down its ramp, past the end is black, so these must start high.
RUBBLE_HEIGHT = 0.3
# Diablo's barrel sits at ramp step 12 (light makes it brown, not black). Lifting Fallout's rusty drums to OBJECT_STEP
# made them pale khaki with pink specks: they stay darker, a little brighter than Diablo's so they read in dim light.
BARREL_STEP = 9
BARREL_RAMPS = (208, 160, 176)  # Brown, rust red, blue gray metal: nearest over all stable colors turned the rust olive, gray made it a tin can.
EXPLOSION = 'misc/expa'  # Fallout's explosion over the exploding drum, unlit like Diablo's fire; its first, tiny frame is skipped.
EXPLOSION_LIFT = 8  # Its center sits this many pixels above the drum's middle.


def icurs_values():
    values = {}
    path = os.path.join(c.ROOT, 'src', 'Source', 'tables', 'itemdat.h')
    for line in open(path, newline=''):
        line = line.strip()
        if line.startswith('ICURS_') and '=' in line:
            name, _, rest = line.partition('=')
            number = rest.strip().rstrip(',').split()[0].rstrip(',')
            if number.isdigit():
                values[name[len('ICURS_'):].strip()] = int(number)
    return values


UNIQUE_GUNS = {'Vindicator Minigun': 'FO_VINDICATOR', 'Gatling Laser': 'FO_GATLING'}
BASE_AUTOMATICS = (('Uzi', 'uzi'), ('Assault Rifle', 'assrifl2'), ('Tommy Gun', 'tommygun'))


def patch_itemdat(lines):
    cols = lines[0].rstrip('\r').split('\t')
    name, short, graphic = cols.index('name'), cols.index('shortName'), cols.index('cursorGraphic')
    lo, hi = cols.index('minDamage'), cols.index('maxDamage')
    for i, line in enumerate(lines):
        end = '\r' if line.endswith('\r') else ''
        row = line.rstrip('\r').split('\t')
        if len(row) != len(cols) or i == 0:
            continue
        if row[cols.index('itemType')] == 'Shield':
            row[cols.index('dropRate')] = '0'
            row[cols.index('uniqueBaseItem')] = 'NONE'
        if row[name] == 'Potion of Healing':
            # Both the pinned shop item and the ordinary drop.
            row[cols.index('value')] = '40'
        if row[name] in NAMES:
            row[name] = NAMES[row[name]]
            if row[short]:
                row[short] = row[name].removesuffix(' Mk II').split()[-1]
        elif row[name].startswith('Scroll of'):
            row[name] = 'Holodisk' + row[name][len('Scroll'):]
        elif row[name].startswith('Book of'):
            row[name] = 'Skill Book'  # fallout_gear.cpp names it after its skill.
        if row[graphic] in DAMAGE:
            row[lo], row[hi] = (str(v) for v in DAMAGE[row[graphic]])
        automatic = {'Uzi': (4, 20, 22), 'Assault Rifle': (9, 30, 32), 'Tommy Gun': (8, 30, 30)}
        if row[name] in automatic:
            for field, value in zip(('minMonsterLevel', 'minStrength', 'minDexterity'), automatic[row[name]]):
                row[cols.index(field)] = str(value)
        lines[i] = '\t'.join(row) + end
    tail = lines.pop() if not lines[-1].strip() else None
    end = '\r' if lines[-1].endswith('\r') else ''
    # The first ten guns preceded armor, ammo and pouches in older saves.
    # Append new models after those existing item IDs. Cursor order stays independent.
    extra_guns = []
    for n, (title, _, _, level_, durability, low, high, strength, dexterity, price) in enumerate(GUNS):
        values = {name: title, short: title.split()[-1], graphic: 'FALLOUT_GUN_%d' % n, lo: str(low), hi: str(high)}
        values.update({cols.index(k): v for k, v in (('id', ''), ('dropRate', '2'), ('class', 'Weapon'), ('equipType', 'Two-handed'), ('itemType', 'Bow'), ('uniqueBaseItem', UNIQUE_GUNS.get(title, 'NONE')),
                       ('minMonsterLevel', str(level_)), ('durability', str(durability)), ('minStrength', str(strength)), ('minDexterity', str(dexterity)),
                       ('miscId', 'NONE'), ('spell', 'Null'), ('usable', 'false'), ('value', str(price)))})
        (lines if n < 10 else extra_guns).append('\t'.join(values.get(k, '0' if cols[k] in ('minArmor', 'maxArmor', 'minMagic') else '') for k in range(len(cols))) + end)
    for n, (title, _, level_, durability, low, high, strength, price) in enumerate(ARMORS):
        values = {name: title, short: title.split()[-1], graphic: armor_cursor(n)}
        values.update({cols.index(k): v for k, v in (('id', ''), ('dropRate', '1'), ('class', 'Armor'), ('equipType', 'Armor'), ('itemType', 'HeavyArmor'), ('uniqueBaseItem', 'NONE'),
                       ('minMonsterLevel', str(level_)), ('durability', str(durability)), ('minArmor', str(low)), ('maxArmor', str(high)), ('minStrength', str(strength)),
                       ('miscId', 'NONE'), ('spell', 'Null'), ('usable', 'false'), ('value', str(price)))})
        lines.append('\t'.join(values.get(k, '0' if cols[k] in ('minDamage', 'maxDamage', 'minMagic', 'minDexterity') else '') for k in range(len(cols))) + end)
    import ammo  # Ammunition packs after the armor (append only as well). No drop rate: the engine adds them to loot itself.
    for n, (title, _, _, price, _) in enumerate(ammo.PACKS):
        values = {name: title, short: 'Ammo', graphic: ammo_cursor(n)}
        values.update({cols.index(k): v for k, v in (('id', ''), ('dropRate', '0'), ('class', 'Misc'), ('equipType', 'Unequippable'), ('itemType', 'Misc'), ('uniqueBaseItem', 'NONE'),
                       ('minMonsterLevel', '1'), ('durability', '0'), ('miscId', 'NONE'), ('spell', 'Null'), ('usable', 'false'), ('value', str(price)))})
        lines.append('\t'.join(values.get(k, '0' if cols[k] in ('minDamage', 'maxDamage', 'minArmor', 'maxArmor', 'minStrength', 'minMagic', 'minDexterity') else '') for k in range(len(cols))) + end)
    for n, (title, _, _, price, _) in enumerate(ammo.POUCHES):  # Pouches after the packs; never carried, no drop rate either.
        values = {name: title, short: 'Pouch', graphic: pouch_cursor(n)}
        values.update({cols.index(k): v for k, v in (('id', ''), ('dropRate', '0'), ('class', 'Misc'), ('equipType', 'Unequippable'), ('itemType', 'Misc'), ('uniqueBaseItem', 'NONE'),
                       ('minMonsterLevel', '1'), ('durability', '0'), ('miscId', 'NONE'), ('spell', 'Null'), ('usable', 'false'), ('value', str(price)))})
        lines.append('\t'.join(values.get(k, '0' if cols[k] in ('minDamage', 'maxDamage', 'minArmor', 'maxArmor', 'minStrength', 'minMagic', 'minDexterity') else '') for k in range(len(cols))) + end)
    lines.extend(extra_guns)
    for title, short_name, art, cls, equip, itype, ubase, level_, dur, low, high, min_ac, max_ac, strength, misc, price in EXTRA_ITEMS:
        values = {name: title, short: short_name, graphic: extra_cursor(art), lo: str(low), hi: str(high)}
        values.update({cols.index(k): v for k, v in (('id', ''), ('dropRate', '1'), ('class', cls), ('equipType', equip), ('itemType', itype),
                       ('uniqueBaseItem', ubase), ('minMonsterLevel', str(level_)), ('durability', str(dur)), ('minArmor', str(min_ac)),
                       ('maxArmor', str(max_ac)), ('minStrength', str(strength)), ('minMagic', '0'), ('minDexterity', '0'),
                       ('miscId', misc), ('spell', 'Null'), ('usable', 'false'), ('value', str(price)))})
        lines.append('\t'.join(values.get(k, '') for k in range(len(cols))) + end)
    if tail is not None:
        lines.append(tail)


def gun_protos(master):
    """Per gun of GUNS, from the Fallout proto whose inventory picture it uses: animation code (5 pistol, 7 rifle, 8 big gun),
    damage type (0 normal, 1 laser, 3 plasma) and sound code (the shot is sound/sfx/wa<code>1xxx1.acm)."""
    inv = [x.lower() for x in master.read('art/inven/inven.lst').decode('latin1').split()]
    protos = {}
    for name in master.read('proto/items/items.lst').decode('latin1').split():
        data = master.read('proto/items/' + name.lower())
        if struct.unpack_from('>I', data, 0x20)[0] != 3:  # Weapons only.
            continue
        fid = struct.unpack_from('>i', data, 0x34)[0]
        if fid >= 0:
            protos.setdefault(inv[fid & 0xffff].rsplit('.', 1)[0], data)
    out = []
    for gun in GUNS + BASE_AUTOMATICS:
        data = protos[gun[1]]
        anim, damage = struct.unpack_from('>I', data, 0x39)[0], struct.unpack_from('>I', data, 0x45)[0]
        out.append({'base': gun in BASE_AUTOMATICS, 'name': gun[0], 'anim': anim, 'damage': damage, 'sound': chr(data[-1])})
    return out


def ammo_belt(master):
    """Fallout has no ammo belt: a leather strap (from the duffle bag `bagc`) hanging in a curve, cartridges of Fallout's
    loose bullets (`bullet.frm`) in its loops, pointing outward. Palette indices of Fallout's art throughout."""
    import math

    def image(path):
        fr = frm.Frm(master.read('art/%s.frm' % path)).dirs[0][0]
        im = Image.new('L', (fr.w, fr.h))
        im.putdata(list(fr.px))
        return im
    leather, bullets = image('inven/bagc'), image('inven/bullet')
    cartridge = bullets.crop((62, 0, 77, 56))
    cartridge = cartridge.crop(cartridge.point(lambda v: 255 if v else 0).getbbox())
    cartridge = cartridge.resize((max(3, round(cartridge.width * 14 / cartridge.height)), 14), Image.NEAREST)
    w, h = 66, 50
    out = Image.new('L', (w, h))
    cx, cy, rx, ry = 33, 8, 26, 24
    lp, op = leather.load(), out.load()
    curve = [(cx + rx * math.cos(math.radians(t)), cy + ry * math.sin(math.radians(t))) for t in range(10, 171, 2)]
    for y in range(h):
        for x in range(w):
            d, k = min((math.hypot(x - px, y - py), k) for k, (px, py) in enumerate(curve))
            if d <= 4.2:
                u, v = (k * 2) % 30, round(d + 4)
                value = lp[18 + u, 30 + v]
                op[x, y] = value or lp[30, 34]
    for t in range(22, 160, 15):
        a = math.radians(t)
        x, y = cx + rx * math.cos(a), cy + ry * math.sin(a)
        turned = cartridge.rotate(90 - t, Image.NEAREST, expand=True)  # Tip away from the curve's center.
        at = (round(x + 6 * math.cos(a) - turned.width / 2), round(y + 6 * math.sin(a) - turned.height / 2))
        out.paste(turned, at, turned.point(lambda v: 255 if v else 0))
    box = out.point(lambda v: 255 if v else 0).getbbox()
    out = out.crop(box)
    return frm.Frame(out.width, out.height, 0, 0, bytes(out.getdata()))


COMPOSED = {'ammobelt': ammo_belt}


def inven(master, name):
    if name in COMPOSED:
        return COMPOSED[name](master)
    path, outline = CUTS.get(name, ('inven/' + name, None))
    picture = frm.Frm(master.read('art/%s.frm' % path)).dirs[0][0]
    return cut(picture, outline) if name in CUTS else picture


def cut(picture, outline):
    """The part of a picture inside an outline, without its empty margins, at twice the size: scenery is drawn smaller than
    inventory art, and `convert.fit_frame` only ever shrinks."""
    mask = Image.new('1', (picture.w, picture.h), outline is None)
    if outline:
        ImageDraw.Draw(mask).polygon(outline, fill=1)
    inside = [(i % picture.w, i // picture.w) for i, kept in enumerate(mask.getdata()) if kept and picture.px[i]]
    x0, y0 = min(x for x, _ in inside), min(y for _, y in inside)
    w, h = max(x for x, _ in inside) - x0 + 1, max(y for _, y in inside) - y0 + 1
    px = bytearray(4 * w * h)
    for x, y in inside:
        for k in range(4):
            px[(2 * (y - y0) + k // 2) * 2 * w + 2 * (x - x0) + k % 2] = picture.px[y * picture.w + x]
    return frm.Frame(2 * w, 2 * h, 0, 0, bytes(px))


NO_TURN = {'ltharmor', 'ltharmr2', 'maxinv'}  # Armors are read by their outline; turned, they lie on their side.


def upright(picture, w, h):
    """Fallout's long weapons lie flat, Diablo's inventory slots for them are tall: turned, they fill the slot."""
    if h < w * 1.3 or picture.w < picture.h * 1.3:
        return picture
    px = bytearray(picture.w * picture.h)
    for y in range(picture.h):
        for x in range(picture.w):
            px[x * picture.h + picture.h - 1 - y] = picture.px[y * picture.w + x]
    return frm.Frame(picture.h, picture.w, picture.oy, picture.ox, bytes(px))


def gun_cursors(master, dat, f2pal, cmap):
    """objcurs2 with one picture per new gun. The slots before them are Hellfire's cursors, which the Diablo game never shows:
    the first ones hold gear.py's items, then ARMORS."""
    import gear
    blank = c.encode_cel_frame(c.Canvas(28, 28))
    frames, widths = [blank] * (FIRST_GUN_CURSOR - FIRST_EXTRA_CURSOR), [28] * (FIRST_GUN_CURSOR - FIRST_EXTRA_CURSOR)
    pictures = gear.cursor_frames(master, dat, f2pal, cmap)
    assert len(pictures) <= len(frames)
    frames[:len(pictures)] = pictures
    for n, armor in enumerate(ARMORS):  # Body armor is 2x3 cells: the picture's size gives the engine the item's size.
        frames[armor_cursor_value(n) - FIRST_EXTRA_CURSOR] = c.encode_cel_frame(c.fit_frame(upright(inven(master, armor[1]), 56, 84), f2pal, cmap, 56, 84))
        widths[armor_cursor_value(n) - FIRST_EXTRA_CURSOR] = 56
    import ammo
    for n, (_, art, _, _, (w, h)) in enumerate(ammo.PACKS):  # The picture's size gives the engine the pack's size in cells.
        frames[ammo_cursor_value(n) - FIRST_EXTRA_CURSOR] = c.encode_cel_frame(c.fit_frame(inven(master, art), f2pal, cmap, 28 * w, 28 * h))
        widths[ammo_cursor_value(n) - FIRST_EXTRA_CURSOR] = 28 * w
    for n, (_, art, _, _, _) in enumerate(ammo.POUCHES):  # 2 x 2 cells.
        frames[pouch_cursor_value(n) - FIRST_EXTRA_CURSOR] = c.encode_cel_frame(c.fit_frame(inven(master, art), f2pal, cmap, 56, 56))
        widths[pouch_cursor_value(n) - FIRST_EXTRA_CURSOR] = 56
    for art, w, h, _ in EXTRA_CURSORS:
        picture = inven(master, art)
        if w != h:
            picture = upright(picture, w, h)
        frames[extra_cursor_value(art) - FIRST_EXTRA_CURSOR] = c.encode_cel_frame(c.fit_frame(picture, f2pal, cmap, w, h))
        widths[extra_cursor_value(art) - FIRST_EXTRA_CURSOR] = w
    for gun in GUNS:
        height = gun[2]
        frames.append(c.encode_cel_frame(c.fit_frame(upright(inven(master, gun[1]), 56, height), f2pal, cmap, 56, height)))
        widths.append(56)
    c.write('data\\inv\\objcurs2.cel', c.build_group(frames))
    c.write('data\\inv\\objcurs2-widths.txt', ('\n'.join(map(str, widths)) + '\n').encode())


def unpinked(value):
    """Bright steps of the red ramps are pink, so lifted rust and wood moves to the tan ramp."""
    return 192 | value & 15 if value & 0xF0 in (160, 224) else value


def lit(canvas, steps):
    canvas.px = [None if v is None else unpinked(level.lifted(v, steps)) for v in canvas.px]
    return c.encode_cel_frame(canvas)


def lift_for(canvas, step=OBJECT_STEP):
    """Ramp steps that bring this picture's median color to `step`."""
    values = sorted(v & 15 for v in canvas.px if v and v >= 160)
    return max(0, values[len(values) // 2] - step) if values else 0


def explosion(master, f2pal, cmap, width, height, center):
    """Fallout's explosion frames as {pixel: palette index} in a Diablo frame. The frames are aligned: one offset puts
    the first one's fireball on `center` (each frame centered on its own would shift the fire as the smoke grows)."""
    import props
    images = props.pictures(master, f2pal, EXPLOSION)[1:]
    box = images[0].getchannel('A').getbbox()
    x0, y0 = center[0] - (box[0] + box[2]) // 2, center[1] - (box[1] + box[3]) // 2
    out = []
    for image in images:
        data = image.load()
        frame = {}
        for y in range(image.height):
            for x in range(image.width):
                r, g, b, a = data[x, y]
                if a and 0 <= x0 + x < width and 0 <= y0 + y < height:
                    frame[(y0 + y) * width + x0 + x] = cmap.nearest((r, g, b))
        out.append(frame)
    return out


def collapsed(picture, height):
    """The picture squashed to a fraction of its height, its top torn off unevenly: a container breaking apart."""
    w, h = picture.w, max(1, round(picture.h * height))
    tear = (1 - height) * picture.h // 3
    px = bytearray(w * h)
    for y in range(h):
        row = y * picture.h // h
        for x in range(w):
            if y >= tear * ((x * 7) % 5) / 4:
                px[y * w + x] = picture.px[row * picture.w + x]
    return frm.Frame(w, h, picture.ox, picture.oy, bytes(px))


def convert(mpq, master, dat, f2pal, cmap):
    curs = c.unreserved_sprite(mpq.read('data\\inv\\objcurs.cel'), False)  # For DIABLO_ART.
    path = os.path.join(c.ROOT, 'src', 'assets', 'data', 'inv', 'objcurs-widths.txt')
    with open(path) as f:
        widths = [int(x) for x in f.read().split()]
    frames = c.split_cel(curs)
    decoded = d1gfx.decode_sprite(curs, False, widths)[0]
    replaced = {}
    for name, value in icurs_values().items():
        replaced[value + 11] = None if name in DIABLO_ART else CURSOR_ART.get(name, FALLBACK_ART)
    done = 0
    for index in range(11, len(frames)):  # The first frames are the hand cursors.
        art = replaced.get(index, FALLBACK_ART)
        w, h = widths[index], decoded[index][1]
        if art:
            frames[index] = c.encode_cel_frame(c.fit_frame(inven(master, art) if art in NO_TURN else upright(inven(master, art), w, h), f2pal, cmap, w, h))
            done += 1
    import ui
    frames[0] = c.encode_cel_frame(ui.pointer(master, f2pal, cmap, widths[0], decoded[0][1]))
    c.write('data\\inv\\objcurs.cel', c.build_group(frames))
    gun_cursors(master, dat, f2pal, cmap)
    print('item pictures:', done)
    for name, art in OBJECTS.items():
        rel = 'objects\\%s.cel' % name
        original = d1gfx.decode_sprite(mpq.read(rel), False, 96)[0]
        w, h, _, mask = original[0]
        bottom = max(y for y in range(h) if any(mask[y * w:(y + 1) * w])) + 1
        picture = frm.Frm(master.read('art/scenery/%s.frm' % art)).dirs[0][0]
        import props
        painter = props.Painter(cmap, [i for i in range(128, 256) if i & 0xF0 not in BARREL_RAMPS])
        drum = type('Drum', (), {'nearest': staticmethod(painter.color)})  # Fallout's dark foot shadow becomes Diablo's black.
        last = len(original) - 1  # Barrels break: the picture squashes into rubble.
        shots = [collapsed(picture, 1 - (1 - RUBBLE_HEIGHT) * i / last) if i else picture for i in range(len(original))]
        whole = c.fit_frame(picture, f2pal, drum, 96, h, bottom)
        steps = lift_for(whole, BARREL_STEP)
        canvases = [c.fit_frame(shot, f2pal, drum, 96, h, bottom) for shot in shots]
        for canvas in canvases:
            canvas.px = [None if v is None else level.lifted(v, steps) for v in canvas.px]  # Not unpinked: dark rust stays rust.
        if name == 'barrelex':
            drawn = [i for i, v in enumerate(whole.px) if v is not None]
            center = (96 // 2, (min(drawn) // 96 + max(drawn) // 96) // 2 - EXPLOSION_LIFT)
            fire = explosion(master, f2pal, cmap, 96, h, center)
            burning = canvases[1:-1]  # The animation stops on the last frame: rubble, no smoke frozen over it.
            for i, canvas in enumerate(burning):
                for k, v in fire[min(len(fire) - 1, i * len(fire) // len(burning))].items():
                    canvas.px[k] = v
        c.write(rel, c.build_group([c.encode_cel_frame(canvas) for canvas in canvases]))
