"""Townsfolk voices: Fallout 2's talking heads speak for Tristram's people.

Fallout 2 voices only its talking heads (sound/speech/<head>/<line>.acm in master.dat; the text of each line is in
the dialog .msg whose second field names the file). Each towner gets one head of the same sex that fits the role:
Cain Tandi at reduced speed, Pepin the shaman Hakunin (healing powders), Adria Lynette (Vault City's cold First Citizen),
Griswold Marcus, Farnham Sulik, Wirt Myron, Gillian Tandi, Ogden Harold. A towner picks one gossip line at random
when the town loads, so every line must stand alone: no answers to unheard questions, no continuations, no line that
clashes with the towner's human sprite (Marcus's mutant and Harold's ghoul jokes) or names the Fallout speaker.

All gossip is spoken: text and recording are one Fallout line. Diablo has more gossip slots than a head has lines that
fit, so lines repeat (GOSSIP). The story dialogue in story.txt is new writing and scrolls over silence timed for reading.
Internal IDs are unchanged.
"""
from pathlib import Path
import re
import tempfile

import convert as c
import town

SPEECH = 'sound/speech'
# Diablo's voices are 8 bit and dense (RMS near -5 dBFS); Fallout's speech is driven at most this far past its peak,
# less than the effects (`convert.EFFECT_DRIVE`): a voice bent too often under full scale sounds gritty.
VOICE_DRIVE = 2
VOICE_LOUDNESS = 8000  # No line louder than Diablo's loud voices (RMS 6100 to 8800), or two lines of one person differ by 10 dB.

# Diablo sound id -> (head, line). Greetings play when a towner is clicked.
GREETINGS = {
    'Cain25': ('tndi2', 'tand7b'),       # "What do you want to know?"
    'Adria38': ('lynet', 'lyn053a'),     # "Yes? What is it I can help you with?"
    'Pepin37': ('hakun', 'hak001a'),     # "Please reveal to clouded eyes the purpose of your passage."
    'Griswold44': ('mrcus', 'mcs110'),   # "Whadya want?"
    'Farnham27': ('sulik', 'slk12a'),    # "This one bad trip, friend."
    'Wirt32': ('myron', 'myn103a'),      # "Yeah, what? Can'tcha see I'm thinking here?"
    'Gillian31': ('tndi2', 'tand7a'),    # "Well, I got a little time to spare."
    'Ogden36': ('hrld2', 'hld2a1'),      # "Whatcha need, youngster?"
}

# Towner (towners.tsv) -> head and lines. They fill his gossip slots in order, again from the start when they run out.
# Chosen to stand alone in this settlement: no quest hint, no place of Fallout 2's plot, no jumpsuit (the hero may wear armor),
# no answer to something nobody said.
GOSSIP = {
    'SMITH': ('mrcus', ('mcs15a', 'mcs6b', 'mcs1c', 'mcs23')),
    'HEALER': ('hakun', ('hak028a', 'hak006a', 'hak008', 'hak028b', 'hak028c', 'hak028d')),
    'TAVERN': ('hrld2', ('hld21d', 'hld1c', 'hld1b')),
    'STORY': ('tndi2', ('tand20', 'tand34', 'tand19')),
    'DRUNK': ('sulik', ('slk63j', 'slk3', 'slk46', 'slk82b', 'slk64j', 'slk63f', 'slk50', 'slk64g', 'slk28b')),
    'WITCH': ('lynet', ('lyn090', 'lyn053b', 'lyn056', 'lyn084a')),
    'BMAID': ('tndi2', ('tand24', 'tand7b', 'tand3')),
    'PEGBOY': ('myron', ('myn121', 'myn106', 'myn244', 'myn231', 'myn321')),
}


def gossip():
    """Text id -> (head, line) for every gossip slot of every towner, so none is left without a voice."""
    lines = c.read_tsv('towners/towners.tsv').splitlines()
    head = lines[0].split('\t')
    slots = {}
    for row in (line.split('\t') for line in lines[1:] if line.strip()):
        kind, ids = (row[head.index(k)] if head.index(k) < len(row) else '' for k in ('type', 'gossipTexts'))
        ids = [i.strip() for i in ids.strip('"').split(',') if i.strip()]
        if not ids or kind.endswith('COW'):
            continue
        voice, spoken_lines = GOSSIP[kind.removeprefix('TOWN_')]
        for n, key in enumerate(ids):
            if slots.setdefault(key, (voice, spoken_lines[n % len(spoken_lines)])) != (voice, spoken_lines[n % len(spoken_lines)]):
                raise ValueError('Two towners share ' + key)
    return slots


