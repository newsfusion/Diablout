"""Decoders for Diablo 1 graphics: PAL, TRN, CEL, CL2, level tiles (CEL+MIN+TIL), DUN maps, PCX.

Sprites decode to frames = list of (width, height, bytearray of palette indices, -1 = transparent
is represented by a separate alpha mask). Each frame is (w, h, pixels, mask) with pixels/mask
as bytearrays of w*h bytes (mask 255 = opaque).
"""

import io
import struct

from PIL import Image


# --- palettes -----------------------------------------------------------------

def load_pal(data):
    return [tuple(data[i * 3:i * 3 + 3]) for i in range(256)]


def apply_trn(pal, trn):
    """A TRN maps palette indices; returns a new palette that renders indices through it."""
    return [pal[trn[i]] for i in range(256)]


# --- CEL / CL2 sprite files ---------------------------------------------------

def _u32(d, o):
    return struct.unpack_from('<I', d, o)[0]


def _u16(d, o):
    return struct.unpack_from('<H', d, o)[0]


def split_groups(data):
    """Returns a list of (group_data) - one per direction for grouped files, else [data]."""
    n = _u32(data, 0)
    if n * 4 + 8 <= len(data) and _u32(data, n * 4 + 4) == len(data):
        return [data]
    ngroups = n // 4
    if ngroups < 1 or ngroups > 64:
        raise ValueError('neither a CEL/CL2 file nor a group list')
    # Frame offsets are relative to each group's start; CL2 keeps all group headers first
    # and the frame data after them, so a group runs to the end of the file.
    return [data[_u32(data, i * 4):] for i in range(ngroups)]


def frame_slices(group):
    n = _u32(group, 0)
    if n == 0 or n > 10000 or n * 4 + 8 > len(group):
        raise ValueError('bad frame count')
    offs = [_u32(group, 4 + i * 4) for i in range(n + 1)]
    if offs[-1] > len(group) or any(offs[i] > offs[i + 1] for i in range(n)):
        raise ValueError('bad frame table')
    return [group[offs[i]:offs[i + 1]] for i in range(n)]


def _cel_runs(fr, start):
    """CEL RLE -> list of (x0, count, pixels-bytes-or-None) along a linear pixel stream; total."""
    runs = []
    pos, px, end = start, 0, len(fr)
    while pos < end:
        c = fr[pos]
        pos += 1
        if c < 0x80:
            runs.append((px, fr[pos:pos + c]))
            pos += c
            px += c
        else:
            px += 256 - c
            runs.append((px, None))
    return runs, px


def _cl2_runs(fr, start):
    runs = []
    pos, px, end = start, 0, len(fr)
    while pos < end:
        c = fr[pos]
        pos += 1
        if c < 0x80:
            px += c
            runs.append((px, None))
        elif c <= 0xBE:
            w = 0xBF - c
            runs.append((px, bytes([fr[pos]]) * w))
            pos += 1
            px += w
        else:
            w = 256 - c
            runs.append((px, fr[pos:pos + w]))
            pos += w
            px += w
    return runs, px


def _pixels_until(fr, start, stop, cl2):
    """Pixel count decoded between byte offsets start..stop (for the 32-line block table)."""
    pos, px = start, 0
    while pos < stop:
        c = fr[pos]
        pos += 1
        if cl2:
            if c < 0x80:
                px += c
            elif c <= 0xBE:
                px += 0xBF - c
                pos += 1
            else:
                px += 256 - c
                pos += 256 - c
        else:
            if c < 0x80:
                px += c
                pos += c
            else:
                px += 256 - c
    return px if pos == stop else None


def _header_width(fr, cl2):
    """Width from a frame header: its first entry is the offset of line 32, so the pixels
    before it are 32 lines. None if the frame has no header or is under 32 lines high."""
    if len(fr) < 10 or _u16(fr, 0) != 10:
        return None
    off = _u16(fr, 2)
    if off == 0 or off <= 10 or off > len(fr):
        return None
    px = _pixels_until(fr, 10, off, cl2)
    if px is None or px % 32:
        return None
    return px // 32


