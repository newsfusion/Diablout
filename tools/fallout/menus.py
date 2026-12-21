"""Menus and the level-up button in Fallout's look (engine: src/Source/fallout_menu.cpp).

Menu fonts: the front end (main menu, settings, hero creation and selection, load dialog) and the in-game game menu
draw their text in Fallout's fonts, `fonts\\fallout\\menu\\<size>-00.clx`, one sheet per Diablo size (`FONTS`): the
small size takes the dialog font `font1.aaf`, the middle ones `font3.aaf` (the interface's capitals), the big ones
`font4.aaf` (the capitals of Fallout's own main menu), all at their own size. The worn texture of the big fonts stays:
AAF levels from `CORE` are the glyph's core (index `fonts.INK`, 192), the levels from `SOFT` below it a second ink
(`SOFT_INK`, 200). The engine colors both (FalloutDialogColors with style Menu): green, the selected entry bright.

Sounds (`SOUNDS`): leaving a menu is Fallout's button release, a new level Fallout's level-up fanfare. Rows appended
to the mod's effects.tsv (after gear.sounds), named in `txtdata\\fallout\\menusounds.tsv`. Moving and confirming are
Fallout's already (convert.EFFECT_SOUNDS MenuMove, MenuSelect).

Level-up button (`data\\fallout\\levelup.clx`, normal and pressed): black plus on green at Diablo's original size.
The character panel's plus buttons (`data\\charbut.cel` frames 1-8, frame 0 stays Diablo's) are metal plates
with a bright green plus on a dark screen: unspent points stand out.
"""
import os
import tempfile

from PIL import Image, ImageDraw

import fonts
import panels

# Diablo font size -> (Fallout font, AAF level of the core, AAF level of the soft ink or None).
FONTS = {
    12: ('font1.aaf', fonts.INK_LEVEL, None),
    22: ('font3.aaf', 5, 3),
    24: ('font3.aaf', 5, 3),
    30: ('font4.aaf', 5, 3),
    42: ('font4.aaf', 5, 3),
    46: ('font4.aaf', 5, 3),
}
SOFT_INK = 200  # Second ink of the menu sheets (Diablo's font ramp 192-207: the engine maps 192-199 and 200-207 apart).

# effects.tsv row -> (name in menusounds.tsv, Fallout sound, flags, Diablo sound to match in loudness or None: peak).
SOUNDS = (
    ('FalloutMenuBack', 'back', 'butout1', 'Misc,Ui', 'sfx\\items\\titlslct.wav'),
    ('FalloutLevelUp', 'levelup', 'levelup', 'Misc', None),
)
LEVELUP_PEAK = 24000

PLUS = (41, 22)                # Character panel button, as Diablo's charbut.cel frames 1-8.


# Latin-1 letters with an accent -> their base capital (for the capitals-only fonts).
ACCENTED = {**{c: 'A' for c in 'ÀÁÂÃÄÅàáâãäå'}, 'Ç': 'C', 'ç': 'C', **{c: 'E' for c in 'ÈÉÊËèéêë'},
            **{c: 'I' for c in 'ÌÍÎÏìíîï'}, 'Ñ': 'N', 'ñ': 'N', **{c: 'O' for c in 'ÒÓÔÕÖØòóôõöø'},
            **{c: 'U' for c in 'ÙÚÛÜùúûü'}, 'Ý': 'Y', 'ý': 'Y', 'ÿ': 'Y'}


ACCENT_LEVEL = 4  # AAF level of an accent row kept above a capital.


def accent_capital(height, base, accented):
    """A capital with its accent: the accent rows of Fallout's own accented glyph (above its first blank row; Fallout
    draws them on a small letter) over the base capital squeezed into the rows below."""
    bw, bh, brows = base
    aw, ah, arows = accented
    top = [y for y, r in enumerate(arows) if not any(r)]
    if not top or top[0] == 0:
        return None
    accent = [r for r in arows[:top[0]] if max(r) >= ACCENT_LEVEL]  # Only the accent's core: the capital stays tall.
    if not accent:
        return None
    body = height - len(accent) - 1
    if body < bh // 2:
        return None
    brows = [[0] * bw] * (height - bh) + list(brows)  # In the cell.
    squeezed = [brows[min(height - 1, int((y + .5) * height / body))] for y in range(body)]
    w = max(bw, aw)
    pad = (w - aw) // 2
    rows = [[0] * pad + list(r) + [0] * (w - pad - aw) for r in accent] + [[0] * w]
    rows += [list(r) + [0] * (w - bw) for r in squeezed]
    return w, height, rows


