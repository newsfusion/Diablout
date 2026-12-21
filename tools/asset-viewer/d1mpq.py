"""Minimal read-only MPQ (v1) reader for Diablo 1's DIABDAT.MPQ.

Pure Python: Storm hashing/decryption and PKWARE DCL "explode" (the only
compression Diablo 1 uses). Ported from mpqfs / StormLib.
"""

import struct
import zlib

MPQ_FILE_IMPLODE = 0x00000100
MPQ_FILE_COMPRESS = 0x00000200
MPQ_FILE_ENCRYPTED = 0x00010000
MPQ_FILE_FIX_KEY = 0x00020000
MPQ_FILE_EXISTS = 0x80000000

HASH_OFFSET, HASH_A, HASH_B, HASH_KEY = 0, 1, 2, 3


def _build_crypt_table():
    table = [0] * 0x500
    seed = 0x00100001
    for i1 in range(0x100):
        i2 = i1
        for _ in range(5):
            seed = (seed * 125 + 3) % 0x2AAAAB
            t1 = (seed & 0xFFFF) << 16
            seed = (seed * 125 + 3) % 0x2AAAAB
            t2 = seed & 0xFFFF
            table[i2] = t1 | t2
            i2 += 0x100
    return table


CRYPT = _build_crypt_table()


def hash_string(name, hash_type):
    seed1, seed2 = 0x7FED7FED, 0xEEEEEEEE
    base = hash_type << 8
    for ch in name.upper().replace('/', '\\').encode('latin-1'):
        seed1 = (CRYPT[base + ch] ^ (seed1 + seed2)) & 0xFFFFFFFF
        seed2 = (ch + seed1 + seed2 + (seed2 << 5) + 3) & 0xFFFFFFFF
    return seed1


def decrypt(data, key):
    """Decrypt bytes in 32-bit words (trailing bytes stay as they are)."""
    n = len(data) // 4
    words = struct.unpack_from('<%dI' % n, data)
    out = [0] * n
    seed = 0xEEEEEEEE
    crypt = CRYPT
    for i in range(n):
        seed = (seed + crypt[0x400 + (key & 0xFF)]) & 0xFFFFFFFF
        v = words[i] ^ ((key + seed) & 0xFFFFFFFF)
        key = ((((~key) << 0x15) + 0x11111111) | (key >> 0x0B)) & 0xFFFFFFFF
        seed = (v + seed + (seed << 5) + 3) & 0xFFFFFFFF
        out[i] = v
    return struct.pack('<%dI' % n, *out) + bytes(data[n * 4:])


# --- PKWARE DCL explode -----------------------------------------------------

_DIST_BITS = [2, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
              7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8]
_DIST_CODE = [0x03, 0x0D, 0x05, 0x19, 0x09, 0x11, 0x01, 0x3E, 0x1E, 0x2E, 0x0E, 0x36, 0x16, 0x26, 0x06, 0x3A,
              0x1A, 0x2A, 0x0A, 0x32, 0x12, 0x22, 0x42, 0x02, 0x7C, 0x3C, 0x5C, 0x1C, 0x6C, 0x2C, 0x4C, 0x0C,
              0x74, 0x34, 0x54, 0x14, 0x64, 0x24, 0x44, 0x04, 0x78, 0x38, 0x58, 0x18, 0x68, 0x28, 0x48, 0x08,
              0xF0, 0x70, 0xB0, 0x30, 0xD0, 0x50, 0x90, 0x10, 0xE0, 0x60, 0xA0, 0x20, 0xC0, 0x40, 0x80, 0x00]
_LEN_BITS = [3, 2, 3, 3, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 7, 7]
_LEN_CODE = [0x05, 0x03, 0x01, 0x06, 0x0A, 0x02, 0x0C, 0x14, 0x04, 0x18, 0x08, 0x30, 0x10, 0x20, 0x40, 0x00]
_EX_LEN_BITS = [0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8]
_LEN_BASE = [0x0000, 0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006, 0x0007,
             0x0008, 0x000A, 0x000E, 0x0016, 0x0026, 0x0046, 0x0086, 0x0106]


def _decode_table(bits, codes, width):
    """Lookup table: low `width` bits of the stream -> (symbol, code length)."""
    table = [None] * (1 << width)
    for sym, (nb, code) in enumerate(zip(bits, codes)):
        for hi in range(1 << (width - nb)):
            table[code | (hi << nb)] = (sym, nb)
    return table


_DIST_TABLE = _decode_table(_DIST_BITS, _DIST_CODE, 8)
_LEN_TABLE = _decode_table(_LEN_BITS, _LEN_CODE, 7)


def explode(src, out_size):
    """Decompress one PKWARE DCL stream (binary literals; Diablo never uses ASCII mode)."""
    if src[0] != 0:
        raise ValueError('PKWARE ASCII mode not supported')
    dict_bits = src[1]
    if dict_bits not in (4, 5, 6):
        raise ValueError('bad PKWARE dictionary size')
    dict_mask = (1 << dict_bits) - 1
    data = bytes(src[2:]) + b'\0' * 8
    nbits = (len(src) - 2) * 8
    from_bytes = int.from_bytes
    pos = 0
    out = bytearray()
    dist_table, len_table = _DIST_TABLE, _LEN_TABLE
    while len(out) < out_size and pos < nbits:
        b = pos >> 3
        word = from_bytes(data[b:b + 5], 'little') >> (pos & 7)
        if not word & 1:  # literal
            out.append((word >> 1) & 0xFF)
            pos += 9
            continue
        sym, nb = len_table[(word >> 1) & 0x7F]
        shift = 1 + nb
        ex = _EX_LEN_BITS[sym]
        extra = (word >> shift) & ((1 << ex) - 1)
        shift += ex
        if sym == 15 and extra == 0xFF:
            break
        length = _LEN_BASE[sym] + extra + 2
        dsym, nb = dist_table[(word >> shift) & 0xFF]
        shift += nb
        if length == 2:
            dist = (dsym << 2) | ((word >> shift) & 3)
            shift += 2
        else:
            dist = (dsym << dict_bits) | ((word >> shift) & dict_mask)
            shift += dict_bits
        pos += shift
        start = len(out) - dist - 1
        if start < 0:
            raise ValueError('PKWARE distance before start')
        if dist + 1 >= length:
            out += out[start:start + length]
        else:  # overlapping copy (run)
            for i in range(length):
                out.append(out[start + i])
    return bytes(out)


