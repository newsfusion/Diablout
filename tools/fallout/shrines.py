"""Shrines, the goat shrine and the fountains in the Fallout world (engine: Source/fallout_shrines.cpp).

The shrines are drawn as carved Arroyo stones with a burning offering in a bowl (props.py), so they are named "... Stone".
Their messages tell what the shrine does in the mod (radiation instead of mana, gear and skills instead of spells, intelligence
instead of magic) in the words of tribal rites, old technology, medicine or radiation. Each kind has its own sound: tribal
rites keep the mod's shrine sound (Fallout's wind chimes, convert.EFFECT_SOUNDS), the others get one more row of effects.tsv.

Written to txtdata\\fallout\\shrines.tsv, one row per text:
  shrine  Diablo's shrine type (enum shrine_type in objects.cpp, 0 Mysterious ... 33 Murphy's), -1 for the other objects
  what    name: the hover name; message: a message Diablo shows; use: added message; result: outcome-specific message
  diablo  English lookup key, full object name, or local outcome key (result rows only)
  text    the mod's text
  effect  for shrine names: the effects.tsv row of the sound, -1 keeps Diablo's (the chimes)
Phase 9 (skills) will change what some shrines do; `SKILL_TEXTS` lists the texts that name gear or skills.
"""
import os
import tempfile

import convert as c

# Sound kind -> Fallout effect. Tribal rites keep the mod's OperateShrine/OperateShrine1 (Fallout's wind chimes from Modoc).
SOUNDS = {
    'tech': 'jupiter',     # Gecko's reactor machinery spinning up (scripts/gsreactr.int): old technology wakes.
    'medical': 'chemical',  # The chem lab's bubbling (its sibling chemica1 is the First Aid sound).
    'radiation': 'uranium',  # Gecko's reactor core (gsreactr.int); the dose itself also brings the Geiger counter's message.
}
REFERENCE = 'sfx/items/magic.wav'  # Match the converted tribal chimes, not the noisy MPQ reference.

