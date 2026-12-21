"""Replaces every Diablo monster with a Fallout 2 critter (sprites, sounds, names)."""
import csv
import io
import subprocess
import struct

import d1gfx
import convert as c

# Diablo monster asset -> Fallout critter. attack: Fallout animation codes, joined in sequence.
RANGED_RIFLE = ['jh', 'jj']
# Fallout factions follow Diablo's spawn ranges, so only monsters that make sense together share a level:
# ghouls and vermin above, raider gangs from level 5, cyber dogs and robots below, the Enclave base in Hell.
TABLE = {
    'zombie\\zombie': ('navgul', ['aq'], ['Feral Ghoul', 'Rotting Ghoul', 'Putrid Ghoul', 'Plague Ghoul']),
    'falspear\\phall': ('masrat', ['aq'], ['Rat', 'Plague Rat', 'Giant Rat', 'Razor Rat']),
    'falsword\\fall': ('mamrat', ['aq'], ['Mole Rat', 'Greater Mole Rat', 'Pig Rat', 'Mutated Mole Rat']),
    'skelaxe\\sklax': ('naghul', ['dg'], ['Ghoul', 'Ghoul Slasher', 'Burnt Ghoul', 'Ghoul Horror']),
    'skelbow\\sklbw': ('naghul', RANGED_RIFLE, ['Ghoul Gunner', 'Ghoul Rifleman', 'Burnt Ghoul Gunner', 'Ghoul Horror Gunner']),
    'skelsd\\sklsr': ('naglow', ['aq'], ['Glowing One', 'Glowing Elder', 'Burning One', 'Glowing Horror']),
    'scav\\scav': ('maantt', ['aq'], ['Giant Ant', 'Fire Ant', 'Soldier Ant', 'Queen Ant Drone']),
    'tsneak\\tsneak': ('magko2', ['aq'], ['Fire Gecko Lord']),
    'sneak\\sneak': ('magcko', ['aq'], ['Chameleon Gecko', 'Stalker Gecko', 'Unseen Gecko', 'Mirage Gecko']),
    'goatlord\\goatl': ('nmgang', ['dg'], ['Raider Khan']),
    'goatmace\\goat': ('nmgang', ['dg'], ['Jackal Raider', 'Viper Raider', 'Khan Raider', 'Night Raider']),
    'goatbow\\goatb': ('nmlthr', RANGED_RIFLE, ['Jackal Gunner', 'Viper Gunner', 'Khan Gunner', 'Night Gunner']),
    'bat\\bat': ('mafeye', ['aq'], ['Floating Eye', 'Eyebot', 'Night Raider Eyebot', 'Sentry Eye']),
    'acid\\acid': ('mascrp', ['aq'], ['Radscorpion', 'Black Radscorpion', 'Giant Radscorpion', 'Albino Radscorpion']),
    'sking\\sking': ('naglow', ['aq'], ['Set, the Ghoul King'], 1.5),
    'fatc\\fatc': ('mamtnt', ['aq'], ["Dr. Bleed's Creature"]),
    'fat\\fat': ('mathng', ['aq'], ['Floater', 'Centaur', 'Spore Beast', 'Mire Lurker']),
    'worm\\worm': ('mascp2', ['aq'], ['Radscorpion Hatchling', 'Burrower', 'Tunnel Scorpion', 'Devourer Scorpion']),
    'magma\\magma': ('mafire', ['aq'], ['Fire Geckoid', 'Molten Geckoid', 'Ash Geckoid', 'Lava Geckoid']),
    'rhino\\rhino': ('macybr', ['aq'], ['War Dog', 'Cyberdog', 'Cyber Hound', 'Cyber Reaper']),
    'demskel\\demskl': ('marobo', ['aq'], ['Old Robot']),
    'thin\\thin': ('marobt', ['lh', 'lk'], ['Tesla Bot', 'Storm Bot', 'Arc Bot', 'Maelstrom Bot']),
    'fireman\\firem': ('mafire', ['aq'], ['Incinerator', 'Flame Geckoid', 'Inferno Geckoid', 'Hell Geckoid']),
    'bigfall\\fallg': ('mamtn2', ['aq'], ['Mutant Brute']),
    'gargoyle\\gargo': ('marobo', ['aq'], ['Dormant Sentry', 'Sentry Bot', 'Hunter Bot', 'P-17 Sentry']),
    'mega\\mega': ('mamtn2', ['kj', 'kk'], ['Enclave Mutant', 'Mutant Flamer', 'Vortex Mutant', 'Mutant Colossus']),
    'snake\\snake': ('maclw2', ['aq'], ['Young Deathclaw', 'Deathclaw', 'Deathclaw Hunter', 'Deathclaw Matriarch']),
    'black\\black': ('hanpwr', ['aq'], ['Enclave Trooper', 'Enclave Guard', 'Enclave Sergeant', 'Enclave Commander']),
    'unrav\\unrav': ('navgul', ['aq'], ['Vault Ghoul', 'Feral Vault Ghoul', 'Pain Ghoul', 'Reality Ghoul']),
    'succ\\scbs': ('nmbrsr', RANGED_RIFLE, ['Enclave Agent', 'Enclave Operative', 'Enclave Assassin', 'Enclave Spectre']),
    'mage\\mage': ('narobe', ['aq'], ["Ward's Recruit", "Ward's Acolyte", "Ward's Elder", "Ward's Preacher"]),
    'golem\\golem': ('marobo', ['aq'], ['Robot Sentry']),
    'diablo\\diablo': ('maboss', ['aq'], ['Frank Horrigan']),
    'darkmage\\dmage': ('narobe', ['aq'], ['The Dark Prophet']),
}
UNIQUE_NAMES = {
    'The Butcher': "Dr. Bleed's Creature",
    'Skeleton King': 'Set, the Ghoul King',
    'Arch-Bishop Lazarus': 'Reverend Ward',
    'Gharbad the Weak': 'Twitch',
    'Snotspill': 'Ratchet',
    'Zhar the Mad': 'Dr. Mercer',
    'Lachdanan': 'Sergeant Cole',
    'Warlord of Blood': 'Colonel Briggs',
    'Red Vex': 'Agent Scarlet',
    'Black Jade': 'Agent Onyx',
}
# Separate art and voices for the four gangs. Keep the two base animation
# schedules, so the engine's melee/ranged actions and saved type IDs still fit.
GANG_ART = {
    'MT_BGOATMC': ('nfmaxx', ['dg']),
    'MT_BGOATBW': ('hflthr', RANGED_RIFLE),
    'MT_RGOATMC': ('nmrgng', ['dg']),
    'MT_RGOATBW': ('hmmaxx', RANGED_RIFLE),
    'MT_GGOATMC': ('hmmetl', ['dg']),
    'MT_GGOATBW': ('hfcmbt', RANGED_RIFLE),
}