def capitals_only(font):
    """`font3`/`font4` draw a-z as capitals, but their accented letters (also the capitals, 192-221) small: every
    accented letter becomes its base capital with Fallout's accent above (ä, Ä -> A with dots). ß has no capital form:
    Diablo's glyph stands in (width 0)."""
    height, gap, space, glyphs = font
    if glyphs[ord('a')][2] != glyphs[ord('A')][2]:
        return font
    glyphs = list(glyphs)
    for char, base in ACCENTED.items():
        own = glyphs[ord(char)]
        if own[0] <= 0:
            own = glyphs[ord(char.upper())] if ord(char.upper()) < 256 else own
        made = accent_capital(height, glyphs[ord(base)], own) if own[0] > 0 else None
        if made:
            glyphs[ord(char)] = made
    glyphs[223] = (0, glyphs[223][1], [])
    return height, gap, space, glyphs


def font_sheets(master):
    import convert as c
    cache = {}
    for size, (name, core, soft) in FONTS.items():
        if name not in cache:
            cache[name] = capitals_only(fonts.aaf(master.read(name)))
        c.write('fonts\\fallout\\menu\\%d-00.clx' % size,
                fonts.font_sheet(cache[name], size, 1, core, (soft, SOFT_INK) if soft else None))


def sounds(mpq, master):
    """Appends the rows to the mod's effects.tsv (after gear.sounds) and names them in menusounds.tsv."""
    import convert as c
    path = os.path.join(c.MOD, 'txtdata', 'sound', 'effects.tsv')
    with open(path, encoding='utf-8', newline='') as f:
        lines = f.read().rstrip('\n').split('\n')
    rows = ['name\teffect']
    with tempfile.TemporaryDirectory() as tmp:
        for row, name, effect, flags, reference in SOUNDS:
            if 'sound/sfx/%s.acm' % effect not in master.entries:
                raise SystemExit('menus: no sound ' + effect)
            wav = c.decode_acm(master, effect, tmp)
            wav = c.matched(wav, c.sound_reference(mpq, reference), 1.5) if reference else c.normalize(wav, LEVELUP_PEAK)
            rel = 'sfx\\fallout\\menu_%s.wav' % name
            c.write(rel, wav)
            rows.append('%s\t%d' % (name, len(lines) - 1))
            lines.append('%s\t%s\t%s' % (row, flags, rel))
    c.write('txtdata\\sound\\effects.tsv', ('\n'.join(lines) + '\n').encode('utf-8'))
    c.write('txtdata\\fallout\\menusounds.tsv', ('\n'.join(rows) + '\n').encode('utf-8'))


# ------------------------------------------------------------------------------------------------------------- pictures

def badge(pressed):
    """Match the original LevelButtonRect. Use only the two stable HUD greens and black."""
    w, h = PLUS
    img = Image.new('P', PLUS, 0)
    draw = ImageDraw.Draw(img)
    light, dark = (136, 128) if pressed else (128, 136)
    draw.rectangle((1, 1, w - 2, h - 2), fill=dark)
    draw.rectangle((1, 1, w - 3, h - 3), fill=light)
    x, y = w // 2 + pressed, h // 2 - 1 + pressed
    draw.rectangle((x - 7, y - 2, x + 7, y + 2), fill=0)
    draw.rectangle((x - 2, y - 7, x + 2, y + 7), fill=0)
    return w, h, img.tobytes(), bytes([1]) * (w * h)


