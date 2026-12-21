#!/usr/bin/env python3
"""Reader for Fallout 2 DAT archives (DAT2 format)."""
import struct, zlib, sys

class Dat:
    def __init__(self, path):
        self.f = open(path, 'rb')
        f = self.f
        f.seek(-8, 2)
        tree, size = struct.unpack('<II', f.read(8))
        f.seek(size - 4 - tree)
        raw = f.read(tree - 4)
        p = 0
        self.entries = {}
        while p + 4 <= len(raw):
            n = struct.unpack_from('<I', raw, p)[0]; p += 4
            if n == 0 or n > 512: break
            name = raw[p:p+n].decode('latin1').replace('\\', '/').lower(); p += n
            comp, real, packed, off = struct.unpack_from('<BIII', raw, p); p += 13
            self.entries[name] = (comp, real, packed, off)

    def read(self, name):
        comp, real, packed, off = self.entries[name.lower()]
        self.f.seek(off)
        d = self.f.read(packed)
        if comp and d[:1] == b'\x78':
            d = zlib.decompress(d)
        return d

    def close(self):
        self.f.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

if __name__ == '__main__':
    d = Dat(sys.argv[1])
    for k in sorted(d.entries):
        print(k, d.entries[k][1])