def gang_path(monster):
    return 'gangs\\' + monster[3:].lower()


# (type, name, HP before the single-player halving, AI, damage range).
# A chief with a small escort, plus one independent specialist per level.
ENCOUNTERS = (
    (('NZOMBIE', 'Old Radjaw', 32, 'Zombie', 2, 5),
     ('RFALLSP', 'Silo Rat', 18, 'Fallen', 1, 4)),
    (('TSKELAX', 'Cinder, the Pit Boss', 74, 'SkeletonMelee', 4, 9),
     ('WSKELBW', 'Deadeye Doyle', 42, 'SkeletonRanged', 2, 5)),
    (('GZOMBIE', 'Vault 12 Runaway', 118, 'Zombie', 6, 13),
     ('TSKELBW', 'Half-Life Hal', 74, 'SkeletonRanged', 3, 7)),
    (('RSKELAX', 'Slag, the Grave Digger', 154, 'SkeletonMelee', 7, 14),
     ('RSKELBW', 'Geiger Jack', 106, 'SkeletonRanged', 4, 9)),
    (('NGOATMC', 'Jawbone, Jackal Chief', 190, 'GoatMelee', 8, 15),
     ('NGOATBW', 'Lucky Brass', 124, 'GoatRanged', 4, 10)),
    (('BGOATMC', 'Rattler, Viper Queen', 234, 'GoatMelee', 9, 17),
     ('BGOATBW', 'Switchblade Sal', 152, 'GoatRanged', 5, 11)),
    (('RGOATMC', 'Red Hank, Khan Captain', 282, 'GoatMelee', 11, 20),
     ('RGOATBW', 'Longshot Lou', 182, 'GoatRanged', 6, 13)),
    (('GGOATMC', 'Iron Vic, Night Marshal', 350, 'GoatMelee', 13, 23),
     ('GGOATBW', 'Blackout Belle', 218, 'GoatRanged', 7, 15)),
)
RANK_TINTS = {'fochief': (1.65, 1.26, .56), 'foace': (.65, 1.18, 1.85)}