# Psycho (fallout_gear.cpp) for 30 seconds: half damage. It says "You feel no pain." itself, before this message.
MAGICAL = [('While the spirit is vigilant the body thrives', 'Bitter smoke rises from the bowl. Pain fades for a while.')]
# Shrine type: Diablo name, Fallout name, sound kind, (Diablo message, Fallout message) ... in enum order.
SHRINES = [
    ('Mysterious', 'Trickster Stone', 'tribal', [
        ('Some are weakened as one grows strong', 'The spirits take a little of everything and give much of one.')]),
    ('Hidden', 'Rusted Stone', 'tech', [
        ('New strength is forged through destruction', 'Old grease seeps from the stone: your gear grows tougher, but one piece rusts.')]),
    ('Gloomy', 'Brooding Stone', 'tribal', [
        ('Those who defend seldom attack', 'The elders favor the patient: your armor hardens, your weapons dull.')]),
    ('Weird', "Hunter's Stone", 'tribal', [
        ('The sword of justice is swift and sharp', 'The hunting spirit blesses your weapons. They hit harder.')]),
    ('Magical', 'Smoking Stone', 'medical', MAGICAL),
    ('Stone', 'Ash Stone', 'tribal', [
        ('The powers of mana refocused renews', 'Someone left an offering in the ashes: a frag grenade.')]),
    ('Religious', 'Humming Stone', 'tech', [
        ('Time cannot diminish the power of steel', 'A pre-war repair field hums. All your gear is mended.')]),
    ('Enchanted', 'Dreaming Stone', 'tribal', [
        ('Magic is not always what it seems to be', "The shaman trades memories. Your skills grow, but one drops a level.")]),
    ('Thaumaturgic', "Hoarder's Stone", 'tech', [
        ('What once was opened now is closed', 'Somewhere on this level, opened chests fill up again.')]),
    ('Fascinating', "Gunner's Stone", 'radiation', [
        ('Intensity comes at the cost of wisdom', 'The stone glows with gun lore. Small Guns +2, paid in rads.')]),
    ('Cryptic', 'Thunder Stone', 'tech', [
        ('Arcane power brings destruction', 'The stone discharges! A shock wave rolls out and burns away your rads.')]),
    ('Magical', 'Smoking Stone', 'medical', MAGICAL),  # ShrineMagicaL2: Diablo's second Magical shrine, the same.
    ('Eldritch', "Healer's Stone", 'medical', [
        ('Crimson and Azure become as the sun', 'Bowl smoke turns your chems into Healing Powder and Hypo, for wounds and rads.')]),
    ('Eerie', 'Whispering Stone', 'tribal', [
        ('Knowledge and wisdom at the cost of self', 'The stone whispers forgotten knowledge. You feel smarter.')]),
    ('Divine', 'Mother Stone', 'medical', [
        ('Drink and be refreshed', 'You are healed and cleansed of all radiation. Medicine lies at your feet.')]),
    ('Holy', 'Wandering Stone', 'tech', [
        ('Wherever you go, there you are', 'A pre-war transporter hums under the stone. You are elsewhere.')]),
    ('Sacred', "Scholar's Stone", 'radiation', [
        ('Energy comes at the cost of wisdom', 'The stone glows with pre-war science. Science +2, paid in rads.')]),
    ('Spiritual', 'Offering Stone', 'tribal', [
        ('Riches abound when least expected', 'Old offerings spill from the bowl. Your pockets fill with caps.')]),
    ('Spooky', 'Kinship Stone', 'tribal', [  # Multiplayer only: the user gets the first, everybody else the second.
        ('Where avarice fails, patience gains reward', "The stone's blessing goes to your companions."),
        ('Blessed by a benevolent companion!', "A companion's offering heals you and washes out your rads.")]),
    ('Abandoned', 'Gecko Stone', 'tribal', [
        ('The hands of men may be guided by fate', 'The gecko spirit quickens your hands. You feel more agile.')]),
    ('Creepy', 'Deathclaw Stone', 'tribal', [
        ('Strength is bolstered by heavenly faith', 'The deathclaw spirit fills your arms. You feel stronger.')]),
    ('Quiet', 'Brahmin Stone', 'tribal', [
        ('The essence of life flows from within', 'The brahmin spirit steadies your body. You feel tougher.')]),
    ('Secluded', 'Beacon Stone', 'tech', [
        ('The way is made clear when viewed from above', 'Your Pip-Boy picks up a pre-war beacon. The map of this level is complete.')]),
    ('Ornate', "Bonesetter's Stone", 'radiation', [
        ('Salvation comes at the cost of wisdom', 'The stone glows with healing lore. First Aid +2, paid in rads.')]),
    ('Glimmering', 'Seeing Stone', 'tech', [
        ('Mysteries are revealed in the light of reason', 'Your Pip-Boy scans your gear. Everything is identified.')]),
    ('Tainted', 'Cursed Stone', 'tribal', [  # Multiplayer only, as Spooky.
        ('Those who are last may yet be first', "The stone's curse falls on your companions."),
        ('Generosity brings its own rewards', "A companion's offering twists you: one attribute rises, the others fall.")]),
    # Hellfire's shrines: Diablo (play.sh) never rolls them, the goat shrine neither. Ready in case Hellfire is played.
    ('Oily', 'Oil-Soaked Stone', 'tribal', [
        ('That which does not kill you...', "Fuel spills from the bowl and ignites. What doesn't kill you makes you stronger.")]),
    ('Glowing', 'Glowing Stone', 'radiation', [
        ('Knowledge is power.', 'The glow burns away experience and sharpens your mind.')]),
    ("Mendicant's", "Beggar's Stone", 'tribal', [
        ('Give and you shall receive.', 'Half your caps go to the bowl. You learn from giving.')]),
    ('Sparkling', 'Sparking Stone', 'tech', [
        ('Some experience is gained by touch.', 'An old capacitor discharges into you. You learn from the shock.')]),
    ('Town', 'Hatch Stone', 'tech', [
        ("There's no place like home.", 'A hatch opens beside the stone: a maintenance shaft to town.')]),
    ('Shimmering', 'Spring Stone', 'medical', [
        ('Spiritual energy is restored.', 'Clean water runs over the stone. Your radiation washes away.')]),
    ('Solar', 'Sun Stone', 'tribal', [  # By the clock: 4-12 h, 12-18 h, 18-20 h, 20-4 h.
        ('You feel more agile.', 'Morning sun warms the stone. You feel more agile.'),
        ('You feel stronger.', 'The noon heat bakes the stone. You feel stronger.'),
        ('You feel wiser.', 'The evening glow lingers on the stone. You feel smarter.'),
        ('You feel refreshed.', 'The stone is cold under the night sky. You feel tougher.')]),
    ("Murphy's", "Murphy's Stone", 'tech', [
        ('That which can break will.', "Murphy's Law. One item loses half its durability.")]),
]
# The other objects: Diablo name -> Fallout name, and a message where Diablo shows none (`use`).
OBJECTS = {
    'Goat Shrine': ('Totem Fire', None),  # A fire bowl between bone totems; it works as a random shrine, with that shrine's message.
    'Blood Fountain': ('Red Basin', None),  # Each sip heals a point of life.
    'Purifying Spring': ('Clean Water Basin', None),  # Each sip takes 25 rads.
    'Murky Pool': ('Murky Basin', 'Your senses sharpen. You can feel movement through walls.'),  # Same timer as a Motion Sensor, with its own start and end messages.
    'Fountain of Tears': ('Bitter Basin', 'The water tastes of tears. One attribute rises, another falls.'),
}
# These keys never enter the global translation dictionary. The engine selects them after applying the effect.
RESULTS = {
    'Enchanted': {
        'untrained': 'The shaman finds too few memories to trade. Learn two skills first.',
        'unchanged': 'The dream fades. Your skills remain unchanged.',
        'gain': 'The shaman shares old memories. Your skills improve.',
        'loss': 'The dream takes a toll. One skill drops a level.',
    },
    'Eldritch': {
        'powder': 'Bowl smoke turns your Stimpaks and Nuka-Cola into Healing Powder.',
        'hypo': 'Bowl smoke turns your Super Stimpaks and RadAway into Hypo.',
        'unchanged': 'Smoke rises from the bowl, but you carry no medicine to change.',
    },
    'Holy': {'blocked': 'The transporter hums, then falls silent. You stay where you are.'},
    'Glowing': {'unchanged': 'The glow fades. You gain no intelligence.'},
    "Murphy's": {'caps': "Murphy's Law. You lose a third of your caps.",
                 'unchanged': "Murphy's Law takes the day off. Nothing lost."},
}
for shrine, skill in [('Fascinating', 'Small Guns'), ('Sacred', 'Science'), ('Ornate', 'First Aid')]:
    RESULTS[shrine] = {
        'one': f'The stone glows. {skill} +1, paid in rads.',
        'capped': f'{skill} already at maximum. You still take a dose of rads.',
    }

