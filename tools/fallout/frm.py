"""Parser for Fallout FRM sprites and the color palette."""
import struct

# Fallout animates indices 229-254 by cycling their colors; color.pal holds white there, which would turn fire,
# screens and slime into white specks. They get the first step of each cycle (fallout2-ce, color cycling).
CYCLES = {
    229: ((0, 108, 0), (11, 115, 7), (27, 123, 15), (43, 131, 27)),                    # Slime.
    233: ((107, 107, 111), (99, 103, 127), (87, 107, 143), (0, 147, 163), (107, 187, 255)),  # Monitors.
    238: ((255, 0, 0), (215, 0, 0), (147, 43, 11), (255, 119, 0), (255, 59, 0)),        # Slow fire.
    243: ((71, 0, 0), (123, 0, 0), (179, 0, 0), (123, 0, 0), (71, 0, 0)),               # Fast fire.
    248: ((83, 63, 43), (75, 59, 43), (67, 55, 39), (63, 51, 39), (55, 47, 35), (51, 43, 35)),  # Shoreline.
    254: ((252, 0, 0),),                                                                 # Alarm light.
}


def load_pal(data):
    """Fallout color.pal: 256 RGB triples, 6 bit per channel; the cycling colors fixed (CYCLES)."""
    pal = [tuple(min(255, c * 4) for c in data[i:i + 3]) for i in range(0, 768, 3)]
    for start, colors in CYCLES.items():
        pal[start:start + len(colors)] = colors
    return pal

class Frame:
    __slots__ = ('w', 'h', 'ox', 'oy', 'px')
    def __init__(self, w, h, ox, oy, px):
        self.w, self.h, self.ox, self.oy, self.px = w, h, ox, oy, px

class Frm:
    """dirs: list of 6 (or fewer) lists of Frame. shift: per direction (x, y)."""
    def __init__(self, data):
        version, self.fps, self.action, self.nframes = struct.unpack_from('>IHHH', data, 0)
        sx = struct.unpack_from('>6h', data, 10)
        sy = struct.unpack_from('>6h', data, 22)
        off = struct.unpack_from('>6I', data, 34)
        self.shift = list(zip(sx, sy))
        base = 62
        self.dirs = []
        seen = {}
        for d in range(6):
            if off[d] in seen:
                self.dirs.append(self.dirs[seen[off[d]]])
                continue
            seen[off[d]] = d
            p = base + off[d]
            frames = []
            for _ in range(self.nframes):
                w, h, size, ox, oy = struct.unpack_from('>HHIhh', data, p)
                p += 12
                frames.append(Frame(w, h, ox, oy, data[p:p + size]))
                p += size
            self.dirs.append(frames)
