"""What the Warrior wears: body armor changes his look to Fallout 2's selected male or female hero in that armor (engine: Source/fallout_looks.cpp).

Fallout 2 says in each armor proto which critter art the hero wears with it (`male_fid`); the items here show Fallout inventory
pictures (items.CURSOR_ART), so an item looks like the Fallout armor whose picture it shows. Each look is a full sprite set, one per
letter in the place of Diablo's armor letter (plrgfx\\warrior\\w<look><weapon>\\); no armor, or armor the hero cannot use, is the
jumpsuit (letter l). Every look has every animation the Warrior needs (see ART), so there are no substitutes."""
import multiprocessing
import os
import struct

import convert as c

# Look letter -> (Fallout critter, name). The letters stand in the sprite path where Diablo has l/m/h; l (light armor) stays the
# jumpsuit, so the files Diablo's light armor would load are the jumpsuit's. m and h are not written: the engine never asks for them.
LOOKS = {
    'l': ('hmjmps', 'Vault Jumpsuit'),
    'j': ('hmmaxx', 'Leather Jacket'),
    'e': ('hmlthr', 'Leather Armor'),
    'i': ('hmmetl', 'Metal Armor'),
    'c': ('hmcmbt', 'Combat Armor'),
    'p': ('hapowr', 'Power Armor'),
    'a': ('hanpwr', 'Advanced Power Armor'),
    'r': ('harobe', 'Robe'),
}
# Distinct letters keep existing male paths stable; shared models keep one sprite set.
LOOKS.update({letter: (critter, name) for letter, critter, name in (
    ('v', 'hfjmps', 'Female Vault Jumpsuit'), ('k', 'hfmaxx', 'Female Leather Jacket'),
    ('f', 'hflthr', 'Female Leather Armor'), ('n', 'hfmetl', 'Female Metal Armor'),
    ('o', 'hfcmbt', 'Female Combat Armor'))})
JUMPSUIT = 'l'
# Fallout codes each look must have (convert.Sprites.anim_source): stand/walk per weapon set, melee and gun attacks, block, hit,
# throw, reach, death. Checked against critter.dat before building, so a missing one is an error, not a silent jumpsuit frame.
ART = (['ar', 'ao', 'as', 'al', 'ba', 'an'] + [w + k for w in 'adefghjk' for k in 'ab'] + [w + 'e' for w in 'defghjk']
       + ['aq', 'dg', 'eg', 'fg', 'gf', 'hh', 'hj', 'jh', 'jj', 'kh', 'kj', 'ia', 'ib', 'ie', 'ih', 'ik', 'la', 'lb', 'le', 'lh', 'lk', 'ma', 'mb', 'me', 'mh', 'mj'])


def armor_models(master, critters, female=False):
    """Fallout's own assignment: inventory picture of each armor proto -> the selected hero model's critter art."""
    inv = [x.lower() for x in master.read('art/inven/inven.lst').decode('latin1').split()]
    out = {}
    for name in master.read('proto/items/items.lst').decode('latin1').split():
        data = master.read('proto/items/' + name.lower())
        if struct.unpack_from('>I', data, 0x20)[0] != 0:  # Armor only.
            continue
        picture = struct.unpack_from('>i', data, 0x34)[0]
        male = struct.unpack_from('>i', data, 0x39 + 4 + 56 + 4 + (4 if female else 0))[0]  # After AC, 7 damage resistances and thresholds, perk.
        if picture >= 0 and male >= 0:
            out.setdefault(inv[picture & 0xffff].rsplit('.', 1)[0], critters[male & 0xfff])
    return out


