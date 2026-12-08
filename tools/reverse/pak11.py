"""Minimal UE4.27 pak (v11) reader: index, full directory index, encoded entries.
Read-only; handles uncompressed, unencrypted entries (enough for header scans)."""
import struct, sys

MAGIC = 0x5A6F12E1


class R:
    def __init__(self, b, o=0):
        self.b, self.o = b, o

    def u8(self):
        v = self.b[self.o]; self.o += 1; return v

    def u32(self):
        v = struct.unpack_from('<I', self.b, self.o)[0]; self.o += 4; return v

    def i32(self):
        v = struct.unpack_from('<i', self.b, self.o)[0]; self.o += 4; return v

    def u64(self):
        v = struct.unpack_from('<Q', self.b, self.o)[0]; self.o += 8; return v

    def i64(self):
        v = struct.unpack_from('<q', self.b, self.o)[0]; self.o += 8; return v

    def raw(self, n):
        v = self.b[self.o:self.o + n]; self.o += n; return v

    def fstr(self):
        n = self.i32()
        if n == 0:
            return ''
        if n > 0:
            s = self.raw(n)[:-1].decode('latin-1')
        else:
            s = self.raw(-n * 2)[:-2].decode('utf-16-le')
        return s


class Pak:
    def __init__(self, path):
        self.f = open(path, 'rb')
        self.f.seek(0, 2)
        size = self.f.tell()
        self.f.seek(size - 221)
        footer = self.f.read(221)
        r = R(footer)
        r.raw(16); self.enc_index = r.u8()
        magic = r.u32(); self.version = r.u32()
        assert magic == MAGIC, hex(magic)
        self.index_off = r.i64(); self.index_size = r.i64(); r.raw(20)
        self.comp = [footer[r.o + i * 32:r.o + (i + 1) * 32].split(b'\0')[0].decode() for i in range(5)]
        assert not self.enc_index, 'encrypted index'
        self.f.seek(self.index_off)
        r = R(self.f.read(self.index_size))
        self.mount = r.fstr()
        self.num_entries = r.i32()
        r.u64()
        if r.u32():
            r.i64(); r.i64(); r.raw(20)
        assert r.u32(), 'no full directory index'
        fdi_off = r.i64(); fdi_size = r.i64(); r.raw(20)
        enc_size = r.i32()
        self.encoded = r.raw(enc_size)
        nfiles = r.i32()
        self.plain = []
        for _ in range(nfiles):
            self.plain.append(self._read_entry(r))
        self.f.seek(fdi_off)
        r = R(self.f.read(fdi_size))
        self.files = {}
        for _ in range(r.i32()):
            d = r.fstr()
            for _ in range(r.i32()):
                n = r.fstr(); loc = r.i32()
                self.files[(d + n)] = loc

    @staticmethod
    def _read_entry(r):
        off = r.i64(); size = r.i64(); usize = r.i64(); cm = r.u32(); r.raw(20)
        blocks = []
        if cm:
            for _ in range(r.u32()):
                blocks.append((r.i64(), r.i64()))
        enc = r.u8(); cbs = r.u32()
        return dict(off=off, size=size, usize=usize, cm=cm, enc=enc, blocks=blocks)

    def entry(self, name):
        loc = self.files[name]
        if loc < 0:
            return self.plain[-(loc + 1)]
        b = self.encoded; o = loc
        v = struct.unpack_from('<I', b, o)[0]; o += 4
        if (v & 0x3f) == 0x3f:
            o += 4
        cm = (v >> 23) & 0x3f
        if v & (1 << 31):
            off = struct.unpack_from('<I', b, o)[0]; o += 4
        else:
            off = struct.unpack_from('<q', b, o)[0]; o += 8
        if v & (1 << 30):
            usize = struct.unpack_from('<I', b, o)[0]; o += 4
        else:
            usize = struct.unpack_from('<q', b, o)[0]; o += 8
        size = usize
        if cm:
            if v & (1 << 29):
                size = struct.unpack_from('<I', b, o)[0]; o += 4
            else:
                size = struct.unpack_from('<q', b, o)[0]; o += 8
        enc = bool(v & (1 << 22))
        nblocks = (v >> 6) & 0xffff
        return dict(off=off, size=size, usize=usize, cm=cm, enc=enc, blocks=nblocks)

    def read(self, name, limit=None):
        e = self.entry(name)
        if e['cm'] or e['enc']:
            raise ValueError('compressed/encrypted entry not supported: ' + name)
        # in-data FPakEntry header: off,size,usize(24) cm(4) hash(20) enc(1) cbs(4)
        hdr = 53
        n = e['size'] if limit is None else min(limit, e['size'])
        self.f.seek(e['off'] + hdr)
        return self.f.read(n)


if __name__ == '__main__':
    p = Pak(sys.argv[1])
    print('version', p.version, 'mount', p.mount, 'entries', p.num_entries, 'comp', p.comp)
    names = sorted(p.files)
    print(len(names), 'files')
    for n in names[:5]:
        print(n, p.entry(n))