def plus_button(art, metal, k, pressed):
    """RGBA plus button of the character panel and its index classes."""
    w, h = PLUS
    img = panels.plate_button(metal, PLUS, pressed, (60 + 45 * k, 120))
    x0, y0, x1, y1 = 5, 4, w - 5, h - 4
    p = img.load()
    for y in range(y0, y1):
        for x in range(x0, x1):
            p[x, y] = (0, 0, 0, 255)
    panels.outline(img, (x0 - 1, y0 - 1, x1 + 1, y1 + 1), (20, 18, 14))
    # Fallout's plus (art/intrface/plus.frm) is a two pixel cross with a dark rim; drawn here at the screen's height.
    ink = panels.GREENS[136] if pressed else panels.GREENS[128]
    cx, cy = w // 2 + (1 if pressed else 0), (y0 + y1) // 2 + (1 if pressed else 0)
    arm = (y1 - y0) // 2 - 1
    for y in range(cy - arm, cy + arm):
        for x in range(cx - arm, cx + arm):
            if cx - 1 <= x <= cx or cy - 1 <= y <= cy:
                p[x, y] = (*ink, 255)
    classes = ['green' if x0 <= i % w < x1 and y0 <= i // w < y1 else 'any' for i in range(w * h)]
    return img, classes


def pictures(mpq, master, f2pal):
    import convert as c
    import d1gfx
    import ui
    art = panels.Art(master, f2pal)
    pal = panels.with_greens(d1gfx.load_pal(mpq.read('levels\\l1data\\l1_1.pal')))
    q = panels.Quantizer(pal, panels.classes())
    metal = panels.metal(art, 320, 200, seed=7)
    frames = [badge(False), badge(True)]
    c.write('data\\fallout\\levelup.clx', ui.clx(*frames))
    # Frame 0 ("Quest Log", unused by DevilutionX) stays Diablo's.
    diablo = d1gfx.decode_sprite(mpq.read('data\\charbut.cel'), False, [95] + [PLUS[0]] * 8)[0]
    out = [diablo[0]]
    for k in range(4):
        for pressed in (False, True):
            out.append(panels.frame_of(*plus_button(art, metal, k, pressed), q))
    c.write('data\\charbut.cel', c.build_group([c.encode_cel_frame(ui.canvas(f)) for f in out]))
    return frames, out


def convert(mpq, master, f2pal):
    """Fonts and pictures; the sounds come later (`sounds`, after gear.sounds wrote effects.tsv)."""
    import frontend
    frontend.screens(panels.Art(master, f2pal), mpq)
    font_sheets(master)
    pictures(mpq, master, f2pal)
    print('menus: %d font sheets, level-up button, plus buttons' % len(FONTS))


def preview(path):
    """Writes the level-up button (both frames) and the plus buttons, 4x, in palette colors, to `path`."""
    import sys
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path[:0] = [here, os.path.join(os.path.dirname(os.path.dirname(here)), 'tools', 'asset-viewer')]
    import convert as c
    import d1gfx
    import d1mpq
    import f2dat
    import frm
    c.write = lambda rel, data: None
    mpq = d1mpq.MpqArchive(os.path.join(c.ROOT, 'DIABDAT.MPQ'))
    master = f2dat.Dat(os.path.join(c.GAMEDATA, 'master.dat'))
    f2pal = frm.load_pal(master.read('color.pal'))
    pal = panels.with_greens(d1gfx.load_pal(mpq.read('levels\\l1data\\l1_1.pal')))
    frames, buttons = pictures(mpq, master, f2pal)
    shown = frames + buttons[1:3]
    sheet = Image.new('RGB', (sum(f[0] + 4 for f in shown), max(f[1] for f in shown)), (255, 0, 255))
    x = 0
    for fw, fh, px, mask in shown:
        im = Image.new('RGB', (fw, fh), (255, 0, 255))
        im.putdata([pal[p] if k else (255, 0, 255) for p, k in zip(px, mask)])
        sheet.paste(im, (x, 0))
        x += fw + 4
    sheet.resize((sheet.width * 4, sheet.height * 4), Image.NEAREST).save(path)


if __name__ == '__main__':
    import sys
    preview(sys.argv[1] if len(sys.argv) > 1 else 'menus.png')