def rows(master, dat):
    """Per item picture (ICURS value) that is body armor: (cursor, male look, female look, male critter, cursor name)."""
    import items
    critters = [x.split(',')[0].lower() for x in dat.read('art/critters/critters.lst').decode('latin1').split()]
    models = armor_models(master, critters)
    female = armor_models(master, critters, female=True)
    letters = {critter: letter for letter, (critter, _) in LOOKS.items()}
    unknown = sorted(set(models.values()) - set(letters))
    if unknown:
        raise SystemExit('looks: Fallout armor art without a look: ' + ', '.join(unknown))
    out = []
    for name, value in sorted(items.icurs_values().items(), key=lambda kv: kv[1]):
        art = items.CURSOR_ART.get(name)
        if art in models:
            out.append((value, letters[models[art]], letters[female[art]], models[art], name))
    for i, armor in enumerate(items.ARMORS):
        out.append((items.armor_cursor_value(i), letters[models[armor[1]]], letters[female[armor[1]]], models[armor[1]], armor[0]))
    return out


def _critters(letter):
    import d1mpq
    import f2dat
    mpq = d1mpq.MpqArchive(c.ARCHIVE)
    dat = f2dat.Dat(os.path.join(c.GAMEDATA, 'critter.dat'))
    reference = c.Critter(dat, 'hfjmps' if letter in 'vkfno' else 'hmjmps')
    return mpq, (reference if letter == JUMPSUIT else c.Critter(dat, LOOKS[letter][0])), reference


def _measure(task):
    """One look's reach per sprites.tsv key, in a worker process with its own archive handles (a shared file offset between
    processes would mix reads)."""
    letter, guns = task
    mpq, critter, reference = _critters(letter)
    return c.measure_player(mpq, critter, guns, reference)


def _build(task):
    letter, cmap, guns, mod, widths, margin = task
    c.MOD = mod
    mpq, critter, reference = _critters(letter)
    written, aims, lost = c.convert_player(mpq, critter, cmap, guns, letter, reference, widths, margin)
    return letter, written, aims, lost


def frame_sizes(reach):
    """Frame width per sprites.tsv key and the rows below the feet, so that no look's pixels are cut off. Widths never shrink below
    Diablo's (the engine centers each frame on its tile by its width); the feet margin is the same for every file, the engine
    draws the Warrior's frames that much lower than Diablo's 8 rows (FalloutHeroFeetMargin)."""
    rows = [line.rstrip('\r').split('\t') for line in c.read_tsv('classes/warrior/sprites.tsv').split('\n')[1:] if line.strip()]
    diablo = {k: int(v) for k, v in rows if k in set(c.SPRITE_KEYS.values()) | {'bow'}}
    widths = {}
    for key, width in diablo.items():
        left, right, _, _ = reach.get(key, (0, 0, 0, 0))
        half = max(left, right)
        widths[key] = max(width, 2 * half + (2 * half) % 4)  # A multiple of 4 past Diablo's, centered on the feet.
    margin = max([c.FEET_MARGIN] + [down for _, _, _, down in reach.values()])
    return widths, margin


def sprites_tsv(widths):
    """Diablo's warrior sprites.tsv with the frame widths of the Fallout sets (same line ends as the original)."""
    text = c.read_tsv('classes/warrior/sprites.tsv')
    out = []
    for line in text.split('\n'):
        end = '\r' if line.endswith('\r') else ''
        parts = line.rstrip('\r').split('\t')
        if len(parts) == 2 and parts[0] in widths:
            line = '%s\t%d%s' % (parts[0], widths[parts[0]], end)
        out.append(line)
    c.write('txtdata\\classes\\warrior\\sprites.tsv', '\n'.join(out).encode('utf-8'))


