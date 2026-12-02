#!/usr/bin/env python3
"""Independent FAT12/16 reader/writer/verifier used to test src/fat.c (does not share any code with it).
  fatimg.py check  img                 structural verification (FAT copies, chains, sizes, dirs, LFN checksums)
  fatimg.py ls     img [folder]
  fatimg.py cat    img folder name     (raw bytes to stdout)
  fatimg.py add    img folder name src (add a file with a long name, like a PC would)
"""
import struct, sys

class Fat:
    def __init__(s, path):
        s.path = path
        s.d = bytearray(open(path, 'rb').read())
        b = s.d
        assert b[510:512] == b'\x55\xaa', 'no boot signature'
        s.bps, s.spc, s.rsv, s.nf, s.rootn = struct.unpack_from('<HBHBH', b, 11)
        tot = struct.unpack_from('<H', b, 19)[0] or struct.unpack_from('<I', b, 32)[0]
        s.fsz = struct.unpack_from('<H', b, 22)[0]
        assert s.bps == 512 and s.fsz
        s.root = s.rsv + s.nf * s.fsz
        s.rootsec = (s.rootn * 32 + 511) // 512
        s.data = s.root + s.rootsec
        s.ncl = (tot - s.data) // s.spc
        s.t = 12 if s.ncl < 4085 else 16
        assert tot * 512 <= len(s.d)
    def sec(s, n): return s.d[n * 512:(n + 1) * 512]
    def fat(s, c, copy=0):
        base = (s.rsv + copy * s.fsz) * 512
        if s.t == 16: return struct.unpack_from('<H', s.d, base + c * 2)[0]
        v = struct.unpack_from('<H', s.d, base + c + c // 2)[0]
        return v >> 4 if c & 1 else v & 0xFFF
    def setfat(s, c, v):
        for copy in range(s.nf):
            base = (s.rsv + copy * s.fsz) * 512
            if s.t == 16: struct.pack_into('<H', s.d, base + c * 2, v)
            else:
                o = base + c + c // 2
                w = struct.unpack_from('<H', s.d, o)[0]
                w = (w & 0x000F) | (v << 4) if c & 1 else (w & 0xF000) | v
                struct.pack_into('<H', s.d, o, w)
    @property
    def eoc(s): return 0xFF8 if s.t == 12 else 0xFFF8
    def chain(s, c):
        out = []
        while 2 <= c < s.ncl + 2 and c not in out:
            out.append(c); c = s.fat(c)
        else:
            if c < s.eoc and not (2 <= c < s.ncl + 2): raise AssertionError('bad chain link %x' % c)
            if c in out: raise AssertionError('chain loop')
        return out
    def clus(s, c): return s.data + (c - 2) * s.spc
    def dirbytes(s, c):
        if c == 0: return bytearray(s.d[s.root * 512:(s.root + s.rootsec) * 512])
        return bytearray(b''.join(bytes(s.d[s.clus(k) * 512:(s.clus(k) + s.spc) * 512]) for k in s.chain(c)))
    def entries(s, c):
        raw = s.dirbytes(c)
        lfn = []; res = []
        for i in range(0, len(raw), 32):
            e = raw[i:i + 32]
            if e[0] == 0: break
            if e[0] == 0xE5: lfn = []; continue
            if e[11] == 0x0F:
                lfn.append(bytes(e)); continue
            name = None
            if lfn:
                chk = 0
                for ch in e[:11]: chk = (((chk & 1) << 7) + (chk >> 1) + ch) & 0xFF
                assert all(l[13] == chk for l in lfn), 'LFN checksum mismatch'
                assert lfn[0][0] & 0x40, 'LFN first (last) fragment flag'
                assert [l[0] & 0x3F for l in lfn] == list(range(len(lfn), 0, -1)), 'LFN order'
                chars = b''
                for l in reversed(lfn): chars += l[1:11] + l[14:26] + l[28:32]
                u = chars.decode('utf-16le'); u = u.split('\x00')[0]
                name = u
            lfn = []
            if name is None:
                b8 = e[:8].decode('latin1').rstrip(); b3 = e[8:11].decode('latin1').rstrip()
                name = b8 + ('.' + b3 if b3 else '')
            res.append(dict(name=name, attr=e[11], cl=struct.unpack_from('<H', e, 26)[0],
                            size=struct.unpack_from('<I', e, 28)[0], off=i, raw=bytes(e), dir=c))
        return res
    def find(s, folder, name=None):
        for e in s.entries(0):
            if e['name'].lower() == folder.lower() and e['attr'] & 0x10:
                if name is None: return e
                for f in s.entries(e['cl']):
                    if f['name'].lower() == name.lower(): return f
        return None
    def read(s, e):
        if e['size'] == 0: return b''
        out = b''.join(bytes(s.d[s.clus(k) * 512:(s.clus(k) + s.spc) * 512]) for k in s.chain(e['cl']))
        assert len(out) >= e['size']
        return out[:e['size']]
    def verify(s):
        for copy in range(1, s.nf):
            a = s.d[s.rsv * 512:(s.rsv + s.fsz) * 512]; b = s.d[(s.rsv + copy * s.fsz) * 512:(s.rsv + (copy + 1) * s.fsz) * 512]
            assert a == b, 'FAT copies differ'
        used = {}
        def walk(c, path):
            for e in s.entries(c):
                if e['name'] in ('.', '..'): continue
                p = path + '/' + e['name']
                ch = s.chain(e['cl']) if e['cl'] else []
                if e['attr'] & 0x10:
                    assert ch, 'empty dir ' + p
                    for k in ch: assert k not in used, 'cross-linked %s' % p; used[k] = p
                    walk(e['cl'], p)
                else:
                    need = (e['size'] + s.spc * 512 - 1) // (s.spc * 512)
                    assert len(ch) == need, '%s: size %d needs %d clusters, chain has %d' % (p, e['size'], need, len(ch))
                    for k in ch: assert k not in used, 'cross-linked %s' % p; used[k] = p
        walk(0, '')
        for c in range(2, s.ncl + 2):
            if s.fat(c) != 0: assert c in used, 'lost cluster %d' % c
        return len(used)
    def alloc(s):
        for c in range(2, s.ncl + 2):
            if s.fat(c) == 0: s.setfat(c, 0xFFF if s.t == 12 else 0xFFFF); return c
        raise RuntimeError('full')
    def add(s, folder, name, data):
        f = s.find(folder); assert f, folder
        cl = []
        for i in range(0, len(data), s.spc * 512):
            cl.append(s.alloc())
        for a, b in zip(cl, cl[1:]): s.setfat(a, b)
        for i, c in enumerate(cl):
            blk = data[i * s.spc * 512:(i + 1) * s.spc * 512].ljust(s.spc * 512, b'\0')
            s.d[s.clus(c) * 512:(s.clus(c) + s.spc) * 512] = blk
        # short alias ~1 + LFN, like Windows
        base = ''.join(ch for ch in name.upper() if ch.isascii() and ch.isalnum())[:6] or 'FILE'
        ext = name.rsplit('.', 1)[-1].upper()[:3] if '.' in name else ''
        n = 1
        existing = {e['raw'][:11] for e in s.entries(f['cl'])}
        while True:
            sh = (base + '~%d' % n).ljust(8) + ext.ljust(3)
            if sh.encode() not in existing: break
            n += 1
        chk = 0
        for ch in sh.encode(): chk = (((chk & 1) << 7) + (chk >> 1) + ch) & 0xFF
        u = name.encode('utf-16le') + b'\0\0'
        nfrag = (len(name) + 1 + 12) // 13
        u = u.ljust(nfrag * 26, b'\xff')
        ents = []
        for i in range(nfrag, 0, -1):
            part = u[(i - 1) * 26:i * 26]
            e = bytearray(32); e[0] = i | (0x40 if i == nfrag else 0); e[11] = 0x0F; e[13] = chk
            e[1:11] = part[0:10]; e[14:26] = part[10:22]; e[28:32] = part[22:26]
            ents.append(bytes(e))
        e = bytearray(32); e[:11] = sh.encode(); e[11] = 0x20
        struct.pack_into('<H', e, 26, cl[0] if cl else 0); struct.pack_into('<I', e, 28, len(data))
        ents.append(bytes(e))
        # find free run in the directory (grow with a new cluster if needed)
        raw = s.dirbytes(f['cl']); i = 0
        while i < len(raw) and raw[i] not in (0,) : i += 32
        need = len(ents) * 32
        if f['cl'] and i + need > len(raw):
            c = s.alloc(); s.setfat(s.chain(f['cl'])[-1], c)
            s.d[s.clus(c) * 512:(s.clus(c) + s.spc) * 512] = bytes(s.spc * 512)
            raw = s.dirbytes(f['cl'])
        ch = s.chain(f['cl']); pos = i
        for blob_i, blob in enumerate(ents):
            p = pos + blob_i * 32
            k = ch[p // (s.spc * 512)]
            o = s.clus(k) * 512 + p % (s.spc * 512)
            s.d[o:o + 32] = blob
    def save(s): open(s.path, 'wb').write(s.d)

if __name__ == '__main__':
    cmd, img = sys.argv[1], sys.argv[2]
    f = Fat(img)
    if cmd == 'check':
        n = f.verify(); print('fat ok: FAT%d, %d clusters used' % (f.t, n))
    elif cmd == 'ls':
        for e in f.entries(0) if len(sys.argv) < 4 else f.entries(f.find(sys.argv[3])['cl']):
            print('%-40s %8d %s' % (e['name'], e['size'], 'DIR' if e['attr'] & 0x10 else ''))
    elif cmd == 'cat':
        sys.stdout.buffer.write(f.read(f.find(sys.argv[3], sys.argv[4])))
    elif cmd == 'add':
        f.add(sys.argv[3], sys.argv[4], open(sys.argv[5], 'rb').read()); f.save(); f.verify()
