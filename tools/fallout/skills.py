"""Learned abilities. The stable key is the spell channel plus its ID.
A scroll on the same numeric slot still uses gear.SPELLS, including its own sound and flags.
Order is the six Pip-Boy pages. Each row has name, cooldown seconds, first book depth,
initial Intelligence, targeting (self, target or town), picture family and short help.
"""
ABILITIES = {
    'BoneSpirit': ('Small Guns', 0, 1, 10, 'self', 'guns', 'Gun accuracy'),
    'Lightning': ('First Aid', 12, 1, 10, 'town', 'aid', 'Restore life'),
    'ItemRepair': ('Repair', 3, 3, 15, 'town', 'repair', 'Repair equipment'),
    'StaffRecharge': ('Science', 10, 6, 20, 'town', 'science', 'Inspect equipment'),
    'TrapDisarm': ('Outdoorsman', 3, 4, 15, 'self', 'scout', 'Disarm and resist rads'),
    'Identify': ('Pip-Boy Scan', 8, 3, 15, 'town', 'science', 'Identify an item'),
    'TownPortal': ('Return Radio', 20, 2, 12, 'target', 'repair', 'Open a shaft to town'),

    'Firebolt': ('Fire Pulse', 3, 1, 10, 'target', 'guns', 'Launch a firebolt'),
    'Healing': ('Electric Pulse', 4, 2, 12, 'target', 'science', 'Arc through enemies'),
    'Flash': ('Flash Pulse', 6, 3, 16, 'self', 'science', 'Burst around you'),
    'FireWall': ('Fire Barrier', 8, 4, 18, 'target', 'guns', 'Ignite a line'),
    'StoneCurse': ('Stasis Field', 10, 5, 23, 'target', 'science', 'Immobilize an enemy'),
    'Infravision': ('Thermal Vision', 15, 2, 12, 'self', 'scout', 'See in the dark'),
    'Phasing': ('Short Jump', 6, 4, 18, 'self', 'science', 'Jump to a nearby tile'),

    'ManaShield': ('Force Field', 20, 6, 24, 'self', 'science', 'Absorb incoming hits'),
    'Fireball': ('Plasma Blast', 8, 6, 22, 'target', 'guns', 'Plasma area damage'),
    'Guardian': ('Auto Turret', 20, 6, 26, 'target', 'repair', 'Deploy a turret'),
    'ChainLightning': ('Chain Discharge', 10, 7, 28, 'target', 'science', 'Arc to nearby foes'),
    'FlameWave': ('Fire Wave', 10, 7, 26, 'target', 'guns', 'Sweep an area'),
    'DoomSerpents': ('Microbots', 15, 8, 30, 'self', 'repair', 'Seek nearby targets'),
    'BloodRitual': ('Emergency Stim', 12, 4, 18, 'town', 'aid', 'Emergency treatment'),

    'Nova': ('EMP Pulse', 10, 8, 25, 'target', 'science', 'Disable machines'),
    'Invisibility': ('Stealth Boy', 30, 8, 30, 'self', 'scout', 'Hide from enemies'),
    'Inferno': ('Flame Burst', 4, 3, 14, 'target', 'guns', 'Short flame stream'),
    'Golem': ('Robot Sentry', 25, 9, 32, 'target', 'repair', 'Deploy a robot'),
    'Rage': ('Combat Stim', 30, 7, 24, 'self', 'aid', 'Boost physical stats'),
    'Teleport': ('Teleporter', 8, 10, 36, 'target', 'science', 'Jump to target'),
    'Apocalypse': ('Energy Surge', 30, 12, 46, 'self', 'science', 'Area energy burst'),

    'Etherealize': ('Guard Field', 25, 10, 36, 'self', 'science', 'Temporary protection'),
    'Mana': ('Cell Recharge', 25, 7, 28, 'town', 'repair', 'Reduce recovery times'),
    'Magi': ('Disarm Trap', 3, 2, 12, 'self', 'scout', 'Select a trap'),
    'Elemental': ('Attack Drone', 10, 8, 30, 'target', 'repair', 'Launch a drone'),
    'ChargedBolt': ('Scatter Arc', 4, 3, 16, 'target', 'guns', 'Spread electric bolts'),
    'HolyBolt': ('Radiation Pulse', 4, 4, 18, 'target', 'science', 'Radiation shot'),
    'Resurrect': ('Robot Reboot', 15, 10, 34, 'target', 'repair', 'Rebuild a lost robot'),

    'Telekinesis': ('Remote Access', 4, 5, 20, 'self', 'science', 'Operate at a distance'),
    'HealOther': ('Robot Service', 12, 8, 28, 'self', 'repair', 'Restore robot health'),
    'BloodStar': ('Energy Bolt', 3, 5, 20, 'target', 'guns', 'Focused energy shot'),
    'Jester': ('Homing Shot', 8, 9, 32, 'target', 'guns', 'Track an enemy'),
    'LightningWall': ('Blast Trap', 8, 2, 10, 'target', 'repair', 'Blast nearby enemies'),
    'Immolation': ('Shock Trap', 8, 4, 16, 'target', 'science', 'Shock and slow enemies'),
    'Warp': ('Fire Trap', 8, 6, 22, 'target', 'scout', 'Burn ground for 3s'),
}

