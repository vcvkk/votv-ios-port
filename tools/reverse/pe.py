"""Tiny PE64 helper: section mapping, VA<->file offset, string and pointer lookups."""
import struct, re, bisect


class PE:
    def __init__(self, path):
        self.b = open(path, 'rb').read()
        b = self.b
        pe = struct.unpack_from('<I', b, 0x3c)[0]
        assert b[pe:pe + 4] == b'PE\0\0'
        nsec = struct.unpack_from('<H', b, pe + 6)[0]
        optsz = struct.unpack_from('<H', b, pe + 20)[0]
        opt = pe + 24
        self.base = struct.unpack_from('<Q', b, opt + 24)[0]
        self.secs = []
        so = opt + optsz
        for i in range(nsec):
            name = b[so:so + 8].rstrip(b'\0').decode()
            vsize, va, rsize, roff = struct.unpack_from('<IIII', b, so + 8)
            self.secs.append((name, self.base + va, vsize, roff, rsize))
            so += 40

    def sec(self, name):
        for s in self.secs:
            if s[0] == name:
                return s

    def off(self, va):
        for name, sva, vsize, roff, rsize in self.secs:
            if sva <= va < sva + max(vsize, rsize):
                d = va - sva
                return roff + d if d < rsize else None
        return None

    def secname(self, va):
        for name, sva, vsize, roff, rsize in self.secs:
            if sva <= va < sva + vsize:
                return name
        return None

    def va(self, off):
        for name, sva, vsize, roff, rsize in self.secs:
            if roff <= off < roff + rsize:
                return sva + off - roff
        return None

    def q(self, va):
        o = self.off(va)
        return None if o is None else struct.unpack_from('<Q', self.b, o)[0]

    def i32(self, va):
        o = self.off(va)
        return struct.unpack_from('<i', self.b, o)[0]

    def u32(self, va):
        o = self.off(va)
        return struct.unpack_from('<I', self.b, o)[0]

    def u16(self, va):
        o = self.off(va)
        return struct.unpack_from('<H', self.b, o)[0]

    def u8(self, va):
        return self.b[self.off(va)]

    def cstr(self, va, maxlen=512):
        o = self.off(va)
        if o is None:
            return None
        e = self.b.find(b'\0', o, o + maxlen)
        if e < 0:
            return None
        try:
            return self.b[o:e].decode('utf-8')
        except UnicodeDecodeError:
            return None

    def wstr(self, va, maxlen=512):
        o = self.off(va)
        if o is None:
            return None
        out = []
        for i in range(maxlen):
            c = struct.unpack_from('<H', self.b, o + 2 * i)[0]
            if c == 0:
                break
            out.append(chr(c))
        return ''.join(out)

    def is_text(self, va):
        return self.secname(va) == '.text'

    def is_data(self, va):
        return self.secname(va) in ('.rdata', '.data')

    def build_ptr_index(self, secnames=('.rdata', '.data')):
        """map target VA -> list of VAs (8-aligned) holding that pointer."""
        idx = {}
        lo, hi = self.base, self.base + 0x10000000
        for name, sva, vsize, roff, rsize in self.secs:
            if name not in secnames:
                continue
            arr = memoryview(self.b)[roff:roff + (rsize // 8) * 8].cast('Q')
            for i, v in enumerate(arr):
                if lo <= v < hi:
                    idx.setdefault(v, []).append(sva + i * 8)
        self.ptrs = idx
        return idx