GOSSIP_SECONDS = 2.5  # Shorter lines get silence after them: the engine scrolls the text in the length of the sound.

# The Fallout hero has no voice (`convert.convert_sounds` makes every spoken warrior line silent). What Diablo's warrior
# says to tell why something fails, or about a quest, shows instead as a message in the middle of the screen, in the
# words of Fallout's message window, with Fallout's button click (`HERO_CLICK`); the engine reads the lines from
# txtdata/fallout/herolines.tsv (`FalloutHeroLine`, local Warrior only). Lines not listed (battle cries, grunts, "yes",
# "hmm") stay silent, and so do NotAChance and ICantGetThereFromHere: Diablo shows its own reason right after them.
HERO_CLICK = 'ib1p1xx1'
HERO_CLICK_PEAK = 12000
HERO_LINES = {
    'Warrior8': 'You swear this death will be avenged.',
    'Warrior9': 'You pay your respects to the dead.',
    'Warrior13': "You can't use that yet.",
    'Warrior14': "You can't carry any more.",
    'Warrior15': 'You have no room for that.',
    'Warrior16': "There's no room to put that.",
    'Warrior17': 'No way.',
    'Warrior19': "You'd never use that.",
    'Warrior20': "You'd have to equip that.",
    'Warrior21': "You can't move that.",
    'Warrior22': "You can't move that yet.",
    'Warrior23': "You can't open that.",
    'Warrior24': "You can't open that yet.",
    'Warrior25': "You can't lift that.",
    'Warrior26': "You can't lift that yet.",
    'Warrior27': "You can't use that here.",
    'Warrior28': "You can't do that yet.",
    'Warrior29': "That didn't do anything.",
    'Warrior30': 'You can already do that.',
    'Warrior31': "You don't need that.",
    'Warrior32': "You don't need to do that.",
    'Warrior33': "You don't want that.",
    'Warrior34': "You have nothing ready.",
    'Warrior35': "You can't take that much more radiation.",
    'Warrior36': 'That would kill you.',
    'Warrior37': "You can't do that.",
    'Warrior40': "That won't work.",
    'Warrior41': "That won't work here.",
    'Warrior42': "That won't work yet.",
    'Warrior44': "It's too heavy.",
    'Warrior45': "It's too big.",
    'Warrior46': 'Just what you were looking for.',
    'Warrior47': "You've got a bad feeling about this.",
    'Warrior49': "You're not thirsty.",
    'Warrior50': "You're no milkmaid.",
    'Warrior51': 'You could blow up the whole village.',
    'Warrior52': "Yep, that's a brahmin all right.",
    'Warrior57': 'The effect wears off.',
    'Warrior61': "You're not impressed.",
    'Warrior62': "You broke Dr. Mercer's concentration. Sorry about that.",
    'Warrior80': 'The dead can rest now.',
    'Warrior81': 'That should make the town a little safer.',
    'Warrior82': 'No more water tolls for Set.',
    'Warrior83': 'Reverend Ward is dead. Report back to Sage.',
    'Warrior84': 'No more volunteers for the preacher.',
    'Warrior85': 'Sergeant Cole can finally rest.',
    'Warrior86': 'You can see why they fear this weapon.',
    'Warrior87': 'This must be what Slug wanted.',
    'Warrior88': 'You need to get this to Sergeant Cole.',
    'Warrior89': 'You need to get this to Slug.',
    'Warrior90': "You've never been here before.",
    'Warrior91': "The armor still bears Arkaine's stamp.",
    'Warrior92': 'The air smells of hot wiring.',
    'Warrior93': 'This thing belongs on the scrap heap.',
    'Warrior94': 'Colonel Briggs is dead.',
    'Warrior95': "Now that's one big mushroom.",
    'Warrior96b': 'The smell of death surrounds you.',
    'Warrior97': 'Wet footprints. Still fresh.',
    'Warrior98': "It's hot down here.",
    'Warrior99': 'You must be getting close.',
    'Warrior100': "Maybe it's locked from the inside.",
    'Warrior101': "Looks like it's rusted shut.",
    'Warrior102': "Maybe there's another way.",
}