# Damage per pulse, bonus per effective rank, radius in tiles, interval, slow ticks.
TRAP_RULES = [(15, 5, 2, 0, 0), (12, 4, 1, 0, 40), (3, 1, 1, 10, 0)]


def tables(spells):
    import convert as c
    import gear
    rows = ['spell\tbook\tcursor\tpassive\tname\tseconds\ttarget\thelp']
    extra = ('Mana', 'Magi', 'Jester', 'LightningWall', 'Immolation', 'Warp')
    rules = ['base\tbonus\tradius\tinterval\tslow'] + ['\t'.join(map(str, row)) for row in TRAP_RULES]
    c.write('txtdata\\fallout\\traprules.tsv', ('\n'.join(rules) + '\n').encode())
    if set(ABILITIES) != set(spells).union(extra):
        raise ValueError('Missing or unknown Fallout skill')
    for sid, (name, seconds, depth, intelligence, mode, family, hint) in ABILITIES.items():
        legacy = gear.SKILLS.get(sid)
        book = legacy[8] if legacy else name + (' Guide' if family == 'aid' else ' Manual')
        price = legacy[7] if legacy else 250 * (depth + 1)
        rows.append('\t'.join(map(str, (sid, book, gear.cursor('book' + family),
                                      int(sid in gear.PASSIVE), name, seconds, mode, hint))))
        row = spells.setdefault(sid, {})
        row.update(bookLevel=depth, minIntelligence=intelligence, bookCost10=price // 10)
        if sid not in gear.SPELLS and not legacy:
            flags = 'Magic' + {'self': '', 'target': ',Targeted', 'town': ',AllowedInTown'}[mode]
            sound = {'aid': 'CastHealing', 'guns': 'CastFire', 'science': 'CastLightning'}.get(family, 'CastSkill')
            row.update(name=name, flags=flags, soundId=sound)
    # Innate only, outside the six pages of learnable skills.
    rows.append('Reflect\tKick\t%s\t0\tKick\t2\ttarget\tKick a nearby foe. May knock it down.' % gear.cursor('bookguns'))
    c.write('txtdata\\fallout\\skills.tsv', ('\n'.join(rows) + '\n').encode())
    lines = c.read_tsv('spells/spelldat.tsv').splitlines()
    cols = lines[0].split('\t')
    for sid in extra:
        lines.append(sid + '\t\tCastSkill\t0\t0\t0\tMagic\t1\t-1\t0\t\t0\t0\t0\t0')
    for i, line in enumerate(lines[1:], 1):
        row = line.split('\t')
        for col, value in spells[row[0]].items():
            row[cols.index(col)] = str(value)
        lines[i] = '\t'.join(row)
    lines.append('Reflect\tKick\tCastSkill\t0\t0\t0\tMagic,Targeted\t-1\t-1\t0\t\t0\t0\t0\t0')
    c.write('txtdata\\spells\\spelldat.tsv', ('\n'.join(lines) + '\n').encode())
    gear.patch_rows('classes/warrior/attributes.tsv', {'maxMag': {'Value': 100}, 'maxDex': {'Value': 100}}, 'Attribute')