# Recolors for named monsters, applied inside the shared palette range 128-255.
UNIQUE_TINTS = [(1.5, 0.55, 0.5), (0.55, 1.4, 0.6), (0.6, 0.75, 1.6), (1.4, 1.2, 0.45), (1.3, 0.6, 1.35)]
WALK_CODES = ['ab', 'aa']
HIT_CODES = ['ao', 'an', 'aa']
DEATH_CODES = ['ba', 'bo', 'bb', 'be']
# Fallout 2's knockdown and death animations, art code 'b' + a letter in the order of its ANIM_FALL_BACK ... ANIM_FALL_FRONT_BLOOD
# (the 'r' codes are their single last frames).
DEATH_ART = {'ba': 'falls back', 'bb': 'falls forward', 'bc': 'bad landing', 'bd': 'big hole', 'be': 'charred body',
             'bf': 'chunks of flesh', 'bg': 'riddled (dancing autofire)', 'bh': 'electrified', 'bi': 'sliced in half',
             'bj': 'burned to nothing', 'bk': 'electrified to nothing', 'bl': 'exploded', 'bm': 'melted', 'bn': 'fire dance',
             'bo': 'falls back, bleeding', 'bp': 'falls forward, bleeding'}
# The engine's special deaths (fallout_combat.hpp FalloutDeathKind, by name) -> Fallout codes in order of preference. A critter
# with none of them dies its regular death (DEATH_CODES). Each is retimed to the frame count of Diablo's death file, so the
# corpse (the last frame) and a death saved half way fit either file.
SPECIAL_DEATHS = (('critical', ['bd', 'bg', 'bf']), ('laser', ['bi', 'bj']), ('plasma', ['bm']), ('fire', ['bn', 'be', 'bj']),
                  ('electric', ['bh', 'bk']), ('explosion', ['bl', 'bf']))
# Special deaths fly further than Diablo's frame holds (a body falling towards the viewer, chunks): their frames grow by up to
# these many pixels at each side, above and below the feet (Art.build_grown); where the last frame would still lose more than
# CLIPPED of its pixels, that direction plays the regular death instead.
GROW_SIDE, GROW_TOP, GROW_BELOW = 64, 48, 64
# The engine outlines a monster under the mouse only up to this frame width (clx_render.cpp MaxOutlineSpriteWidth 253: a wider
# frame overflows its row buffer).
MAX_WIDTH = 252
CLIPPED = 0.1
STAND_CODES = ['aa']
GUN_SOUND = 'waa1xxx1'
VOICE_PEAK = 22000