def _cel_valid_widths(fr, start, candidates):
    """For headerless CEL frames: widths at which no run crosses a line end."""
    runs, total = _cel_runs(fr, start)
    ends = set()
    p = 0
    for x0, pix in runs:
        if pix is None:
            ends.add(x0)
            p = x0
        else:
            p = x0 + len(pix)
            ends.add(p)
    return [w for w in candidates if total % w == 0 and all(k * w in ends for k in range(1, total // w + 1))]


def _render(runs, total, width, height):
    """Runs are in stream order (bottom line first); fill linearly, then flip lines."""
    n = width * height
    lin = bytearray(n)
    lmask = bytearray(n)
    for x0, pix in runs:
        if pix is None or x0 >= n:
            continue
        k = min(len(pix), n - x0)
        lin[x0:x0 + k] = pix[:k]
        lmask[x0:x0 + k] = b'\xff' * k
    pixels = bytearray(n)
    mask = bytearray(n)
    for y in range(height):
        s, d = y * width, (height - 1 - y) * width
        pixels[d:d + width] = lin[s:s + width]
        mask[d:d + width] = lmask[s:s + width]
    return pixels, mask


def decode_sprite(data, cl2, widths=None):
    """Decode a CEL or CL2 file.

    widths: None (detect), int, or list of per-frame widths.
    Returns list of groups, each a list of frames (w, h, pixels, mask).
    """
    groups = [frame_slices(g) for g in split_groups(data)]
    all_frames = [f for g in groups for f in g]
    has_hdr = [(len(f) >= 10 and _u16(f, 0) == 10) for f in all_frames]

    # Width detection when not given.
    file_width = None
    if widths is None:
        found = [w for w in (_header_width(f, cl2) for f in all_frames) if w]
        if found:
            file_width = max(set(found), key=found.count)
        elif not cl2:
            cands = list(range(8, 1025))
            for f, h in zip(all_frames, has_hdr):
                cands = _cel_valid_widths(f, 10 if h else 0, cands)
                if not cands:
                    break
            if cands:
                # Smallest width at which no run crosses a line end. Can be too small for tiny
                # images, which is why descriptions.json gives the widths of header-less CELs.
                file_width = cands[0]
        if file_width is None:
            raise ValueError('cannot determine frame width')
    elif isinstance(widths, int):
        file_width = widths

    out = []
    idx = 0
    for g in groups:
        frames = []
        for f in g:
            w = file_width if file_width else widths[idx]
            hw = _header_width(f, cl2) if widths is None else None
            if hw and hw != w:
                w = hw  # a frame with a different width than the rest
            start = _u16(f, 0) if (cl2 or has_hdr[idx]) else 0
            runs, total = (_cl2_runs if cl2 else _cel_runs)(f, start)
            h = max(1, (total + w - 1) // w)
            px, mask = _render(runs, total, w, h)
            frames.append((w, h, px, mask))
            idx += 1
        out.append(frames)
    return out


# --- level tiles ----------------------------------------------------------------

def decode_level_block(fr, tile_type):
    """One 32x32 dungeon CEL block -> (pixels, mask)."""
    W = 32
    px = bytearray(W * W)
    mask = bytearray(W * W)

    def put(x, y, row):
        o = y * W + x
        px[o:o + len(row)] = row
        mask[o:o + len(row)] = b'\xff' * len(row)

    if tile_type == 0:  # square
        for i in range(32):
            put(0, 31 - i, fr[i * 32:i * 32 + 32])
    elif tile_type == 1:  # transparent square (CEL RLE, bottom-up)
        runs, _ = _cel_runs(fr, 0)
        p2, m2 = _render(runs, 1024, 32, 32)
        return p2, m2
    else:
        left = tile_type in (2, 4)
        trapezoid = tile_type in (4, 5)
        pos = 0
        rows = 16 if trapezoid else 31
        for i in range(rows):
            w = 2 + 2 * i if i < 16 else 2 + 2 * (30 - i)
            if left and i % 2 == 0:
                pos += 2
            row = fr[pos:pos + w]
            pos += w
            if not left and i % 2 == 0:
                pos += 2
            put(32 - w if left else 0, 31 - i, row)
        if trapezoid:
            for i in range(16):
                put(0, 15 - i, fr[pos:pos + 32])
                pos += 32
    return px, mask


class Tileset:
    """Level graphics: CEL blocks, MIN pieces, TIL megatiles."""

    def __init__(self, cel, min_data, til, blocks_per_piece):
        self.frames = frame_slices(cel)
        self.bpp = blocks_per_piece
        n = len(min_data) // 2
        vals = struct.unpack('<%dH' % n, min_data)
        self.pieces = [vals[i:i + blocks_per_piece] for i in range(0, n - blocks_per_piece + 1, blocks_per_piece)]
        m = len(til) // 2
        tv = struct.unpack('<%dH' % m, til)
        self.megas = [tv[i:i + 4] for i in range(0, m - 3, 4)]
        self._block_cache = {}
        self._piece_cache = {}

    def block_image(self, entry):
        if entry in self._block_cache:
            return self._block_cache[entry]
        frame = (entry & 0xFFF)
        ttype = (entry & 0x7000) >> 12
        img = None
        if 0 < frame <= len(self.frames):
            px, mask = decode_level_block(self.frames[frame - 1], ttype)
            img = (px, mask)
        self._block_cache[entry] = img
        return img

    def piece_image(self, idx):
        """Piece (0-based) -> palette-index image 64 x (bpp/2*32) as (P image, L mask)."""
        if idx in self._piece_cache:
            return self._piece_cache[idx]
        entries = self.pieces[idx]
        rows = self.bpp // 2
        H = rows * 32
        P = Image.new('P', (64, H), 0)
        M = Image.new('L', (64, H), 0)
        for k, e in enumerate(entries):
            if not e:
                continue
            b = self.block_image(e)
            if b is None:
                continue
            x = (k % 2) * 32
            y = (k // 2) * 32
            P.paste(Image.frombytes('P', (32, 32), bytes(b[0])), (x, y), Image.frombytes('L', (32, 32), bytes(b[1])))
            M.paste(Image.frombytes('L', (32, 32), bytes(b[1])), (x, y), Image.frombytes('L', (32, 32), bytes(b[1])))
        self._piece_cache[idx] = (P, M)
        return P, M

    def render_pieces(self, grid, pal):
        """grid: dict (x, y) -> 0-based piece index. Isometric render -> RGBA."""
        if not grid:
            return None
        H = (self.bpp // 2) * 32
        coords = [(x - y, x + y) for x, y in grid]
        minx = min(c[0] for c in coords) * 32 - 32
        maxx = max(c[0] for c in coords) * 32 + 32
        miny = min(c[1] for c in coords) * 16 - H + 32
        maxy = max(c[1] for c in coords) * 16 + 32
        img = Image.new('RGBA', (maxx - minx, maxy - miny), (0, 0, 0, 0))
        palflat = [c for rgb in pal for c in rgb]
        for (x, y) in sorted(grid, key=lambda p: (p[0] + p[1], p[0])):
            idx = grid[(x, y)]
            if idx < 0 or idx >= len(self.pieces):
                continue
            P, M = self.piece_image(idx)
            P.putpalette(palflat)
            sx = (x - y) * 32 - 32 - minx
            sy = (x + y) * 16 + 32 - H - miny
            img.paste(P.convert('RGB'), (sx, sy), M)
        return img

    def mega_grid(self, mega_idx, ox=0, oy=0, grid=None):
        grid = {} if grid is None else grid
        m = self.megas[mega_idx]
        grid[(ox, oy)] = m[0]
        grid[(ox + 1, oy)] = m[1]
        grid[(ox, oy + 1)] = m[2]
        grid[(ox + 1, oy + 1)] = m[3]
        return grid


def parse_dun(data):
    w, h = struct.unpack_from('<HH', data, 0)
    tiles = struct.unpack_from('<%dH' % (w * h), data, 4)
    return w, h, tiles


# --- PCX ------------------------------------------------------------------------

def decode_pcx(data):
    """Returns (P image, palette list)."""
    img = Image.open(io.BytesIO(data))
    img.load()
    if img.mode != 'P':
        img = img.convert('P')
    flat = img.getpalette()
    pal = [tuple(flat[i * 3:i * 3 + 3]) for i in range(256)]
    return img, pal
