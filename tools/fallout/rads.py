"""Radiation, which replaces Diablo's mana (engine: Source/fallout_rads.cpp): what is radioactive and how strongly, the
Geiger counter's clicks and Fallout's radiation messages. The rules themselves (1000 rads, RadAway, resistance) are engine constants."""
import os
import re
import tempfile

import convert as c

# Monster picture (monsters.TABLE) or 'barrel' -> rads per melee hit, rads per second in range, range in tiles.
# The hero can take 1000. For the barrel: standing next to the explosion, standing within range of it (once).
SOURCES = {
    'barrel': (200, 100, 2),
    'zombie\\zombie': (12, 0, 0),       # Feral ghouls.
    'skelaxe\\sklax': (10, 0, 0),       # Ghouls.
    'skelbow\\sklbw': (10, 0, 0),       # Their gunners shoot lead: only their touch irradiates.
    'unrav\\unrav': (20, 0, 0),         # Vault ghouls.
    'skelsd\\sklsr': (25, 10, 2),       # Glowing Ones radiate.
    'sking\\sking': (50, 20, 3),        # Set, the Ghoul King.
    'fat\\fat': (25, 0, 0),             # Floaters and centaurs.
    'mega\\mega': (20, 0, 0),           # The Enclave's mutants.
}
GEIGER = 'geiger'
GEIGER_PEAK = 16000
# Radiation level -> message id in Fallout's misc.msg, or our own text. 0: a large dose at once, 1001: death by radiation.
# The stages 300, 600 and 900 are the engine's (WeakHealingRads, BadAimRads, LessLifeRads); EFFECTS says what they do.
EFFECTS = {300: 'Stimpaks heal less.', 600: 'Your aim suffers.', 900: 'Your maximum life is reduced.'}
MESSAGES = {0: 1007, 300: 1000, 600: 1001, 900: 1002, 1000: 'Your body cannot take any more radiation. You are dying.', 1001: 1006}
# Radiation resistance of body armor in percent, by its name in items.NAMES or items.ARMORS. Fallout 2: Combat Armor 20, Power Armor 30 to 45, Advanced 60.
ARMORS = {'Metal Mesh': 5, 'Metal Armor': 10, 'Tesla Plate': 10, 'Heavy Metal Armor': 10, 'Combat Vest': 10, 'Combat Armor': 20,
          'Combat Armor Mk II': 20, 'Brotherhood Armor': 30, 'Power Armor': 40, 'Advanced Power Armor': 60}


def convert(master):
    """Runs after convert.convert_guns: the clicks become one more row of its effects.tsv."""
    with tempfile.TemporaryDirectory() as tmp:
        c.write('sfx\\fallout\\geiger.wav', c.normalize(c.decode_acm(master, GEIGER, tmp), GEIGER_PEAK))
    path = os.path.join(c.MOD, 'txtdata', 'sound', 'effects.tsv')
    with open(path, encoding='utf-8', newline='') as f:
        lines = f.read().rstrip('\n').split('\n')
    effect = len(lines) - 1  # The engine indexes the rows after the header.
    lines.append('FalloutGeiger\tMisc\tsfx\\fallout\\geiger.wav')
    c.write('txtdata\\sound\\effects.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))

    import monsters
    unknown = [name for name in SOURCES if name != 'barrel' and name not in monsters.TABLE]
    if unknown:
        raise SystemExit('rads: not in monsters.TABLE: ' + ', '.join(unknown))
    rows = ['source\thit\taura\trange\teffect'] + ['%s\t%d\t%d\t%d\t%d' % (name, *values, effect) for name, values in SOURCES.items()]
    c.write('txtdata\\fallout\\radiation.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))

    texts = dict(re.findall(r'\{(\d+)\}\{[^}]*\}\{([^}]*)\}', master.read('text/english/game/misc.msg').decode('cp1252')))
    rows = ['rads\ttext'] + ['%d\t%s' % (level, ' '.join((texts[str(m)] if isinstance(m, int) else m).split() + EFFECTS.get(level, '').split())) for level, m in MESSAGES.items()]
    c.write('txtdata\\fallout\\radmessages.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))

    import items
    unknown = [name for name in ARMORS if name not in items.NAMES.values() and name not in [a[0] for a in items.ARMORS]]
    if unknown:
        raise SystemExit('rads: not in items.NAMES: ' + ', '.join(unknown))
    rows = ['armor\tresist'] + ['%s\t%d' % row for row in ARMORS.items()]
    c.write('txtdata\\fallout\\armors.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))
    print('radiation: sources', len(SOURCES), 'messages', len(MESSAGES))
