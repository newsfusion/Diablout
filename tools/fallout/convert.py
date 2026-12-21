#!/usr/bin/env python3
"""Builds the "fallout" DevilutionX mod from the user's own game files.

Reads Fallout 2 (fallout-gamedata/) and Diablo (DIABDAT.MPQ) and writes a loose
mod folder to userdata/mods/fallout/. Nothing generated here may be published.

Requires Pillow and ffmpeg (ffmpeg decodes Fallout's ACM audio).
"""
import array
import io
import math
import os
import random
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path[:0] = [HERE, os.path.join(ROOT, 'tools', 'asset-viewer')]

import d1gfx  # noqa: E402
import d1mpq  # noqa: E402
import f2dat  # noqa: E402
import frm  # noqa: E402
from PIL import Image, ImageFilter  # noqa: E402

GAMEDATA = os.path.join(ROOT, 'fallout-gamedata', 'english-game-data')
# Fallout's music lies loose beside the archives, not in them.
MUSIC_DIR = os.path.join(ROOT, 'fallout-gamedata', 'base-game-data', 'sound', 'music')
# Diablo track -> Fallout track. Levels 1-4 are the Temple of Trials, which plays Arroyo's music in Fallout 2.
MUSIC = {'music\\dlvla.wav': '17arroyo', 'music\\dlvlb.wav': '05raider', 'music\\dtowne.wav': '18modoc',
         'music\\dlvlc.wav': '24redd', 'music\\intake.wav': '14necro', 'music\\dlvld.wav': '08vats', 'music\\command.wav': '16follow'}
MENU_WINDS = ('wind1', 'wind2')
MUSIC_PEAK = 24000  # Fallout's music is mastered low (peaks 10000-14000 of 32767); this brings it to Diablo's loudness (about -20 dBFS RMS).
DEMO = os.environ.get('DIABLOUT_DEMO') == '1'
ARCHIVE = os.path.join(ROOT, 'spawn.mpq' if DEMO else 'DIABDAT.MPQ')
PROFILE = os.path.join(ROOT, 'userdata-demo' if DEMO else 'userdata')
if DEMO:
    MUSIC = {path: track for path, track in MUSIC.items() if track in ('17arroyo', '18modoc')}
MOD_FINAL = os.path.join(PROFILE, 'mods', 'fallout')
MOD = MOD_FINAL + '.tmp'  # Moved into place only after a complete run.
TXT = os.path.join(ROOT, 'src', 'assets', 'txtdata')

HERO = 'hmjmps'  # Male player in the vault jumpsuit: the outfit with all weapon sets.

# Diablo direction (S, SW, W, NW, N, NE, E, SE) -> Fallout direction
# (NE, E, SE, SW, W, NW). Fallout has no straight north or south.
DIR_MAP = [3, 3, 4, 5, 0, 0, 1, 2]

# Diablo weapon letter -> Fallout weapon letter.
WEAPONS = {'n': 'a', 'u': 'a', 's': 'd', 'd': 'd', 'b': 'h', 'm': 'e', 'h': 'e', 'a': 'f', 't': 'g'}
MELEE = {'a': 'aq', 'd': 'dg', 'e': 'eg', 'f': 'fg', 'g': 'gf'}
# Fallout animation code in a gun's proto -> (letter of the hero's sprite set in Diablo, Fallout weapon letter). Every gun is a bow
# to Diablo; the engine (FalloutWeaponChar) loads the set of the gun in hand instead of the bow's, txtdata/fallout/guns.tsv says which.
# Sets other than the pistol's are built from the bow's files (frame counts, action frame, width).
GUN_SETS = {5: ('b', 'h'), 6: ('c', 'i'), 7: ('r', 'j'), 8: ('g', 'k'), 9: ('o', 'l'), 10: ('x', 'm')}
GUN_LETTERS = 'hijklm'  # Fallout's gun sets: aim ('h') then single shot ('j').
# Fallout damage type in a gun's proto -> its bullet: missile file, head and tail color, length behind and ahead of the center, thickness.
# Others keep the yellow tracer of Diablo's arrow slot. The stable colors have no green: plasma is a pale blue bolt.
# Fallout's damage types by number (proto field), as the engine reads them from guns.tsv (fallout_combat.cpp: which special death a kill shows).
DAMAGE_TYPES = ['normal', 'laser', 'fire', 'plasma', 'electrical', 'emp', 'explosion']
TRACERS = {1: ('flaser', (255, 120, 100), (200, 20, 20), 12, 4, 1), 3: ('fplasma', (235, 245, 255), (120, 160, 230), 4, 3, 3)}

CANVAS_H = 96
FEET_MARGIN = 8  # Rows below the feet in Diablo's player sprites.

SHOT_SOUND = 'waa1xxx1'  # 10mm pistol: sound code 'A' in its proto.
HIT_SOUND = 'hmxxxxao'
DEATH_SOUND = 'hmxxxxbf'  # The clearest scream; 'ba' is mostly the body falling.
STEP_SOUND = 'footstep'
STEP_SECONDS = 0.25  # The first footfall of four (over after about 0.15 s).
# Diablo effect id -> (Fallout effect, longest as a multiple of the Diablo sound's length). Each is
# raised or lowered to the loudness of the Diablo sound it replaces (`matched`).
# Door and container letters are the sound codes in the protos of the art the objects wear:
# `wdoor3` (doors) and `chest1` are code C (wood), `footlkr1` and `ammobox1` are D; Diablo has one chest sound.
EFFECT_SOUNDS = {
    'DoorOpen': ('sodoorsc', 1.5),
    'DoorClose': ('scdoorsc', 1.5),
    'ChestOpen': ('iocntnrc', 1.5),     # Also mushroom patches and quest containers.
    'Sarcophagus': ('sodoorsc', 1.5),   # The wooden coffin's lid creaks off.
    'OperateLever': ('toggle', 1.5),    # Knife switch; Diablo also plays it when a crucified skeleton crumbles.
    'TriggerTrap': ('sprtrap', 2),      # Wall traps and trapped chests, at the trigger.
    'BarrelBreak': ('clank', 1.5),      # Metal drum.
    'BarrelExpload': ('who1xxx1', 1.5),  # Frag grenade (code O), the explosive drum.
    'OperateShrine': ('chimes', 1.5),
    'OperateShrine1': ('chimes1', 1.5),
    'OperateGoatShrine': ('chimes', 1.5),
    'OperateFountain': ('puddle', 1.5),
    'GrabItem': ('ipickup1', 1.5),
    'MenuMove': ('butin1', 1.5),
    'MenuSelect': ('menubut1', 1.5),
    'ItemPotion': ('beer', 1.5),        # Drinking a potion (Stimpak, Nuka-Cola) and putting one away: a bottle.
    'ItemSword': ('clang', .8),         # The shield block (StartPlrBlock) and putting a blade away: metal on metal.
    'ReadBook': ('monitor', 1.5),       # Books are manuals and the lecterns' books: a terminal beep.
    'ItemScroll': ('skeywip1', 1.5),    # Holodisk, also when used.
    # Magic is technology (D4): casting switches a device on, the bolts are flames, sparks and arcs.
    'CastSpell': ('pwrswtch', 1.5),
    'CastSkill': ('pwrswtch', 1.5),
    'CastFire': ('pwrswtch', 1.5),  # Cast sound of most spells (StoneCurse, ManaShield, Golem, ...), not only fire ones.
    'CastLightning': ('zapper', 1.5),
    'CastHealing': ('chemica1', 1),     # The chem lab's bubbling.
    'SpellFirebolt': ('flare', 1.5),    # Also wall traps and monsters.
    'SpellLightning': ('electri1', 1.2),
    'SpellChargedBolt': ('zapper1', 1.5),
    # These are sound slots, not the names of the learned skills. Several are shared
    # by monsters and traps. gear.sounds handles SpellPortal with the shaft hatch.
    'SpellEnd': ('toggle', 1.5),
    'SpellRepair': ('fixstill', 1.5),
    'SpellAcid': ('steam', 1.5),
    'SpellAcid1': ('steam1', 1.5),
    'SpellPuddle': ('puddle1', 1.5),
    'SpellApocalypse': ('whp1xxx1', 1.5),
    'SpellBloodStar': ('zapper', 1.5),
    'SpellBloodStarHit': ('electri1', 1.2),
    'SpellBoneSpirit': ('mechpump', 1.5),
    'SpellBoneSpiritHit': ('clank1', 1.5),
    'SpellDoomSerpents': ('mechpum1', 1.5),
    'SpellLightningHit': ('zapper1', 1.2),
    'SpellElemental': ('electric', 1.5),  # Both attack drone and teleporter.
    'SpellEtherealize': ('pwrswtch', 1.5),
    'SpellFireHit': ('flrtrap', 1),
    'SpellFlameWave': ('flamethr', 1.5),
    'SpellFireWall': ('flamethr', 1),
    'SpellInferno': ('flamethr', 1.5),
    'SpellGolem': ('pwrarmor', 1.5),
    'SpellGuardian': ('mechpump', 1.5),
    'SpellHolyBolt': ('geiger', 1.5),
    'SpellInfravision': ('monitor', 1.5),
    'SpellInvisibility': ('skeywip1', 1.5),
    'SpellManaShield': ('electric', 1.5),
    'SpellNova': ('whq1xxx1', 1.5),     # Fallout's pulse grenade.
    'SpellResurrect': ('pwrarmor', 1.5),
    'SpellStoneCurse': ('coolant', 1.5),
    'SpellTrapDisarm': ('toggle', 1.5),
    'SpellTeleport': ('zapper', 1.5),
}
# Every `Item*` sound that is not a ground flip plays when an item goes into the inventory or a slot: those become
# Fallout's put-down, except those that also mean something else: ItemSword is the shield block (StartPlrBlock), ItemPotion
# and ItemScroll play when one is used (UseInvItem). All three get their own Fallout sounds above.
# Gold has one sound for dropping and picking up, below.
STORE_SOUND = 'iputdown'
INVENTORY_SKIP = {'ItemGold', 'ItemSword', 'ItemPotion', 'ItemScroll'}
# Items landing on the ground: Fallout's handling sounds, named after the kind of item. The other flips stay Diablo's, Fallout
# has nothing for paper, glass or flesh. Caps rattle like the metal they are: Fallout's ring of lock picks and keys.
DROP_SOUNDS = {'ItemGold': 'pickkeys', 'ItemBowFlip': 'pistol', 'ItemSwordFlip': 'knife', 'ItemAxeFlip': 'sledge', 'ItemStaffFlip': 'spear', 'ItemArmorFlip': 'mtlarmor',
               'ItemLeatherFlip': 'ltharmor', 'ItemShieldFlip': 'tanks', 'ItemRockFlip': 'rock', 'ItemRingFlip': 'ammo'}