class Art:
    """One critter's animations, by Fallout code."""

    def __init__(self, dat, name):
        self.critter = c.Critter(dat, name)
        self.name = name

    def has(self, code):
        base = 'art/critters/%s%s' % (self.name, code)
        return base + '.frm' in self.critter.dat.entries or base + '.fr0' in self.critter.dat.entries

    def first(self, codes):
        for code in codes:
            if self.has(code):
                return code
        return None

    def build(self, codes, walk, count, width, height, feet, action_dst, cmap, scale=1):
        """Encodes the codes (played in sequence) as an 8-direction CL2."""
        frames = self.frames(codes, walk, count, action_dst)
        return c.build_cl2(self.encoded(frames, width, height, width // 2, feet, cmap, scale)[0])

    def build_grown(self, codes, count, width, height, feet, cmap, scale, fallback):
        """A special death: Diablo's frame grown at the sides, above and below the feet until the Fallout art fits (up to
        GROW_SIDE/GROW_TOP/GROW_BELOW, at most MAX_WIDTH wide), so a body falling towards the viewer or flying chunks are not cut off. Returns the CL2 and
        the rows added below the feet (the engine draws the frames that much lower). A direction whose last frame still loses
        more than CLIPPED of its pixels plays the fallback (the regular death) in the same frame."""
        frames = self.frames(codes, False, count, None)
        left = right = top = below = 0
        for direction in frames:
            for f, x, y in direction:
                left = max(left, (f.w // 2 - x) * scale - width // 2)
                right = max(right, (x - f.w // 2 + f.w) * scale - (width - width // 2))
                top = max(top, (f.h - y) * scale - feet)
                below = max(below, y * scale - (height - 1 - feet))
        side = max(0, min(GROW_SIDE, int(max(0, left, right) + 1), (MAX_WIDTH - width) // 2))
        top = min(GROW_TOP, int(max(0, top) + 1))
        below = min(GROW_BELOW, int(max(0, below) + 1))
        w, h, cx, cy = width + 2 * side, height + top + below, width // 2 + side, feet + top
        groups, lost = self.encoded(frames, w, h, cx, cy, cmap, scale)
        clipped = [d for d in range(len(groups)) if lost[d] > CLIPPED]
        if clipped:
            regular = self.encoded(self.frames(fallback, False, count, None), w, h, cx, cy, cmap, scale)[0]
            for d in clipped:
                groups[d] = regular[d]
        return c.build_cl2(groups), below, clipped, (w, h)

    def frames(self, codes, walk, count, action_dst):
        """Per Diablo direction the retimed (frame, x, y) of the codes, x/y of the frame's bottom center from the feet."""
        tracks = [[] for _ in range(6)]
        total = 0
        action = 0
        for code in codes:
            dirs, act, shift = self.critter.load(code)
            base = self.critter.load(STAND_CODES[0])[2] if walk and self.has(STAND_CODES[0]) else None
            if code == codes[-1]:
                action = total + (act or len(dirs[0]) // 2)
            total += len(dirs[0])
            for d, pts in enumerate(c.placed(dirs, shift, walk, base)):
                tracks[d] += pts
        out = []
        for fd in c.DIR_MAP:
            pts = tracks[fd]
            act = min(action, len(pts) - 1)
            out.append([pts[i] for i in c.retime(count, len(pts), act, action_dst)])
        return out

    @staticmethod
    def encoded(frames, width, height, cx, cy, cmap, scale):
        """Encoded CL2 frames per direction, and per direction the share of its last frame's pixels outside the frame."""
        groups, lost = [], []
        for direction in frames:
            encoded = []
            share = 0
            for f, x, y in direction:
                canvas = c.Canvas(width, height)
                outside = canvas.blit(f, cx + x - f.w // 2, cy + y - f.h, cmap)
                share = outside / max(1, sum(1 for p in f.px if p))
                encoded.append(c.encode_cl2_frame(scaled(canvas, scale, cx, cy)))
            groups.append(encoded)
            lost.append(share)
        return groups, lost


def scaled(canvas, scale, cx, cy):
    """Nearest-neighbor enlargement about the feet point."""
    if scale == 1:
        return canvas
    out = c.Canvas(canvas.w, canvas.h)
    for y in range(out.h):
        for x in range(out.w):
            sx, sy = int(cx + (x - cx) / scale), int(cy + (y - cy) / scale)
            if 0 <= sx < out.w and 0 <= sy < out.h:
                out.px[y * out.w + x] = canvas.px[sy * out.w + sx]
    return out


def feet_row(mpq, rel, width):
    groups = d1gfx.decode_sprite(mpq.read(rel), True, width)
    w, h, _, mask = groups[0][0]
    return h, max(y for y in range(h) if any(mask[y * w:(y + 1) * w]))


class Sounds:
    def __init__(self, master, tmp):
        self.master, self.tmp, self.cache = master, tmp, {}

    def get(self, name):
        if name not in self.cache:
            data = None
            if 'sound/sfx/%s.acm' % name in self.master.entries:
                try:
                    data = c.normalize(c.decode_acm(self.master, name, self.tmp), VOICE_PEAK)
                except (subprocess.CalledProcessError, ValueError):
                    data = None
            self.cache[name] = data
        return self.cache[name]

    def voice(self, critter, codes, fallback=True):
        """The critter's own sound, or a generic human one for people without their own; without fallback None, not silence."""
        prefixes = [critter]
        if critter.startswith(('nm', 'ha', 'hm', 'na')):
            prefixes.append('hmxxxx')
        if critter.startswith(('nf', 'hf')):
            prefixes += ['hfxxxx', 'hmxxxx']
        for prefix in prefixes:
            for code in codes:
                data = self.get(prefix + code)
                if data:
                    return data
        return c.silence() if fallback else None


def convert(mpq, crit_dat, master, cmap, tmp):
    rows_text = c.read_tsv('monsters/monstdat.tsv')
    reader = list(csv.DictReader(io.StringIO(rows_text), delimiter='\t'))
    sounds = Sounds(master, tmp)
    written = 0
    deaths = ['asset\tkind\tcode\tframes\twidth\tbelow']
    jobs = [(suffix, suffix, critter, attack, size) for suffix, (critter, attack, _, *size) in TABLE.items()]
    for monster, (critter, attack) in GANG_ART.items():
        template = next(r['assetsSuffix'] for r in reader if r['_monster_id'] == monster)
        jobs.append((template, gang_path(monster), critter, attack, []))
    # The unused satyr slot has no retail graphics. Match the archer's timing and width.
    jobs.append(('goatbow\\goatb', 'clinic\\voss', 'nmlabb', ['hh', 'hj'], []))
    for suffix, dest, critter, attack, size in jobs:
        rows = [r for r in reader if r['assetsSuffix'] == suffix]
        if not rows:
            continue
        if not mpq.has_file('monsters\\%sn.cl2' % suffix):
            continue  # Hellfire or unused monster, not in this game's data.
        art = Art(crit_dat, critter)
        row = rows[0]
        width = int(row['width'])
        attack = [a for a in attack if art.has(a)] or [art.first(['aq', 'aa'])]
        hit, death, walk = art.first(HIT_CODES), art.first(DEATH_CODES), art.first(WALK_CODES)
        h, bottom = feet_row(mpq, 'monsters\\%sn.cl2' % suffix, width)
        # Only lightweight opponents with a non-bloody fall and recovery.
        if (suffix.split('\\')[0] in ('zombie', 'falspear', 'falsword', 'skelaxe', 'skelbow', 'skelsd',
                                      'scav', 'sneak', 'goatmace', 'goatbow') or dest != suffix) and art.has('ba'):
            fall = art.frames(['ba'], False, 10, None)
            rise = art.frames(['cj'], False, 12, None) if art.has('cj') else [frames[::-1] for frames in fall]
            frames = [a + b for a, b in zip(fall, rise)]
            groups, _ = art.encoded(frames, 192, 160, 96, bottom + 120 - h, cmap, 1)
            c.write('monsters\\%s_down.cl2' % dest, c.build_cl2(groups))
        plan = {'n': (['aa'], False, None), 'w': ([walk], walk == 'ab', None),
                'a': (attack, False, int(row['animFrameNum']) - 1),
                'h': ([hit], False, None), 'd': ([death], False, None),
                's': (attack, False, max(0, int(row['animFrameNumSpecial'] or 1) - 1))}
        for letter, (codes, is_walk, action) in plan.items():
            rel = 'monsters\\%s%s.cl2' % (suffix, letter)
            if not mpq.has_file(rel):
                continue
            original = mpq.read(rel)
            first = struct.unpack_from('<I', original, 0)[0]
            count = struct.unpack_from('<I', original, first)[0]
            if letter == 'a' or letter == 's':
                action = min(action, count - 1)
            c.write(rel.replace(suffix, dest), art.build(codes, is_walk, count, width, h, bottom, action, cmap, size[0] if size else 1))
            written += 1
            if letter == 'd':
                deaths += special_deaths(art, sounds, critter, dest, death, count, width, h, bottom, cmap, size[0] if size else 1)

        ranged = any(a in ('jj', 'kj', 'kk', 'hj', 'lk') for a in attack)
        attack_wav = sounds.get(GUN_SOUND) if ranged else sounds.voice(critter, ['aq', 'ar', 'as'])
        if suffix in ('goatmace\\goat', 'goatbow\\goatb'):
            # Shared by men and women. Use the blade effect instead of the
            # male fallback grunt. Long guns have a distinct report.
            attack_wav = sounds.get('war1xxx1' if ranged else 'knife') or attack_wav
        sound_path = row['soundSuffix'] or suffix
        for letter, data in (('a', attack_wav), ('h', sounds.voice(critter, ['ao', 'ap', 'an'])),
                             ('d', sounds.voice(critter, ['ba', 'bb', 'bo', 'be'])), ('s', sounds.voice(critter, ['aa', 'aq']))):
            for n in '12':
                rel = 'monsters\\%s%s%s.wav' % (sound_path, letter, n)
                if c.DEMO or mpq.has_file(rel):
                    c.write(rel.replace(sound_path, dest) if dest != suffix else rel, data)
    print('monster sprites:', written, 'special deaths:', len(deaths) - 1)
    c.write('txtdata\\fallout\\deaths.tsv', ('\n'.join(deaths) + '\n').encode('utf-8'))
    patch_monstdat(rows_text, mpq)


def special_deaths(art, sounds, critter, dest, regular, count, width, h, bottom, cmap, scale):
    """Writes the special deaths a critter has (SPECIAL_DEATHS) as monsters\\<asset>_<code>.cl2 and .wav, in the frame count of
    Diablo's death file and a frame grown until the art fits (Art.build_grown), and returns their rows of
    txtdata/fallout/deaths.tsv: asset, kind, code, frames, frame width, rows below the feet (engine: fallout_combat.cpp)."""
    rows = []
    grown = {}
    for kind, codes in SPECIAL_DEATHS:
        code = art.first(codes)
        if code is None or code == regular:
            continue
        rel = 'monsters\\%s_%s' % (dest, code)
        if code not in grown:
            data, below, clipped, size = art.build_grown([code], count, width, h, bottom, cmap, scale, [regular])
            c.write(rel + '.cl2', data)
            grown[code] = (size[0], below)
            if clipped:
                print('  %s %s (%dx%d): regular death in directions %s, cut off still' % (dest, code, size[0], size[1], ','.join(map(str, clipped))))
            # The critter's own sound for this death, the generic human one for it, else the critter's regular death sound.
            special = sounds.voice(critter, [code], fallback=False)
            c.write(rel + '.wav', special if special else sounds.voice(critter, [d for d in DEATH_CODES if d != code]))
        rows.append('%s\t%s\t%s\t%d\t%d\t%d' % ((dest, kind, code, count) + grown[code]))
    return rows


def patch_monstdat(text, mpq):
    identity = bytes(range(256))
    lines = text.split('\n')
    head = lines[0].rstrip('\r').split('\t')
    suffix_at, name_at, trn_at, avail_at = head.index('assetsSuffix'), head.index('name'), head.index('trnFile'), head.index('availability')
    archer = next(line for line in lines if line.startswith('MT_NGOATBW\t')).rstrip('\r').split('\t')
    tier = {}
    max_damage = {'MT_XSKELSD': '12', 'MT_BGOATMC': '11'}
    for i, line in enumerate(lines[1:], 1):
        end = '\r' if line.endswith('\r') else ''
        row = line.rstrip('\r').split('\t')
        if len(row) != len(head) or row[suffix_at] not in TABLE:
            continue
        if row[0] == 'MT_LRDSAYTR':
            doctor = dict(zip(head, archer))
            doctor.update(_monster_id=row[0], name='Dr. Bleed', assetsSuffix='clinic\\voss',
                          availability='Never', ai='SkeletonRanged', abilityFlags='', level='3',
                          hitPointsMinimum='36', hitPointsMaximum='36', armorClass='12',
                          toHit='25', minDamage='1', maxDamage='3', exp='100', image='400')
            lines[i] = '\t'.join(doctor[key] for key in head) + end
            continue
        names = TABLE[row[suffix_at]][2]
        if row[avail_at] == 'Never' and len(names) > 1:
            continue  # Cut monsters must not use up the tier names.
        t = tier.get(row[suffix_at], 0)
        tier[row[suffix_at]] = t + 1
        row[name_at] = names[min(t, len(names) - 1)]
        if row[0] in max_damage:
            row[head.index('maxDamage')] = max_damage[row[0]]
        if row[0] in GANG_ART:
            row[suffix_at] = gang_path(row[0])
            row[head.index('soundSuffix')] = ''
        if row[trn_at]:
            # The Night Raiders paint their salvaged eye blue to match the repair bench.
            trn = tint_trn(mpq.read('levels\\l1data\\l1_1.pal'), (.55, 1.28, 2.45)) if row[0] == 'MT_GLOOM' else identity
            c.write('monsters\\%s.trn' % row[trn_at], trn)
        lines[i] = '\t'.join(row) + end
    c.write('txtdata\\monsters\\monstdat.tsv', '\n'.join(lines).encode('utf-8'))
    patch_uniques(mpq)


def tint_trn(pal, tint):
    """Maps each shared color to the closest shared color of its tinted self."""
    trn = bytearray(range(256))
    shared = [tuple(pal[i * 3:i * 3 + 3]) for i in range(256)]
    for i in range(128, 256):
        want = [min(255, v * t) for v, t in zip(shared[i], tint)]
        trn[i] = min(c.STABLE, key=lambda k: sum((a - b) ** 2 for a, b in zip(shared[k], want)))
    return bytes(trn)


def patch_uniques(mpq):
    pal = mpq.read('levels\\l1data\\l1_1.pal')
    lines = c.read_tsv('monsters/unique_monstdat.tsv').split('\n')
    hp = lines[0].split('\t').index('maxHp')
    seen = 0
    for i, line in enumerate(lines[1:], 1):
        end = '\r' if line.endswith('\r') else ''
        cols = line.rstrip('\r').split('\t')
        if len(cols) <= 2:
            continue
        cols[1] = UNIQUE_NAMES.get(cols[1], cols[1])
        if cols[0] == 'MT_CLEAVER':
            cols[hp] = '200'  # PrepareUniqueMonst halves this to 100 in single player.
        if cols[2]:
            # genrl is shared with other bosses. Keep the mutant's original palette.
            if cols[0] == 'MT_CLEAVER':
                cols[2] = 'focreat'
                trn = bytes(range(256))
            else:
                trn = tint_trn(pal, UNIQUE_TINTS[seen % len(UNIQUE_TINTS)])
            c.write('monsters\\monsters\\%s.trn' % cols[2], trn)
            seen += 1
        lines[i] = '\t'.join(cols) + end
    for trn, tint in RANK_TINTS.items():
        c.write('monsters\\monsters\\%s.trn' % trn, tint_trn(pal, tint))
    if len(ENCOUNTERS) != 8 or any(len(pair) != 2 for pair in ENCOUNTERS):
        raise ValueError('Expected one chief and one specialist on each level 1–8')
    for depth, pair in enumerate(ENCOUNTERS, 1):
        for trn, (base, name, hp, ai, lo, hi) in zip(('fochief', 'foace'), pair):
            row = ['MT_' + base, name, trn, depth, hp, ai, min(3, depth // 2), lo, hi,
                   0, 0, 0, 0, 0, 0, '', 'Leashed' if trn == 'fochief' else 'None', 0, 0, '']
            lines.append('\t'.join(map(str, row)))
    lines = [line for line in lines if line.strip()] + ['']
    assert len(lines) - 2 <= 255  # Save format stores unique index + 1 in one byte.
    c.write('txtdata\\monsters\\unique_monstdat.tsv', '\n'.join(lines).encode('utf-8'))