def hero_lines(mpq, master, effects, tmp):
    """Click and message for each hero line."""
    click = c.normalize(c.decode_acm(master, HERO_CLICK, tmp), HERO_CLICK_PEAK)
    rows = ['sfx\ttext']
    for sid, text in HERO_LINES.items():
        if '\t' in text or not text.isascii():
            raise SystemExit('voices: bad hero line ' + sid)
        for variant in ('', 'b', 'c'):  # RndSFX plays Warrior14, 14b or 14c (also 15, 16)
            if sid + variant in effects:
                c.write(effects[sid + variant], click)
        rows.append('%s\t%s' % (sid, text))
    c.write('txtdata\\fallout\\herolines.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))
    return len(HERO_LINES)


def speech_texts(master):
    """Speech file name -> its line, from the dialog .msg files (punctuated; the .txt beside each ACM is not)."""
    texts = {}
    for name in master.entries:
        if not name.startswith('text/english/dialog/'):
            continue
        msg = master.read(name).decode('cp1252', 'replace')
        for _, sound, text in re.findall(r'\{(\d+)\}\{([^}]*)\}\{([^}]*)\}', msg):
            if sound.strip():
                texts.setdefault(sound.strip().lower(), text)
    return texts


def tidy(text):
    """A Fallout line as Diablo text: one paragraph, plain quotes, no tabs (textdat.tsv is tab separated), no stage
    directions such as "(sigh)" (the sound has them), ASCII only (Diablo's font)."""
    text = re.sub(r'\s*\([a-z ,]+\)', '', ' '.join(text.split())).strip()
    for a, b in (('’', "'"), ('‘', "'"), ('“', '"'), ('”', '"'), ('–', '-'), ('—', '-'), ('…', '...')):
        text = text.replace(a, b)
    if not text.isascii():
        raise SystemExit('voices: not ASCII: ' + text)
    return text


# Stop in the pause after the first sentence, before references to NCR or replies.
SAGE_END = {'tand20': 3.28, 'tand34': 2.88, 'tand19': 3.54}
SAGE_SPEED = 0.92


def spoken(master, head, line, reference, tmp, start=0, *, sage=False):
    """A speech line about as loud as the Diablo voice it replaces."""
    data = c.decode_acm(master, line, tmp, folder='%s/%s' % (SPEECH, head))
    if start or sage:
        samples, rate = c.pcm(data)
        end = round(SAGE_END[line] * rate) if sage and line in SAGE_END else None
        samples = samples[round(start * rate):end]
        data = c.wav_bytes(samples.tobytes(), round(rate * SAGE_SPEED) if sage else rate)
    data = c.matched(data, reference, 1000, VOICE_DRIVE)
    samples = c.pcm(data)[0]
    loud = c.loudness(samples)
    return c.normalize(data, round(max(abs(v) for v in samples) * VOICE_LOUDNESS / loud)) if loud > VOICE_LOUDNESS else data


# New story lines have no matching recording. Give each encounter its own
# sequence of Fallout sounds, leaving the captions to tell the story.
BOSS_EFFECTS = {
    'ButcherGreeting': ('monitor', 'pwrswtch', 'mamtntaq'),
    'LeoricGreeting': ('bangpipe', 'mechpump'),
    'LazarusGreeting': ('belltoll', 'electri1', 'belltoll'),
    'Warlord': ('pwrarmor', 'clank'),
}


def boss_greetings(mpq, master, effects, tmp):
    # Bleed releases his creature at his console. Horrigan: start in the pause
    # before "Your ride's over, mutie. Time to die." (FalloutBossLine).
    voices = {'DiabloGreeting': ('bosss', 'ssa3alt', 7.2)}
    for sid in (*BOSS_EFFECTS, *voices):
        path = effects[sid]
        reference = mpq.read(path)
        original, rate = c.pcm(reference)
        if sid in voices:
            head, line, start = voices[sid]
            clips = [spoken(master, head, line, reference, tmp, start)]
        else:
            clips = [c.leveled(c.decode_acm(master, name, tmp), 5500) for name in BOSS_EFFECTS[sid]]
        # Combat AI waits for certain greetings to end. Preserve their exact length.
        track = bytearray()
        for clip in clips:
            samples, hz = c.pcm(clip)
            if hz != rate:
                raise ValueError(f'Unexpected sample rate for {sid}: {hz}')
            track.extend(samples.tobytes())
        if len(track) > len(original) * 2:
            raise ValueError(f'Boss greeting too long: {sid}')
        c.write(path, c.wav_bytes(track.ljust(len(original) * 2, b'\0'), rate))


QUEST_TITLES = {
    'The Butcher': 'Dr. Bleed',
    'Poisoned Water Supply': 'The Tainted Spring',
    'The Magic Rock': 'The Star Shard',
    'Gharbad The Weak': 'Twitch',
    'Zhar the Mad': 'Dr. Mercer',
    'Diablo': 'Frank Horrigan',
    "Ogden's Sign": "Tubbs's Sign",
    'The Curse of King Leoric': 'Set, the Ghoul King',
    'Archbishop Lazarus': 'Reverend Ward',
    'Lachdanan': 'Sergeant Cole',
    'Warlord of Blood': 'Colonel Briggs',
}


def quest_log():
    rows = c.read_tsv('quests/questdat.tsv').splitlines()
    pending = QUEST_TITLES.copy()
    for i, row in enumerate(rows):
        fields, title = row.rsplit('\t', 1)
        if title in pending:
            rows[i] = fields + '\t' + pending.pop(title)
    if pending:
        raise ValueError(f'Unknown quests: {pending}')
    c.write('txtdata\\quests\\questdat.tsv', ('\r\n'.join(rows) + '\r\n').encode())


def convert(mpq, master):
    quest_log()
    effects = {}
    for row in c.read_tsv('sound/effects.tsv').split('\n')[1:]:
        cols = row.rstrip('\r').split('\t')
        if len(cols) >= 3:
            effects[cols[0]] = cols[2]
    with tempfile.TemporaryDirectory() as tmp:
        for sid, (head, line) in GREETINGS.items():
            path = effects[sid]
            c.write(path, spoken(master, head, line, c.sound_reference(mpq, path), tmp, sage=sid.startswith('Cain')))
        slots = gossip()
        written = story(slots)
        texts = speech_texts(master)
        rows = c.read_tsv('text/textdat.tsv').splitlines()
        seen = set()
        voiced = ['text id\tvoice\ttext']  # For the autotest, which checks it against what the engine loaded.
        for i, row in enumerate(rows[1:], 1):
            key, original, scroll, sid = row.split('\t')
            if key in slots or sid in GREETINGS:
                head, line = slots.get(key) or GREETINGS[sid]
                text = tidy(texts[line])
                if sid.startswith('Cain') and line in SAGE_END:
                    text = text.split('. ', 1)[0] + '.'
                if key in slots:
                    path = effects[sid]
                    samples, rate = c.pcm(spoken(master, head, line, c.sound_reference(mpq, path), tmp, sage=sid.startswith('Cain')))
                    c.write(path, c.wav_bytes(samples.tobytes().ljust(round(GOSSIP_SECONDS * rate) * 2, b'\0'), rate))
                    voiced.append('%s\t%s/%s\t%s' % (key, head, line, text))
            elif key in written:
                text = written[key]
                if sid not in BOSS_EFFECTS:
                    quiet = c.silence(4 + len(text) / 15)
                    c.write(effects[sid], quiet)
                    if sid.startswith('Warrior'):
                        for hero in ('Rogue', 'Sorceror'):
                            c.write(effects[sid.replace('Warrior', hero)], quiet)
            elif not original or key.startswith('TEXT_COW'):
                continue
            else:
                raise ValueError('Missing Fallout dialogue: ' + key)
            rows[i] = '\t'.join((key, text, scroll, sid))
            seen.add(key)
            if key == 'TEXT_INTRO':  # Remaining rows are Hellfire only.
                break
        unused = (written.keys() | slots.keys()) - seen
        if unused:
            raise ValueError(f'Unknown dialogue IDs: {unused}')
        c.write('txtdata\\text\\textdat.tsv', ('\r\n'.join(rows) + '\r\n').encode())
        c.write('txtdata\\fallout\\gossip.tsv', ('\n'.join(voiced) + '\n').encode())
        for hero in ('Rogue', 'Sorceror'):
            for n in range(80, 100):
                sid = hero + str(n)
                if sid in effects:
                    c.write(effects[sid], c.silence())
        if not c.DEMO:
            boss_greetings(mpq, master, effects, tmp)
        lines = hero_lines(mpq, master, effects, tmp)
    print('voices: greetings', len(GREETINGS), 'voiced gossip', len(slots), 'new texts', len(written), 'hero lines', lines)


def story(slots):
    """One entry per line. Each base-game class reads the same four quest records."""
    result = {}
    for line in Path(__file__).with_name('story.txt').read_text().splitlines():
        if not line or line.startswith('#'):
            continue
        name, text = line.split(' ', 1)
        if not text.strip() or not text.isascii() or '\t' in text:
            raise ValueError('Invalid text for ' + name)
        variants = ('', 'M', 'R') if name in ('BONER', 'BLOODY', 'BLINDING', 'BLOODWAR') else ('',)
        for prefix in variants:
            key = 'TEXT_' + prefix + name
            if key in result or key in slots:
                raise ValueError('Duplicate dialogue: ' + key)
            result[key] = text
    corpus = ' '.join(result.values())
    for old, new in town.PEOPLE.items():
        if old in corpus:
            raise ValueError(f'Old character name: {old} -> {new}')
    return result