def _recover_key(enc, plain0, max1):
    """Key of a block whose first decrypted dword is plain0 and second <= max1."""
    e0 = struct.unpack_from('<I', enc, 0)[0]
    for i in range(256):
        key = ((plain0 ^ e0) - 0xEEEEEEEE - CRYPT[0x400 + i]) & 0xFFFFFFFF
        if key & 0xFF != i:
            continue
        d0, d1 = struct.unpack('<II', decrypt(enc[:8], key))
        if d0 == plain0 and d1 <= max1:
            return key
    return None


class MpqArchive:
    def __init__(self, path):
        self.path = path
        self.f = open(path, 'rb')
        hdr = self.f.read(32)
        magic, hsize, asize, fmt, sshift, ht_pos, bt_pos, ht_count, bt_count = struct.unpack('<4sIIHHIIII', hdr)
        if magic != b'MPQ\x1a':
            raise ValueError('not an MPQ archive: %s' % path)
        self.sector_size = 512 << sshift
        self.f.seek(ht_pos)
        ht = decrypt(self.f.read(ht_count * 16), hash_string('(hash table)', HASH_KEY))
        self.f.seek(bt_pos)
        bt = decrypt(self.f.read(bt_count * 16), hash_string('(block table)', HASH_KEY))
        self.hashes = [struct.unpack_from('<IIHHI', ht, i * 16) for i in range(ht_count)]
        self.blocks = [struct.unpack_from('<IIII', bt, i * 16) for i in range(bt_count)]

    def close(self):
        self.f.close()

    def _find(self, name):
        n = len(self.hashes)
        idx = hash_string(name, HASH_OFFSET) % n
        a, b = hash_string(name, HASH_A), hash_string(name, HASH_B)
        for _ in range(n):
            ha, hb, _lcid, _plat, block = self.hashes[idx]
            if block == 0xFFFFFFFF:
                return None
            if ha == a and hb == b and block < len(self.blocks):
                return block
            idx = (idx + 1) % n
        return None

    def has_file(self, name):
        return self._find(name) is not None

    def used_blocks(self):
        """Block indices referenced by the hash table (for coverage stats)."""
        return {h[4] for h in self.hashes if h[4] < len(self.blocks)}

    def block_of(self, name):
        return self._find(name)

    def read(self, name):
        block = self._find(name)
        if block is None:
            raise KeyError(name)
        offset, csize, fsize, flags = self.blocks[block]
        key = 0
        if flags & MPQ_FILE_ENCRYPTED:
            base = name.replace('/', '\\').rsplit('\\', 1)[-1]
            key = hash_string(base, HASH_KEY)
            if flags & MPQ_FILE_FIX_KEY:
                key = ((key + offset) ^ fsize) & 0xFFFFFFFF
        return self._read_block(block, key)

    def block_size(self, block):
        return self.blocks[block][2]

    def read_block(self, block):
        """Reads a file by block index without knowing its name.

        The key of an encrypted, compressed file is recovered from its sector offset table,
        whose first entry is known (the table size), like StormLib does.
        """
        offset, csize, fsize, flags = self.blocks[block]
        key = 0
        if flags & MPQ_FILE_ENCRYPTED:
            if not flags & (MPQ_FILE_IMPLODE | MPQ_FILE_COMPRESS):
                raise ValueError('cannot recover the key of an uncompressed encrypted file')
            nsec = (fsize + self.sector_size - 1) // self.sector_size
            self.f.seek(offset)
            enc = self.f.read(8)
            key = _recover_key(enc, (nsec + 1) * 4, csize)
            if key is None:
                raise ValueError('key not found')
            key = (key + 1) & 0xFFFFFFFF
        return self._read_block(block, key)

    def _read_block(self, block, key):
        offset, csize, fsize, flags = self.blocks[block]
        self.f.seek(offset)
        raw = self.f.read(csize)
        if not flags & (MPQ_FILE_IMPLODE | MPQ_FILE_COMPRESS):
            return decrypt(raw, key)[:fsize] if key else raw[:fsize]
        nsec = (fsize + self.sector_size - 1) // self.sector_size
        table = raw[:(nsec + 1) * 4]
        if key:
            table = decrypt(table, (key - 1) & 0xFFFFFFFF)
        offs = struct.unpack('<%dI' % (nsec + 1), table)
        out = bytearray()
        for i in range(nsec):
            expect = min(self.sector_size, fsize - i * self.sector_size)
            sec = raw[offs[i]:offs[i + 1]]
            if key:
                sec = decrypt(sec, (key + i) & 0xFFFFFFFF)
            if len(sec) == expect:
                out += sec
            elif flags & MPQ_FILE_IMPLODE:
                out += explode(sec, expect)
            elif sec[0] == 0x02:  # DevilutionX shareware archive
                sector = zlib.decompress(sec[1:])
                if len(sector) != expect:
                    raise ValueError('invalid MPQ sector length')
                out += sector
            else:
                if sec[0] != 0x08:
                    raise ValueError('unsupported compression 0x%02x' % sec[0])
                out += explode(sec[1:], expect)
        return bytes(out)