# `loudness` of all of them: a little under the put-down (about 8000, but much shorter). Not `matched`: d1mpq decrypts
# uncompressed files such as these wrongly past their first 4 KB, so Diablo's sound is no measure.
DROP_LOUDNESS = 5500
HIT_LINES = {'Warrior68', 'Warrior69', 'Warrior69b', 'Warrior70', 'Warrior71'}


def write(rel, data):
    path = os.path.join(MOD, *rel.lower().split('\\'))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


# Two of the stable colors are the automap's Pip-Boy greens (engine `FalloutAutomapColor`/`FalloutAutomapPalette`, which
# repaint them in every level palette): the first steps of the light blue and red ramps, which lighting never darkens onto.
# No mod art may use them; `unreserved` moves Diablo pixels kept in mod art one step down their ramp.
RESERVED = (128, 136)
STABLE = [i for i in range(128, 256) if i not in RESERVED]


def unreserved(px):
    return [p + 1 if p in RESERVED else p for p in px]


# The Map of the Stars still uses the reserved colors. All affected missiles are replaced.
UNRESERVED_FILES = ['items\\map\\mapzdoom.cel']


def unreserved_sprite(data, cl2):
    """A CEL/CL2 file (one frame list or a group list) with its reserved pixels moved down a step, patched in place."""
    out = bytearray(data)
    u32 = lambda o: struct.unpack_from('<I', data, o)[0]
    n = u32(0)
    starts = [0] if n * 4 + 8 <= len(data) and u32(n * 4 + 4) == len(data) else [u32(i * 4) for i in range(n // 4)]
    frames = set()
    for g in starts:
        count = u32(g)
        frames.update((g + u32(g + 4 + 4 * i), g + u32(g + 8 + 4 * i)) for i in range(count))
    for a, b in frames:
        i = a + (10 if struct.unpack_from('<H', data, a)[0] == 10 else 0)
        while i < b:
            c = data[i]
            i += 1
            if not cl2:
                raw = c if c < 0x80 else 0
            elif c < 0x80:
                raw = 0
            elif 256 - c > 65:
                raw = 1  # Fill: one color byte.
            else:
                raw = 256 - c
            for j in range(i, i + raw):
                if out[j] in RESERVED:
                    out[j] += 1
            i += raw
    return bytes(out)


def convert_unreserved(mpq):
    for rel in UNRESERVED_FILES:
        write(rel, unreserved_sprite(mpq.read(rel), rel.endswith('.cl2')))


class ColorMap:
    """Maps Fallout palette indices to the colors Diablo keeps across all levels."""

    def __init__(self, f2pal, d1pal):
        stable = [0] + STABLE
        self.d1 = [tuple(d1pal[i * 3:i * 3 + 3]) for i in range(256)]
        self.stable = stable
        self.table = [self.nearest(c) for c in f2pal]

    def nearest(self, rgb):
        def dist(i):
            c = self.d1[i]
            return 2 * (c[0] - rgb[0]) ** 2 + 4 * (c[1] - rgb[1]) ** 2 + 3 * (c[2] - rgb[2]) ** 2
        return min(self.stable, key=dist)


class Canvas:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = [None] * (w * h)

    def blit(self, fr, x, y, cmap):
        """Returns the number of opaque pixels that fell outside the canvas."""
        lost = 0
        for j in range(fr.h):
            for i in range(fr.w):
                p = fr.px[j * fr.w + i]
                dx, dy = x + i, y + j
                if p and 0 <= dx < self.w and 0 <= dy < self.h:
                    self.px[dy * self.w + dx] = cmap[p]
                elif p:
                    lost += 1
        return lost

    def rows_bottom_up(self):
        for y in range(self.h - 1, -1, -1):
            yield self.px[y * self.w:(y + 1) * self.w]


def runs(row):
    """Yields (is_opaque, pixels) runs of one row."""
    i = 0
    while i < len(row):
        j = i
        opaque = row[i] is not None
        while j < len(row) and (row[j] is not None) == opaque:
            j += 1
        yield opaque, row[i:j]
        i = j


def encode_cl2_frame(canvas):
    out = bytearray(struct.pack('<5H', 10, 0, 0, 0, 0))
    for row in canvas.rows_bottom_up():
        for opaque, pixels in runs(row):
            while pixels:
                if opaque:
                    chunk, pixels = pixels[:65], pixels[65:]
                    out.append(256 - len(chunk))
                    out += bytes(chunk)
                else:
                    n = min(len(pixels), 127)
                    out.append(n)
                    pixels = pixels[n:]
    return bytes(out)


def encode_cel_frame(canvas):
    out = bytearray(struct.pack('<5H', 10, 0, 0, 0, 0))
    for row in canvas.rows_bottom_up():
        for opaque, pixels in runs(row):
            while pixels:
                if opaque:
                    chunk, pixels = pixels[:127], pixels[127:]
                    out.append(len(chunk))
                    out += bytes(chunk)
                else:
                    n = min(len(pixels), 128)
                    out.append(256 - n)
                    pixels = pixels[n:]
    return bytes(out)


def build_group(frames):
    """A CEL/CL2 frame list: count, offsets (count + 1), frame data."""
    header = 4 + 4 * (len(frames) + 1)
    out = bytearray(struct.pack('<I', len(frames)))
    pos = header
    for f in frames:
        out += struct.pack('<I', pos)
        pos += len(f)
    out += struct.pack('<I', pos)
    for f in frames:
        out += f
    return bytes(out)


def build_cl2(groups):
    table = 4 * len(groups)
    blobs = [build_group(g) for g in groups]
    out = bytearray()
    pos = table
    for b in blobs:
        out += struct.pack('<I', pos)
        pos += len(b)
    for b in blobs:
        out += b
    return bytes(out)


def split_cel(data):
    n = struct.unpack_from('<I', data, 0)[0]
    off = struct.unpack_from('<%dI' % (n + 1), data, 4)
    return [data[off[i]:off[i + 1]] for i in range(n)]


class Critter:
    def __init__(self, dat, name=HERO):
        self.dat = dat
        self.name = name
        self.cache = {}

    def load(self, code):
        """Returns (frames per direction, action frame, shift per direction)."""
        if code in self.cache:
            return self.cache[code]
        base = 'art/critters/%s%s' % (self.name, code)
        if base + '.frm' in self.dat.entries:
            f = frm.Frm(self.dat.read(base + '.frm'))
            result = (f.dirs, f.action, f.shift)
        else:
            dirs, shift, action = [], [], 0
            for d in range(6):
                f = frm.Frm(self.dat.read('%s.fr%d' % (base, d)))
                dirs.append(f.dirs[0])
                shift.append(f.shift[0])
                action = f.action
            result = (dirs, action, shift)
        self.cache[code] = result
        return result


def despeckled(f):
    """A hero frame without stray pixels: opaque pixels with no other within two pixels. Some Fallout frames carry one far off
    the figure (hmjmps's knife stand, 66 px right of him), which would make every frame of the animation wide."""
    key = f  # The frame itself (hashed by identity): the cache keeps it alive, so no other frame can take its place.
    if key not in _CLEAN:
        clean = f
        if f.w and f.h:
            mask = Image.new('L', (f.w + 4, f.h + 4))  # PIL leaves a filter's border rows as they are: pad them.
            mask.paste(Image.frombytes('L', (f.w, f.h), bytes(255 if p else 0 for p in f.px)), (2, 2))
            near = mask.filter(ImageFilter.Kernel((5, 5), [1] * 12 + [0] + [1] * 12, 24)).crop((2, 2, f.w + 2, f.h + 2)).tobytes()
            if any(p and not n for p, n in zip(f.px, near)):
                clean = frm.Frame(f.w, f.h, f.ox, f.oy, bytes(p if n else 0 for p, n in zip(f.px, near)))
        _CLEAN[key] = (clean, Image.frombytes('L', (f.w, f.h), bytes(clean.px)).getbbox() if f.w and f.h else None)
    return _CLEAN[key][0]


def opaque_box(f):
    """(x0, y0, x1, y1) of a Fallout frame's opaque pixels without strays (despeckled), x1 and y1 past the last, or None."""
    despeckled(f)
    return _CLEAN[f][1]


_CLEAN = {}  # Frame -> (despeckled frame, box); emptied for each Sprites (one outfit), see Sprites.__init__.


def placed(dirs, shift, walk, base=None):
    """Per direction: list of (frame, x, y) with the x/y of the frame's bottom center."""
    out = []
    for d, frames in enumerate(dirs):
        x, y = shift[d]
        pts = []
        for f in frames:
            x += f.ox
            y += f.oy
            pts.append((f, x, y))
        if walk and len(pts) > 1:
            # The engine moves the hero between tiles, so take out Fallout's own travel.
            x0, y0 = pts[0][1], pts[0][2]
            n = len(pts)
            dx, dy = (pts[-1][1] - x0) / (n - 1), (pts[-1][2] - y0) / (n - 1)
            bx, by = base[d] if base else (0, 0)  # Same origin as the stand animation.
            pts = [(f, bx + round(px - x0 - i * dx), by + round(py - y0 - i * dy)) for i, (f, px, py) in enumerate(pts)]
        out.append(pts)
    return out


def retime(count, sources, action_src, action_dst):
    """Picks `count` source indices, with action_dst landing on action_src."""
    last = sources - 1
    picks = []
    for i in range(count):
        if action_dst is None:
            picks.append(min(last, i * sources // count))
        elif i <= action_dst:
            picks.append(round(i * action_src / max(1, action_dst)))
        else:
            span = max(1, count - 1 - action_dst)
            picks.append(min(last, action_src + round((i - action_dst) * (last - action_src) / span)))
    return picks


class Sprites:
    def __init__(self, mpq, critter, cmap, reference=None):
        """reference: the jumpsuit's Critter, for action frames another look's file lacks."""
        self.mpq, self.critter, self.cmap, self.reference = mpq, critter, cmap, reference
        self.cache = {}
        _CLEAN.clear()  # The frames of the outfit before are done with; keeping them would only hold memory.

    def anim_source(self, f2w, anim):
        """Returns (fallout codes joined in sequence, is_walk)."""
        if anim in ('as', 'st'):
            return [f2w + 'a'], False
        if anim in ('aw', 'wl'):
            return [f2w + 'b'], True
        if anim == 'at':
            return ([f2w + 'h', f2w + ('k' if f2w in 'il' else 'j')] if f2w in GUN_LETTERS else [MELEE[f2w]]), False
        if anim == 'kick':
            return ['ar'], False
        if anim == 'ht':
            return ['ao'], False
        if anim == 'bl':
            return (['an'] if f2w == 'a' else [f2w + 'e']), False
        if anim == 'fm':
            return ['as'], False  # Throwing a grenade (gear.py: every "Fire" spell is one). Fallout throws with empty hands only.
        if anim in ('lm', 'qm'):
            return ['al'], False
        if anim == 'dt':
            return ['ba'], False
        raise ValueError(anim)

    def action_of(self, f2w, anim, codes):
        if anim not in ('at', 'kick'):
            return None
        total = 0
        for code in codes[:-1]:
            total += len(self.critter.load(code)[0][0])
        dirs, action, _ = self.critter.load(codes[-1])
        if action == 0 and self.reference is not None:
            action = self.reference.load(codes[-1])[1]  # hanpwr's pistol shot has none: the jumpsuit's (same frame count).
        if action == 0:
            action = len(dirs[0]) // 2
        return total + action

    def picked(self, f2w, anim, count, action_dst):
        """Per Fallout direction the placed frames (frame, x, y of its bottom center from the feet) and the ones Diablo's count picks."""
        codes, walk = self.anim_source(f2w, anim)
        if any(not self.exists(c) for c in codes):
            codes = ['aa'] if anim in ('as', 'st') else codes
        tracks = [[] for _ in range(6)]
        for code in codes:
            dirs, _, shift = self.critter.load(code)
            base = self.critter.load(f2w + 'a')[2] if walk else None
            for d, pts in enumerate(placed(dirs, shift, walk, base)):
                tracks[d] += pts
        src_action = self.action_of(f2w, anim, codes)
        picks = {fd: retime(count, len(tracks[fd]), src_action, action_dst if src_action is not None else None) for fd in set(DIR_MAP)}
        return tracks, picks

    def extent(self, f2w, anim, count, action_dst):
        """How far the drawn pixels reach from the feet: (left, right, up, down), each >= 0, over the frames that are used."""
        tracks, picks = self.picked(f2w, anim, count, action_dst)
        left = right = up = down = 0
        for fd, indices in picks.items():
            for i in indices:
                f, x, y = tracks[fd][i]
                box = opaque_box(f)
                if box is None:
                    continue
                x0, y0 = x - f.w // 2, y - f.h
                left, right = max(left, -(x0 + box[0])), max(right, x0 + box[2])
                up, down = max(up, -(y0 + box[1])), max(down, y0 + box[3])
        return left, right, up, down

    def build(self, f2w, anim, width, count, action_dst, margin=FEET_MARGIN):
        """The CL2 file and the number of opaque pixels cut off by the frame (looks.py makes the frames big enough for none)."""
        key = (f2w, anim, width, count, action_dst, margin)
        if key in self.cache:
            return self.cache[key]
        tracks, picks = self.picked(f2w, anim, count, action_dst)
        groups = []
        # Taller looks (power armor, a sledge over the head) get taller frames: the engine draws from the bottom up.
        height = max([CANVAS_H - FEET_MARGIN] + [-(y - f.h + box[1]) for fd in picks for i in picks[fd] for f, x, y in [tracks[fd][i]]
                                                 for box in [opaque_box(f)] if box]) + margin
        cx, cy = width // 2, height - margin
        lost = 0
        for fd in DIR_MAP:
            pts = tracks[fd]
            frames = []
            for i in picks[fd]:
                f, x, y = pts[i]
                c = Canvas(width, height)
                lost += c.blit(despeckled(f), cx + x - f.w // 2, cy + y - f.h, self.cmap)
                frames.append(encode_cl2_frame(c))
            groups.append(frames)
        data = build_cl2(groups), lost
        self.cache[key] = data
        return data

    def aim_frame(self, f2w, count, action_dst):
        """First frame of a gun attack ('at') with the gun up: the first that shows the shot ('j'). The last frames of the aim
        ('h') are up too, but stand some pixels off the shot's frames."""
        codes, _ = self.anim_source(f2w, 'at')
        raise_end = len(self.critter.load(codes[0])[0][0])
        sources = sum(len(self.critter.load(code)[0][0]) for code in codes)
        picks = retime(count, sources, self.action_of(f2w, 'at', codes), action_dst)
        return next(i for i, pick in enumerate(picks) if pick >= raise_end)

    def exists(self, code):
        base = 'art/critters/%s%s' % (self.critter.name, code)
        return base + '.frm' in self.critter.dat.entries or base + '.fr0' in self.critter.dat.entries


def read_tsv(rel):
    with open(os.path.join(TXT, rel), encoding='utf-8', newline='') as f:
        return f.read()


def action_frames():
    rows = dict(line.split('\t') for line in read_tsv('classes/warrior/animations.tsv').split('\n')[1:] if line)
    def key(w):
        return {'n': 'unarmed', 'u': 'unarmedShield', 's': 'sword', 'd': 'swordShield', 'b': 'bow',
                'm': 'mace', 'h': 'maceShield', 'a': 'axe', 't': 'staff'}[w]
    return {w: int(rows[key(w) + 'ActionFrame']) - 1 for w in WEAPONS}


def player_sets(guns):
    """Diablo weapon letter -> (Fallout letter, Diablo letter of the original files that give frame counts and width)."""
    sets = {w: (f2w, w) for w, f2w in WEAPONS.items()}
    sets.update({GUN_SETS[g['anim']][0]: (GUN_SETS[g['anim']][1], 'b') for g in guns if GUN_SETS[g['anim']][0] not in sets})
    return sets


# Diablo animation -> its key in txtdata/classes/warrior/sprites.tsv, which gives the engine the frame width (bow: the bow's attack).
SPRITE_KEYS = {'as': 'stand', 'st': 'stand', 'aw': 'walk', 'wl': 'walk', 'at': 'attack', 'ht': 'swHit', 'bl': 'block', 'lm': 'lightning',
               'fm': 'fire', 'qm': 'magic', 'dt': 'death'}


def player_files(mpq, guns):
    """(Diablo weapon letter, Fallout letter, animation, sprites.tsv key, frame count, action frame) of every Warrior file. Frame counts
    and action frames come from Diablo's light armor files (the same for every armor)."""
    actions = action_frames()
    out = []
    for w, (f2w, src) in player_sets(guns).items():
        for anim in ('as', 'st', 'aw', 'wl', 'at', 'ht', 'bl', 'lm', 'fm', 'qm', 'dt'):
            original_rel = 'plrgfx\\warrior\\wl%s\\wl%s%s.cl2' % (src, src, anim)
            if not mpq.has_file(original_rel):
                continue
            original = mpq.read(original_rel)
            first = struct.unpack_from('<I', original, 0)[0]
            count = struct.unpack_from('<I', original, first)[0]
            key = 'bow' if anim == 'at' and src == 'b' else SPRITE_KEYS[anim]
            out.append((w, f2w, anim, key, count, actions[src] if anim == 'at' else None))
    return out


def measure_player(mpq, critter, guns, reference=None):
    """Per sprites.tsv key: how far one outfit's pixels reach from the feet (left, right, up, down)."""
    sprites = Sprites(mpq, critter, None, reference)
    out = {}
    for _, f2w, anim, key, count, action in player_files(mpq, guns):
        reach = sprites.extent(f2w, anim, count, action)
        out[key] = tuple(max(a, b) for a, b in zip(out.get(key, (0, 0, 0, 0)), reach))
    return out


def convert_player(mpq, critter, cmap, guns, look='l', reference=None, widths=None, margin=FEET_MARGIN):
    """The Warrior's sprites in one Fallout outfit (looks.py): plrgfx\\warrior\\w<look><weapon>\\, frames `widths[key]` wide with
    the feet `margin` rows above the bottom. Returns the number of files, per gun set (aim frame, frames), and per file the opaque
    pixels the frames cut off."""
    sprites = Sprites(mpq, critter, cmap, reference)
    # Match the Warrior's casting action frame, regardless of the weapon in hand.
    kick, cut = sprites.build('a', 'kick', 160, 20, 13, margin)
    if cut:
        raise ValueError('clipped kick: ' + look)
    write('plrgfx\\warrior\\kick%s.cl2' % look, kick)
    written = 0
    aims = {}
    lost = {}
    for w, f2w, anim, key, count, action in player_files(mpq, guns):
        width = widths[key] if widths else (96 if key in ('stand', 'walk', 'bow', 'swHit', 'block', 'lightning', 'fire', 'magic') else 128)
        rel = 'plrgfx\\warrior\\w%s%s\\w%s%s%s.cl2' % (look, w, look, w, anim)
        data, cut = sprites.build(f2w, anim, width, count, action, margin)
        write(rel, data)
        written += 1
        if cut:
            lost[rel] = cut
        if anim == 'at' and f2w in GUN_LETTERS:
            # For the engine (FalloutAimedSprite): while the attack button is held, the gun stays up between shots; from this
            # frame of the attack on the gun is up, the frames before it (the raise) show the last frame (aimed, after the
            # recoil) instead. The aim frame must come before the bow's action frame (the shot).
            aims[w] = (sprites.aim_frame(f2w, count, action), count)
    return written, aims, lost


def fit_frame(fr, f2pal, cmap, width, height, bottom=None, box=None):
    """Scales a Fallout item picture into a Diablo frame, keeping its proportions."""
    scale = min(1.0, width / fr.w, height / fr.h)
    if box:
        scale = min(scale, box / max(fr.w, fr.h))
    w, h = max(1, round(fr.w * scale)), max(1, round(fr.h * scale))
    rgba = Image.new('RGBA', (fr.w, fr.h))
    rgba.putdata([(0, 0, 0, 0) if p == 0 else f2pal[p] + (255,) for p in fr.px])
    rgba = rgba.resize((w, h), Image.LANCZOS if scale < 1 else Image.NEAREST)
    canvas = Canvas(width, height)
    x0 = (width - w) // 2
    y0 = (height - h) // 2 if bottom is None else bottom - h
    for y in range(h):
        for x in range(w):
            r, g, b, a = rgba.getpixel((x, y))
            if a >= 128 and 0 <= y0 + y < height:
                canvas.px[(y0 + y) * width + x0 + x] = cmap.nearest((r, g, b))
    return canvas


def convert_bullet(mpq, cmap, rel='missiles\\arrows.cl2', head=(255, 255, 200), tail=(230, 170, 50), behind=6, ahead=2, thickness=2):
    """The arrow missile becomes a short yellow tracer, Fallout's bullets have no art. With other colors and sizes the
    same 16 directions make the tracers of energy guns (TRACERS), drawn by the engine in place of the arrow (FalloutGunTracer)."""
    original = mpq.read('missiles\\arrows.cl2')
    frames = d1gfx.decode_sprite(original, True, 96)[0]
    bright = cmap.nearest(head)
    tail = cmap.nearest(tail)
    out = []
    for d, (w, h, _, mask) in enumerate(frames):
        points = [(x, y) for y in range(h) for x in range(w) if mask[y * w + x]]
        mx = sum(p[0] for p in points) / len(points)
        my = sum(p[1] for p in points) / len(points)
        angle = math.pi / 2 + d * math.pi / 8
        dx, dy = math.cos(angle), math.sin(angle) / 2
        canvas = Canvas(w, h)
        for t in range(-behind, ahead + 1):
            color = bright if t >= -1 else tail
            for ox, oy in {1: [(0, 0)], 2: [(0, 0), (0, 1)]}.get(thickness, [(0, 0), (0, 1), (1, 0), (1, 1), (-1, 0), (-1, 1)]):
                x, y = round(mx + dx * t) + ox, round(my + dy * t) + oy
                if 0 <= x < w and 0 <= y < h:
                    canvas.px[y * w + x] = color
        out.append(encode_cl2_frame(canvas))
    write(rel, build_group(out))


def decode_acm(master, name, tmp, seconds=None, src=None, folder='sound/sfx'):
    """An ACM sound as WAV, from the archive (`folder`, e.g. sound/speech/sulik) or, with `src`, from a loose file (music).

    Many sound effects and all speech files say two channels in their header but hold one: read as stereo they
    play an octave high at double speed (each sample alternates, the interleaved stream is the smooth one).
    Fallout plays them as mono, so archive sounds are always read as mono.
    """
    dst = os.path.join(tmp, name + '.wav')
    effect = src is None
    if effect:
        src = os.path.join(tmp, name + '.acm')
        with open(src, 'wb') as f:
            f.write(master.read('%s/%s.acm' % (folder, name)))
    # Fatal only: at the end of a long file ffmpeg's ACM decoder reports errors while draining, after the last sample.
    # Short effects trip ffmpeg's decode error rate limit although their samples are fine.
    subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'fatal', '-y', '-max_error_rate', '1', '-f', 'acm', '-i', src]
                   + ['-c:a', 'pcm_s16le', '-bitexact', dst], check=True)
    with open(dst, 'rb') as f:
        data = f.read()
    with wave.open(io.BytesIO(data)) as w:
        rate, channels = w.getframerate(), w.getnchannels()
        samples = w.readframes(w.getnframes())
    if effect:
        channels = 1
    if seconds:
        samples = samples[:round(seconds * rate) * channels * 2]
    return wav_bytes(samples, rate, channels)


def wav_bytes(samples, rate, channels=1):
    out = io.BytesIO()
    with wave.open(out, 'wb') as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(samples)
    return out.getvalue()


def pcm(data):
    """Samples of a WAV as signed 16 bit values (Diablo's own sounds are partly 8 bit unsigned), and its rate."""
    with wave.open(io.BytesIO(data)) as w:
        raw, width, rate = w.readframes(w.getnframes()), w.getsampwidth(), w.getframerate()
        channels = w.getnchannels()
    if width == 1:
        values = array.array('h', ((b - 128) << 8 for b in raw))
    else:
        values = array.array('h', raw[:len(raw) // 2 * 2])
    return values[::channels], rate


def loudness(values):
    """RMS over the audible part (samples above -40 dBFS), so a short click and a long tail compare fairly."""
    loud = [v for v in values if abs(v) > 328]
    return math.sqrt(sum(v * v for v in loud) / len(loud)) if loud else 0


EFFECT_MIN_SECONDS = .5  # Never cut below this: Diablo's pick-up click lasts 0.04 s.
EFFECT_FADE_SECONDS = .008  # Every effect ends in this fade: some Fallout files stop loud and click.
# Diablo's 8 bit effects are mastered dense (RMS of the audible part near -6 dBFS). A Fallout effect may be
# driven this far past its peak; samples above EFFECT_KNEE are bent under full scale (tanh), quieter ones stay linear.
EFFECT_DRIVE = 3
EFFECT_KNEE = 20000


def soft_clip(v):
    a = abs(v)
    if a <= EFFECT_KNEE:
        return round(v)
    room = 32000 - EFFECT_KNEE
    bent = EFFECT_KNEE + room * math.tanh((a - EFFECT_KNEE) / room)
    return round(bent if v > 0 else -bent)


def sound_reference(mpq, path):
    # Shareware has MP3s and omits many effects. Use Fallout's own samples
    # at the same target level as item drops when there is no PCM reference.
    return None if DEMO else mpq.read(path)


def matched(data, reference, longest, drive=EFFECT_DRIVE):
    """A Fallout effect brought toward the loudness of the Diablo sound it replaces (at most `drive` times past
    its peak, soft-clipped above EFFECT_KNEE), cut to `longest` times the Diablo sound's length, faded out at the end.
    """
    if reference is None:
        return leveled(data, DROP_LOUDNESS)
    values, rate = pcm(data)
    ref, ref_rate = pcm(reference)
    limit = round(max(len(ref) / ref_rate * longest, EFFECT_MIN_SECONDS) * rate)
    values = values[:limit]
    fade = min(len(values), rate // 20 if len(values) == limit else round(rate * EFFECT_FADE_SECONDS))
    for i in range(fade):
        values[len(values) - fade + i] = round(values[len(values) - fade + i] * (fade - i) / fade)
    peak = max((abs(v) for v in values), default=0)
    if peak == 0:
        return wav_bytes(values.tobytes(), rate)
    gain = min(loudness(ref) / max(1, loudness(values)), drive * 32000 / peak)
    scaled = array.array('h', (soft_clip(v * gain) for v in values))
    return wav_bytes(scaled.tobytes(), rate)


def leveled(data, target):
    """A Fallout effect at a given `loudness`. Its gate lets more of a quiet file in as that gets louder, so the gain is searched."""
    values, rate = pcm(data)
    low, high = 0, EFFECT_DRIVE * 32000 / max(1, max(abs(v) for v in values))
    for _ in range(12):
        gain = (low + high) / 2
        scaled = array.array('h', (soft_clip(v * gain) for v in values))
        low, high = (gain, high) if loudness(scaled) < target else (low, gain)
    return wav_bytes(scaled.tobytes(), rate)


def normalize(data, peak=30000):
    """Raises a 16 bit WAV to the given peak: Fallout's sounds and music are mastered much quieter than Diablo's."""
    with wave.open(io.BytesIO(data)) as w:
        params = w.getparams()
        samples = array.array('h', w.readframes(w.getnframes()))
    gain = peak / max(1, max(abs(x) for x in samples))
    scaled = array.array('h', (max(-32768, min(32767, round(x * gain))) for x in samples))
    out = io.BytesIO()
    with wave.open(out, 'wb') as w:
        w.setparams(params)
        w.writeframes(scaled.tobytes())
    return out.getvalue()


def build_menu_music(master, tmp):
    """Seamless stereo wasteland wind loop (wind1/wind2) with irregular Geiger counter clicks (geiger.acm)."""
    sr = 22050

    def read_pcm(wav_bytes):
        with wave.open(io.BytesIO(wav_bytes), 'rb') as w:
            s = array.array('h')
            s.frombytes(w.readframes(w.getnframes()))
            return s, w.getnchannels(), w.getframerate()

    beds = []
    for name, fallback in zip(MENU_WINDS, ('gntlwind', 'gustwind')):
        src = os.path.join(MUSIC_DIR, name + '.acm')
        if os.path.isfile(src):
            data = decode_acm(None, name, tmp, src=src)
        else:
            # Minimal installations only have the two level tracks.
            data = decode_acm(master, fallback, tmp)
        samples, channels, rate = read_pcm(data)
        if rate != sr or channels not in (1, 2) or len(samples) < channels * sr * 2.4:
            sys.exit(f'unexpected wind sample: {name}')
        if channels == 1:
            mono = samples
            samples = array.array('h', [0]) * (len(mono) * 2)
            samples[::2] = samples[1::2] = mono
        beds.append(samples)

    geiger_pcm, g_ch, g_rate = read_pcm(decode_acm(master, 'geiger', tmp))
    if g_ch != 1 or g_rate != sr or not geiger_pcm:
        sys.exit(f'unexpected format for geiger: ch={g_ch} sr={g_rate}')
    geiger_pcm = geiger_pcm[:int(sr * 0.45)]
    g_peak = max(abs(x) for x in geiger_pcm) or 1

    # Alternate wind1 and wind2 across 8 segments with a 1.2 s cosine crossfade, wrapping the tail back to frame 0.
    fade = int(sr * 1.2)
    seq = [beds[i % 2] for i in range(8)]
    seg_frames = [len(seg) // 2 for seg in seq]
    total = sum(n - fade for n in seg_frames)
    left = array.array("d", [0.0]) * total
    right = array.array("d", [0.0]) * total

    pos = 0
    for seg, n in zip(seq, seg_frames):
        for i in range(n):
            if i < fade:
                w = 0.5 - 0.5 * math.cos(math.pi * i / fade)
            elif i >= n - fade:
                w = 0.5 - 0.5 * math.cos(math.pi * (n - i) / fade)
            else:
                w = 1.0
            idx = (pos + i) % total
            left[idx] += seg[2 * i] * w
            right[idx] += seg[2 * i + 1] * w
        pos = (pos + n - fade) % total

    # Gentle slow swell (2 full cycles over the loop so it wraps cleanly) and target wind RMS (~2000).
    rms = math.sqrt(sum(l * l + r * r for l, r in zip(left, right)) / (2 * total)) or 1.0
    wind_gain = 2000.0 / rms
    two_pi_cycles = 2.0 * math.pi * 2.0 / total
    for i in range(total):
        swell = 0.88 + 0.12 * math.sin(two_pi_cycles * i)
        g = wind_gain * swell
        left[i] *= g
        right[i] *= g

    # Irregular Geiger counter bursts and subtle ticks, deterministic across builds.
    rng = random.Random(1998)
    t = 1.2
    while t < total / sr - 1.5:
        full_burst = rng.random() < 0.45
        dur_s = rng.uniform(0.24, 0.44) if full_burst else rng.uniform(0.07, 0.15)
        length = min(len(geiger_pcm), int(sr * dur_s))
        out_fade = min(length, int(sr * 0.018))
        amp = (rng.uniform(7500, 11500) if full_burst else rng.uniform(4200, 7200)) / g_peak
        pan = rng.uniform(-0.3, 0.3)
        gl = amp * (1.0 - max(0.0, pan))
        gr = amp * (1.0 + min(0.0, pan))
        start = int(t * sr)
        for i in range(length):
            env = (length - i) / out_fade if i >= length - out_fade else 1.0
            s = geiger_pcm[i] * env
            idx = (start + i) % total
            left[idx] += s * gl
            right[idx] += s * gr
        # Occasional quick follow-up tick, otherwise a longer irregular pause.
        if rng.random() < 0.25 and t + 0.9 < total / sr - 1.5:
            t += rng.uniform(0.45, 0.85)
        else:
            t += rng.uniform(2.2, 5.6)

    out_pcm = array.array('h', [0]) * (2 * total)
    for i in range(total):
        out_pcm[2 * i] = max(-32767, min(32767, int(round(left[i]))))
        out_pcm[2 * i + 1] = max(-32767, min(32767, int(round(right[i]))))
    return wav_bytes(out_pcm.tobytes(), sr, 2)


def convert_music(master):
    """Fallout tracks under Diablo's file names. Require the complete soundtrack before installing the mod."""
    done = []
    with tempfile.TemporaryDirectory() as tmp:
        for rel, track in MUSIC.items():
            src = os.path.join(MUSIC_DIR, track + '.acm')
            if not os.path.isfile(src):
                sys.exit('missing Fallout music: ' + src)
            write(rel, normalize(decode_acm(None, track, tmp, src=src), MUSIC_PEAK))
            done.append(track)
        write('music\\dintro.wav', build_menu_music(master, tmp))
        done.append('dintro(wind+geiger)')
    print('music:', ', '.join(done) or 'none')


def silence(seconds=0.1):
    samples = b'\0\0' * round(22050 * seconds)
    fmt = struct.pack('<4sIHHIIHH', b'fmt ', 16, 1, 1, 22050, 44100, 2, 16)
    body = b'WAVE' + fmt + b'data' + struct.pack('<I', len(samples)) + samples
    return b'RIFF' + struct.pack('<I', len(body)) + body


METAL_DOORS = (('sfx\\items\\cropen.wav', 'sodoorsd', 'DoorOpen'),
               ('sfx\\items\\crclos.wav', 'scdoorsd', 'DoorClose'))


def convert_sounds(mpq, master):
    effects = {}
    for line in read_tsv('sound/effects.tsv').split('\n')[1:]:
        cols = line.rstrip('\r').split('\t')
        if len(cols) >= 3:
            effects[cols[0]] = cols[2]
    with tempfile.TemporaryDirectory() as tmp:
        shot = normalize(decode_acm(master, SHOT_SOUND, tmp))  # Peak 8900 as shipped: 6 dB under the music, Diablo's bow is 10 dB louder.
        hit = normalize(decode_acm(master, HIT_SOUND, tmp))
        death = normalize(decode_acm(master, DEATH_SOUND, tmp))
        step = decode_acm(master, STEP_SOUND, tmp, STEP_SECONDS)  # The clip holds four footfalls.
        swapped = 0
        for sid, (name, longest) in EFFECT_SOUNDS.items():
            path = effects[sid]
            write(path, matched(decode_acm(master, name, tmp), sound_reference(mpq, path), longest))
            swapped += 1
        # L2 steel doors use the two otherwise unused CryptDoor sound slots.
        for path, name, reference in METAL_DOORS:
            write(path, matched(decode_acm(master, name, tmp), sound_reference(mpq, effects[reference]), 1.5))
        stored = decode_acm(master, STORE_SOUND, tmp)
        for sid, path in effects.items():
            if sid in INVENTORY_SKIP or not sid.startswith('Item') or sid.endswith('Flip'):
                continue
            write(path, matched(stored, sound_reference(mpq, path), 1.5))
            swapped += 1
        for sid, name in DROP_SOUNDS.items():
            write(effects[sid], leveled(decode_acm(master, name, tmp), DROP_LOUDNESS))
            swapped += 1
    # The Fallout hero has no voice: every spoken warrior line goes silent.
    quiet = silence()
    voiced = 0
    for sid, path in effects.items():
        if sid.startswith('Warrior') and sid != 'WarriorDeath':
            write(path, hit if sid in HIT_LINES else quiet)
            voiced += 1
    write(effects['ShootBow'], shot)
    if 'ShootBow2' in effects:
        write(effects['ShootBow2'], shot)
    write(effects['Walk'], step)
    write(effects['WarriorDeath'], death)
    print('sounds: voice files', voiced, 'object and item sounds', swapped)


def sfx_ids():
    """SfxID names in the engine's order (Source/sound_effect_enums.h), up to LAST."""
    with open(os.path.join(ROOT, 'src', 'Source', 'sound_effect_enums.h')) as f:
        text = f.read()
    body = text[text.index('enum class SfxID'):]
    body = body[body.index('{') + 1:body.index('LAST')]
    body = re.sub(r'/\*.*?\*/', '', re.sub(r'//.*', '', body), flags=re.S)
    return [name.strip() for name in body.split(',') if name.strip()]


def convert_guns(mpq, master, cmap, guns):
    """What tells the Fallout guns apart besides their item rows: each gun's shot (the sound code in its proto, rows appended to
    effects.tsv past Diablo's own), its tracer and its sprite set, listed in txtdata/fallout/guns.tsv for the engine (fallout_mod.cpp)."""
    lines = [line.rstrip('\r') for line in read_tsv('sound/effects.tsv').split('\n') if line.strip()]
    # The engine indexes the rows by SfxID. Diablo's file stops short of the Hellfire ids: those rows come from the hf mod's
    # file (names and paths), and the guns past every SfxID. Of their flags only Stream stays: the others make sound_init
    # preload the files, which Diablo does not have (fatal); without them a Hellfire sound loads when it first plays.
    with open(os.path.join(ROOT, 'src', 'mods', 'hf', 'txtdata', 'sound', 'effects.tsv'), encoding='utf-8', newline='') as f:
        hellfire = [line.rstrip('\r') for line in f.read().split('\n')[1:] if line.strip()]
    ids = sfx_ids()
    assert [line.split('\t')[0] for line in hellfire] == ids, 'hf effects.tsv no longer follows SfxID'
    for line in hellfire[len(lines) - 1:]:
        sid, flags, path = line.split('\t')
        # The two metal door WAVs ship with our mod. Preload them like
        # DoorOpen/Close so neighboring doors can play concurrently.
        preload = sid in ('CryptDoorOpen', 'CryptDoorClose')
        mode = 'Misc' if preload else 'Stream' if 'Stream' in flags.split(',') else ''
        lines.append('%s\t%s\t%s' % (sid, mode, path))
    first = len(lines) - 1  # SfxID::LAST + 1.
    rows = ['name\tsprite\teffect\ttracer\tdamage\tbase']
    tracers = {}
    with tempfile.TemporaryDirectory() as tmp:
        for n, gun in enumerate(guns):
            path = 'sfx\\fallout\\gun%d.wav' % n
            write(path, normalize(decode_acm(master, 'wa%s1xxx1' % gun['sound'].lower(), tmp)))
            lines.append('FalloutGun%d\tMisc\t%s' % (n, path))
            tracer = TRACERS.get(gun['damage'])
            if tracer and tracer[0] not in tracers:
                name, head, tail, behind, ahead, thickness = tracer
                convert_bullet(mpq, cmap, 'missiles\\%s.cl2' % name, head, tail, behind, ahead, thickness)
                tracers[tracer[0]] = True
            rows.append('%s\t%s\t%d\t%s\t%s' % (gun['name'], GUN_SETS[gun['anim']][0], first + n, tracer[0] if tracer else '', DAMAGE_TYPES[gun['damage']]) + ('\t1' if gun['base'] else '\t0'))
    write('txtdata\\sound\\effects.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))
    write('txtdata\\fallout\\guns.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))
    print('guns:', ', '.join('%s %s/%s%s' % (g['name'], GUN_SETS[g['anim']][0], g['sound'], '/' + TRACERS[g['damage']][0] if g['damage'] in TRACERS else '') for g in guns))


def convert_tables():
    import gear
    import items
    lines = read_tsv('items/itemdat.tsv').split('\n')
    gear.patch_items(lines)
    items.patch_itemdat(lines)
    write('txtdata\\items\\itemdat.tsv', '\n'.join(lines).encode('utf-8'))

    loadout = {
        'skill': 'ItemRepair', 'spell': 'Null', 'spellLevel': '0', 'item0': 'IDI_ROGUE',
        'item1': 'IDI_HEAL', 'item2': 'IDI_HEAL', 'item3': 'IDI_NONE', 'item4': 'IDI_NONE', 'gold': '100',
    }
    text = 'Variable\tValue\n' + ''.join('%s\t%s\n' % kv for kv in loadout.items())
    write('txtdata\\classes\\warrior\\starting_loadout.tsv', text.encode('utf-8'))


def enable_in_ini():
    path = os.path.join(PROFILE, 'diablo.ini')
    text = ''
    if os.path.exists(path):
        with open(path, newline='') as f:
            text = f.read()
    if 'fallout=' in text:
        text = text.replace('fallout=0', 'fallout=1')
    elif '[Mods]' in text:
        text = text.replace('[Mods]', '[Mods]\nfallout=1', 1)
    else:
        text = '[Mods]\nfallout=1\n\n' + text
    with open(path, 'w', newline='') as f:
        f.write(text)


# Everything the converter reads besides the two games, relative to ROOT: globs, and folders taken whole. play.sh hashes the same.
STAMP_FILES = ('Diablout-Logo.png', 'Diablout-Gate.png', 'tools/fallout/*.py', 'tools/fallout/story.txt', 'tools/asset-viewer/d1gfx.py', 'tools/asset-viewer/d1mpq.py',
               'src/Source/sound_effect_enums.h', 'src/Source/tables/itemdat.h', 'src/mods/hf/txtdata/sound/effects.tsv',
               'src/assets/data/inv/objcurs-widths.txt', 'src/assets/data/*.clx')
STAMP_FOLDERS = ('src/assets/txtdata', 'src/assets/fonts')


def stamp():
    """SHA-256 of those files' contents, in byte order of their paths (hidden files left out), as play.sh computes it."""
    import glob
    import hashlib
    paths = [os.path.relpath(path, ROOT) for pattern in STAMP_FILES for path in glob.glob(os.path.join(ROOT, pattern))]
    for folder in STAMP_FOLDERS:
        for top, dirs, files in os.walk(os.path.join(ROOT, folder)):
            paths += [os.path.relpath(os.path.join(top, name), ROOT) for name in files if not name.startswith('.')]
    digest = hashlib.sha256()
    for path in sorted(set(paths), key=lambda p: p.encode()):
        with open(os.path.join(ROOT, path), 'rb') as source:
            digest.update(source.read())
    return digest.hexdigest()


def main():
    if shutil.which('ffmpeg') is None:
        sys.exit('ffmpeg not found (brew install ffmpeg)')
    for path, what in ((ARCHIVE, 'Diablo'), (os.path.join(GAMEDATA, 'master.dat'), 'Fallout 2 (fallout-gamedata/english-game-data/master.dat)'),
                       (os.path.join(GAMEDATA, 'critter.dat'), 'Fallout 2 (critter.dat)'), (MUSIC_DIR, "Fallout 2's music (fallout-gamedata/base-game-data/sound/music)")):
        if not os.path.exists(path):
            sys.exit('missing %s: %s' % (what, path))
    if os.path.isdir(MOD):
        shutil.rmtree(MOD)
    mpq = d1mpq.MpqArchive(ARCHIVE)
    critter = Critter(f2dat.Dat(os.path.join(GAMEDATA, 'critter.dat')))
    master = f2dat.Dat(os.path.join(GAMEDATA, 'master.dat'))
    f2pal = frm.load_pal(master.read('color.pal'))
    cmap = ColorMap(f2pal, mpq.read('levels\\towndata\\town.pal'))

    write('lua\\mods\\fallout\\init.lua', b'-- Fallout 2 assets in Diablo. Generated by tools/fallout/convert.py.\n')
    import items
    guns = items.gun_protos(master)
    import looks  # The Warrior's sprites, one set per Fallout outfit (armor look).
    looks.convert(cmap.table, guns)
    import level
    import props
    import town
    items.convert(mpq, master, critter.dat, f2pal, cmap)
    import ground
    ground.convert(mpq, master, critter.dat, f2pal, cmap)
    props.convert(mpq, master, f2pal, cmap)
    import ui
    ui.convert(mpq, master, f2pal)
    import fonts
    fonts.convert(master)
    import menus  # Menu fonts, level-up button, plus buttons; its sounds come after gear.sounds.
    menus.convert(mpq, master, f2pal)
    import cutscenes
    cutscenes.convert(master)
    for screen in cutscenes.SCREENS:
        palette = os.path.join(MOD, screen.replace('\\', '/') + '.pal')
        if os.path.getsize(palette) != 768:
            sys.exit('invalid loading screen palette: ' + palette)
    level.convert(mpq, master, f2pal)
    import catacombs
    if not DEMO:
        catacombs.convert(mpq, master, f2pal)
    import interiors
    import mines
    import vault
    interiors.convert(master, f2pal, cmap)
    import waterline
    waterline.convert(master, critter.dat, f2pal, cmap)
    if not DEMO:
        mines.convert(mpq, master, f2pal, cmap)
    if not DEMO:
        vault.convert(mpq, master, f2pal, cmap)
    town.convert(mpq, master, critter.dat, f2pal, cmap.table)
    convert_bullet(mpq, cmap)
    if not DEMO:  # Map of Doom is absent from shareware.
        convert_unreserved(mpq)
    import monsters  # Imports this module, so it cannot sit at the top.
    with tempfile.TemporaryDirectory() as tmp:
        monsters.convert(mpq, critter.dat, master, cmap.table, tmp)
    convert_sounds(mpq, master)
    import voices
    voices.convert(mpq, master)
    import ambience
    ambience.convert(master)
    convert_guns(mpq, master, cmap, guns)
    import rads  # Appends to the effects.tsv convert_guns wrote.
    rads.convert(master)
    import gear  # Grenades, chems, devices and skills in place of spells; also appends to effects.tsv.
    gear.convert(mpq, master, critter.dat, f2pal, cmap)
    import ability_fx
    ability_fx.convert(master, f2pal, cmap)
    gear.tables()
    gear.sounds(mpq, master)
    menus.sounds(mpq, master)  # Appends to the effects.tsv gear.sounds wrote.
    import shrines  # Names, messages and sounds of shrines and fountains; appends to the effects.tsv menus.sounds wrote.
    shrines.convert(master)
    import ammo  # Magazines, reserve, packs; reload sounds appended to the effects.tsv shrines.convert wrote.
    ammo.convert(master)
    looks.hero_media(master, critter.dat, f2pal)
    convert_music(master)
    convert_tables()
    # Missing gang sprites or metal door samples would break loading only
    # once the player reaches the buildings. Check before replacing the mod.
    required_assets = [
        *ability_fx.required_assets(),
        'ui_art/cursor.pcx', 'ui_art/fo_logo.clx', 'ui_art/fo_main.pcx', 'ui_art/fo_hero.pcx', 'ui_art/fo_title.pcx',
        'data/fallout/dialogs.clx', 'data/textslid.cel',
        'ui_art/fallout_heroes.clx', 'txtdata/fallout/herosounds.tsv',
        'sfx/fallout/female_hit.wav', 'sfx/fallout/female_death.wav',
        'txtdata/fallout/ambience.tsv', 'data/fallout/interiors.cel',
        'objects/vweapstnd.cel', 'objects/varmstand.cel', 'objects/lever.cel',
        *(f'objects/v{n}{name}.cel' for n in interiors.LABS for name in ('tnudem', 'tnudew', 'cauldren')),
        *(screen.replace('\\', '/') + ext for screen in cutscenes.SCREENS for ext in ('.cel', '.pal', 'w.clx')),
        *(track.replace('\\', '/') for track in MUSIC),
        'music/dintro.wav',
        'objects/clinictnudem.cel', 'objects/clinictnudew.cel',
        'txtdata/monsters/monstdat.tsv', 'txtdata/monsters/unique_monstdat.tsv',
        *(f'monsters/monsters/{rank}.trn' for rank in monsters.RANK_TINTS),
        'levels/l1data/l1.cel', 'levels/l1data/l1.min', 'levels/towndata/town.cel',
    ]
    if not DEMO:
        required_assets.extend([
            *(f'levels/l2data/l2_{n}.{ext}' for n in (6, 7, 8) for ext in ('min', 'cel')),
            *(f'levels/l4data/l4_{n}.{ext}' for n in (14, 15, 16) for ext in ('min', 'cel')),
            *(f'levels/{area}data/{area}.{ext}' for area in ('l3', 'l4') for ext in ('min', 'cel', 'til', 'sol')),
            *(f'levels/{area}data/{area}_{n}.pal' for area in ('l3', 'l4') for n in range(1, 5)),
            'levels/l3data/l3_containment.cel', 'levels/l3data/l3_containment.min', 'data/fallout/vaultlanding.cel', 'data/fallout/floor_details.cel', 'data/fallout/waterline.cel',
            'levels/l3data/l3_waste.cel', 'levels/l3data/l3_waste.min',
            'objects/l3doors.cel',
            'levels/l2data/l2.cel', 'levels/l2data/l2.min', 'levels/l2data/l2s.cel',
            'objects/l2doors.cel', 'sfx/items/cropen.wav', 'sfx/items/crclos.wav',
            'monsters/monsters/focreat.trn',
            *(f'monsters/clinic/voss{action}.cl2' for action in 'nwahd'),
            *(f'monsters/clinic/voss{action}{take}.wav' for action in 'ahd' for take in '12'),
            *(f'levels/l2data/l2_{n}.pal' for n in range(1, 6)),
        ])
    for monster in (() if DEMO else monsters.GANG_ART):
        prefix = 'monsters/' + monsters.gang_path(monster).replace('\\', '/')
        required_assets.extend(prefix + action + '.cl2' for action in 'nwahd')
        required_assets.extend(prefix + action + take + '.wav' for action in 'ahd' for take in '12')
    for required in (*required_assets, 'sfx/misc/bfire.wav', 'sfx/misc/walk1.wav', 'sfx/misc/dead.wav', 'sfx/warrior/warior69.wav', 'txtdata/fallout/guns.tsv', 'txtdata/fallout/deaths.tsv', 'txtdata/fallout/gunsets.tsv', 'txtdata/fallout/armorlooks.tsv', 'txtdata/fallout/heroframes.tsv', 'txtdata/classes/warrior/sprites.tsv',
                     'txtdata/fallout/radiation.tsv', 'txtdata/fallout/radmessages.tsv', 'txtdata/fallout/armors.tsv',
                     'txtdata/fallout/gearcursors.tsv', 'txtdata/fallout/ground.tsv', 'txtdata/fallout/groundlight.tsv', 'txtdata/fallout/groundsounds.tsv', 'txtdata/fallout/gossip.tsv', 'sfx/items/gold.wav', 'txtdata/fallout/skills.tsv', 'txtdata/fallout/robots.tsv', 'txtdata/fallout/gearsounds.tsv', 'txtdata/fallout/menusounds.tsv', 'txtdata/fallout/shrines.tsv', 'txtdata/fallout/ammo.tsv', 'txtdata/fallout/ammorules.tsv', 'data/fallout/levelup.clx', 'fonts/fallout/menu/46-00.clx', 'txtdata/spells/spelldat.tsv',
                     'txtdata/missiles/misdat.tsv', 'txtdata/missiles/missile_sprites.tsv', 'missiles/portal1.cl2', 'missiles/guard13.cl2',
                     'data/fallout/hud.clx', 'data/fallout/pouches.clx', 'txtdata/fallout/hud.tsv'):
        path = os.path.join(MOD, required)
        if not os.path.isfile(path) or not os.path.getsize(path):
            sys.exit('missing after conversion: ' + required)
    with open(os.path.join(MOD, 'stamp'), 'w') as out:  # play.sh converts again when the converter has changed since.
        out.write(stamp() + '\n')
    if os.path.isdir(MOD_FINAL):
        shutil.rmtree(MOD_FINAL)
    os.replace(MOD, MOD_FINAL)
    enable_in_ini()  # Only once the mod is complete.
    print('done:', MOD_FINAL)


if __name__ == '__main__':
    main()
