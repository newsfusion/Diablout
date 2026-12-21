#!/usr/bin/env python3
"""Fallout's dialog font for the dialog boxes (stores and townsfolk, quest text, messages, help, chat log, unique items).

Fallout 2 writes its dialogs and its message window in `font1.aaf` (master.dat): a 9 px pixel font with a few soft
edge pixels. The mod writes it as DevilutionX font sheets `fonts\\fallout\\<size>-00.clx` (Unicode row 0, Latin-1)
in the geometry of Diablo's own sheets (`src/assets/fonts`: frame height, capitals centered), so layout stays unchanged:
size 12 at 1x, size 30 (the scrolling quest text) at 2x. The engine draws them only inside dialogs (`FalloutDialogText`
in fallout_mod.cpp), in Pip-Boy green on black; glyphs missing here fall back to Diablo's.

Glyph pixels are one index (`INK`, the brightest step of Diablo's font ramp), the engine's color tables turn it into
the dialog colors. Edge pixels (AAF levels below `INK_LEVEL`) are left out: on black they hardly show, and the stable
colors have no dark green for them.
"""
import os
import struct

HERE = os.path.dirname(os.path.abspath(__file__))
DIABLO_FONTS = os.path.join(os.path.dirname(os.path.dirname(HERE)), 'src', 'assets', 'fonts')
FONT = 'font1.aaf'
SIZES = {12: 1, 30: 2}  # Diablo font size -> scale of Fallout's glyphs.
INK = 192
INK_LEVEL = 6  # AAF levels 0-7 in font1; 6 and 7 are the glyph, 1-5 soft edges.


def aaf(data):
    """(max height, horizontal gap, space width, glyphs [(w, h, rows)]) of a Fallout AAF font (big endian)."""
    assert data[:4] == b'AAFF'
    height, gap, space, _ = struct.unpack_from('>4h', data, 4)
    base = 12 + 256 * 8
    glyphs = []
    for i in range(256):
        w, h, off = struct.unpack_from('>hhi', data, 12 + i * 8)
        glyphs.append((w, h, [data[base + off + y * w:base + off + (y + 1) * w] for y in range(h)]))
    return height, gap, space, glyphs


def clx_glyphs(data):
    """(width, height, rows of None/index) of each frame of a DevilutionX CLX sheet."""
    n = struct.unpack_from('<I', data)[0]
    offs = struct.unpack_from('<%dI' % (n + 1), data, 4)
    out = []
    for i in range(n):
        a, b = offs[i], offs[i + 1]
        hs, w, h = struct.unpack_from('<3H', data, a)
        px = [None] * (w * h)
        k = 0
        p = a + hs
        while p < b and w:
            c = data[p]
            p += 1
            if c < 0x80:
                k += c
            elif 256 - c > 65:
                px[k:k + 256 - c - 65] = [data[p]] * (256 - c - 65)
                k += 256 - c - 65
                p += 1
            else:
                px[k:k + 256 - c] = data[p:p + 256 - c]
                k += 256 - c
                p += 256 - c
        # CL2 rows run bottom-up.
        out.append((w, h, [px[(h - 1 - y) * w:(h - y) * w] for y in range(h)]))
    return out


def ink_rows(rows, ink=lambda v: v is not None):
    """(first, last) row index with ink."""
    ys = [y for y, r in enumerate(rows) if any(ink(v) for v in r)]
    return min(ys), max(ys)


def frame(w, h, rows):
    """One CLX frame: DevilutionX's header (6, width, height), then CL2 rows bottom-up (None = transparent)."""
    out = bytearray(struct.pack('<3H', 6, w, h))
    for row in reversed(rows):
        x = 0
        while x < w:
            j = x
            opaque = row[x] is not None
            while j < w and (row[j] is not None) == opaque:
                j += 1
            run = row[x:j]
            while run:
                if opaque:
                    chunk, run = run[:65], run[65:]
                    out.append(256 - len(chunk))
                    out += bytes(chunk)
                else:
                    n = min(len(run), 127)
                    out.append(n)
                    run = run[n:]
            x = j
    return bytes(out)


def sheet(frames):
    offset = 4 * (len(frames) + 2)
    offsets = []
    for f in frames:
        offsets.append(offset)
        offset += len(f)
    return struct.pack('<I', len(frames)) + struct.pack('<%dI' % (len(frames) + 1), *offsets, offset) + b''.join(frames)


def font_sheet(font, size, scale, ink_level=INK_LEVEL, soft=None):
    """Fallout's glyphs in the frame height of Diablo's size `size` sheet, `scale` times as large, their capitals centered
    on Diablo's (Diablo's font has no descenders: its capitals reach its last row, which lines clip, e.g. the message box;
    Fallout's descenders fit below). DrawString adds 1 px between glyphs; at 2x each glyph carries one more blank
    column, so the gap scales too. AAF levels from `ink_level` are `INK`; with `soft` (level, index), the levels from
    that one up to `ink_level` take the other index (the worn texture of Fallout's big fonts)."""
    height, gap, space, glyphs = font
    diablo = clx_glyphs(open(os.path.join(DIABLO_FONTS, '%d-00.clx' % size), 'rb').read())
    frame_h = diablo[ord('A')][1]
    d_top, d_bottom = ink_rows(diablo[ord('A')][2])
    w0, h0, rows0 = glyphs[ord('A')]
    f_top, f_bottom = ink_rows(rows0, lambda v: v >= ink_level)
    f_top += height - h0  # In the cell.
    caps = (f_bottom - f_top + 1) * scale
    first = (d_top + d_bottom + 1 - caps) // 2  # Frame row of the capitals' first row.
    top = first - f_top * scale  # Frame row of the cell's top row.
    pad = scale - 1
    frames = []
    for i, (w, h, rows) in enumerate(glyphs):
        if i == ord(' '):
            fw = space * scale + pad
            frames.append(frame(fw, frame_h, [[None] * fw for _ in range(frame_h)]))
            continue
        if w <= 0:
            frames.append(frame(0, frame_h, []))  # Missing: Diablo's glyph stands in.
            continue
        fw = w * scale + pad
        out = [[None] * fw for _ in range(frame_h)]
        for y, r in enumerate(rows):
            for x, v in enumerate(r):
                if v >= ink_level:
                    ink = INK
                elif soft and v >= soft[0]:
                    ink = soft[1]
                else:
                    continue
                for dy in range(scale):
                    fy = top + (height - h + y) * scale + dy
                    if 0 <= fy < frame_h:
                        for dx in range(scale):
                            out[fy][x * scale + dx] = ink
        frames.append(frame(fw, frame_h, out))
    return sheet(frames)


def convert(master):
    import convert as c
    font = aaf(master.read(FONT))
    for size, scale in SIZES.items():
        c.write('fonts\\fallout\\%d-00.clx' % size, font_sheet(font, size, scale))


if __name__ == '__main__':
    # Rewrites only the fonts of the finished mod (quicker than a full convert.py run).
    import sys
    sys.path.insert(0, HERE)
    import convert as c
    import f2dat
    c.MOD = c.MOD_FINAL
    convert(f2dat.Dat(os.path.join(c.GAMEDATA, 'master.dat')))
    print('fonts written to', c.MOD_FINAL)