def convert(cmap, guns):
    """Every look's sprites (in parallel: about 20 s each), txtdata/fallout/gunsets.tsv, txtdata/fallout/armorlooks.tsv, the frame
    widths (txtdata/classes/warrior/sprites.tsv) and the feet margin (txtdata/fallout/heroframes.tsv)."""
    import f2dat
    dat = f2dat.Dat(os.path.join(c.GAMEDATA, 'critter.dat'))
    master = f2dat.Dat(os.path.join(c.GAMEDATA, 'master.dat'))
    missing = ['%s%s' % (critter, code) for critter, _ in LOOKS.values() for code in ART
               if 'art/critters/%s%s.frm' % (critter, code) not in dat.entries and 'art/critters/%s%s.fr0' % (critter, code) not in dat.entries]
    if missing:
        raise SystemExit('looks: missing Fallout art ' + ', '.join(missing))
    table = rows(master, dat)
    with multiprocessing.get_context('fork').Pool(min(len(LOOKS), os.cpu_count() or 1)) as pool:
        reach = {}
        for one in pool.map(_measure, [(letter, guns) for letter in LOOKS]):
            for key, values in one.items():
                reach[key] = tuple(max(a, b) for a, b in zip(reach.get(key, (0, 0, 0, 0)), values))
        widths, margin = frame_sizes(reach)
        print('player frames: widths', ' '.join('%s %d' % kv for kv in sorted(widths.items())), 'feet margin', margin,
              'reach', ' '.join('%s %s' % (k, '/'.join(map(str, v))) for k, v in sorted(reach.items())))
        results = pool.map(_build, [(letter, cmap, guns, c.MOD, widths, margin) for letter in LOOKS])
    lines = ['sprite\tlook\taimFrame\tframes']
    cut = {}
    for letter, written, aims, lost in results:
        print('player sprites %s (%s): %d' % (letter, LOOKS[letter][0], written))
        lines += ['%s\t%s\t%d\t%d' % (w, letter, aim, count) for w, (aim, count) in sorted(aims.items())]
        cut.update(lost)
    if cut:
        raise SystemExit('looks: opaque pixels cut off by the frames: ' + ', '.join('%s %d' % kv for kv in sorted(cut.items())))
    sprites_tsv(widths)
    c.write('txtdata\\fallout\\heroframes.tsv', ('key\tvalue\nfeetMargin\t%d\n' % margin).encode('utf-8'))
    # FalloutAimedSprite: from this frame of a gun attack on the gun is up (per look: their shots have different frame counts).
    c.write('txtdata\\fallout\\gunsets.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))
    print('gun sets aimed from frame:', ', '.join('%s%s %d/%d' % (letter, w, a, n) for letter, _, aims, _ in results for w, (a, n) in sorted(aims.items())))
    lines = ['cursor\tlook\tfemaleLook\tcritter\titem'] + ['%d\t%s\t%s\t%s\t%s' % row for row in table]
    c.write('txtdata\\fallout\\armorlooks.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))
    print('armor looks:', len(LOOKS), 'armor pictures:', len(table))


def hero_portraits(dat, f2pal):
    import ui
    frames = []
    # Front-end portraits use the front-end palette, not the town palette.
    with open(os.path.join(c.MOD, 'ui_art', 'fo_hero.pcx'), 'rb') as source:
        portrait_pcx = source.read()
    if portrait_pcx[-769] != 12:
        raise ValueError('hero portraits: missing PCX palette')
    pal = portrait_pcx[-768:]
    cmap = c.ColorMap(f2pal, pal)
    for critter in ('hmjmps', 'hfjmps'):
        frame = c.Critter(dat, critter).load('aa')[0][2][0]
        canvas = c.fit_frame(frame, f2pal, cmap, 180, 76, bottom=74)
        frames.append((180, 76, list(canvas.px), [bool(p) for p in canvas.px]))
    c.write('ui_art\\fallout_heroes.clx', ui.clx(*frames))


def hero_media(master, dat, f2pal):
    import tempfile
    hero_portraits(dat, f2pal)
    path = os.path.join(c.MOD, 'txtdata', 'sound', 'effects.tsv')
    with open(path) as source:
        lines = source.read().rstrip('\n').split('\n')
    rows = ['kind\tsound']
    with tempfile.TemporaryDirectory() as tmp:
        for kind, acm in (('hit', 'hfxxxxao'), ('death', 'hfxxxxbf')):
            rel = 'sfx\\fallout\\female_%s.wav' % kind
            c.write(rel, c.normalize(c.decode_acm(master, acm, tmp)))
            rows.append('%s\t%d' % (kind, len(lines) - 1))
            lines.append('FalloutFemale%s\tStream\t%s' % (kind.title(), rel))
    c.write('txtdata\\sound\\effects.tsv', ('\n'.join(lines) + '\n').encode())
    c.write('txtdata\\fallout\\herosounds.tsv', ('\n'.join(rows) + '\n').encode())