# Texts that name gear, skills or intelligence: to be revised with phase 9 (abilities).
SKILL_TEXTS = ('Magical', 'Stone', 'Enchanted', 'Fascinating', 'Sacred', 'Ornate', 'Eldritch', 'Divine', 'Eerie', 'Glimmering',
               'Town', 'Glowing', 'Solar')


def convert(master):
    """Runs after menus.sounds: appends the sound rows to the mod's effects.tsv and writes shrines.tsv."""
    if len(SHRINES) != 34:
        raise SystemExit('shrines: %d shrine types, the engine has 34' % len(SHRINES))
    path = os.path.join(c.MOD, 'txtdata', 'sound', 'effects.tsv')
    with open(path, encoding='utf-8', newline='') as f:
        lines = f.read().rstrip('\n').split('\n')
    with open(os.path.join(c.MOD, REFERENCE), 'rb') as f:
        target = c.loudness(c.pcm(f.read())[0])
    effects = {'tribal': -1}
    with tempfile.TemporaryDirectory() as tmp:
        for kind, effect in SOUNDS.items():
            if 'sound/sfx/%s.acm' % effect not in master.entries:
                raise SystemExit('shrines: no sound ' + effect)
            rel = 'sfx\\fallout\\shrine_%s.wav' % kind
            samples, rate = c.pcm(c.decode_acm(master, effect, tmp))
            fade = min(len(samples), round(rate * c.EFFECT_FADE_SECONDS))
            for i in range(fade):
                samples[-fade + i] = round(samples[-fade + i] * (fade - i) / fade)
            c.write(rel, c.leveled(c.wav_bytes(samples.tobytes(), rate), target))
            effects[kind] = len(lines) - 1  # The engine indexes the rows after the header.
            lines.append('FalloutShrine%s\tMisc\t%s' % (kind.capitalize(), rel))
    c.write('txtdata\\sound\\effects.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))

    rows = ['shrine\twhat\tdiablo\ttext\teffect']
    for shrine, (diablo, name, kind, messages) in enumerate(SHRINES):
        rows.append('%d\tname\t%s Shrine\t%s\t%d' % (shrine, diablo, name, effects[kind]))
        rows += ['%d\tmessage\t%s\t%s\t-1' % (shrine, old, new) for old, new in messages]
        rows += ['%d\tresult\t%s\t%s\t-1' % (shrine, key, text) for key, text in RESULTS.get(diablo, {}).items()]
    for diablo, (name, use) in OBJECTS.items():
        rows.append('-1\tname\t%s\t%s\t-1' % (diablo, name))
        if use:
            rows.append('-1\tuse\t%s\t%s\t-1' % (diablo, use))
    rows.append('-1\tuse\tMurky Pool expired\tYour senses return to normal.\t-1')
    rows.append('-1\tuse\tFountain of Tears limited\tThe bitter water tests your limits. One attribute changes.\t-1')
    rows.append('-1\tuse\tFountain of Tears unchanged\tThe water tastes of tears. Nothing changes.\t-1')
    c.write('txtdata\\fallout\\shrines.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))
    print('shrines: %d types, sounds %s' % (len(SHRINES), ', '.join('%s %s' % kv for kv in SOUNDS.items())))
