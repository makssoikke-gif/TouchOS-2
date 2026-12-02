#!/usr/bin/env python3
"""Re-pack a baseline JPEG with restart markers (DRI), without changing the pixels. Test helper for the decoder."""
import struct, sys

def parse(d):
    i = 2; tabs = {}; sof = None; sos = None; dri = 0; head = []
    while True:
        assert d[i] == 0xFF
        m = d[i + 1]; l = struct.unpack('>H', d[i + 2:i + 4])[0]; seg = d[i + 4:i + 2 + l]
        if m == 0xC4:
            p = 0
            while p < len(seg):
                tc = seg[p]; cnt = seg[p + 1:p + 17]; n = sum(cnt); vals = seg[p + 17:p + 17 + n]; p += 17 + n
                tabs[tc] = (cnt, vals)
        elif m in (0xC0, 0xC1): sof = seg
        elif m == 0xDA: sos = seg; i += 2 + l; break
        elif m == 0xDD: dri = struct.unpack('>H', seg)[0]
        if m != 0xDD: head.append(d[i:i + 2 + l])
        i += 2 + l
    return tabs, sof, sos, d[i:], head

def codes(cnt, vals):
    enc, dec = {}, {}; code = 0; k = 0
    for l in range(1, 17):
        for _ in range(cnt[l - 1]):
            enc[vals[k]] = (code, l); dec[(code, l)] = vals[k]; code += 1; k += 1
        code <<= 1
    return enc, dec

def main(src, dst, interval):
    d = open(src, 'rb').read()
    tabs, sof, sos, ent, head = parse(d)
    ncomp = sof[5]; comps = [(sof[6 + 3 * i], sof[7 + 3 * i] >> 4, sof[7 + 3 * i] & 15) for i in range(ncomp)]
    H, W = struct.unpack('>HH', sof[1:5])
    sel = {sos[1 + 2 * i]: (sos[2 + 2 * i] >> 4, sos[2 + 2 * i] & 15) for i in range(sos[0])}
    hmax = max(c[1] for c in comps); vmax = max(c[2] for c in comps)
    if ncomp == 1: comps = [(comps[0][0], 1, 1)]; hmax = vmax = 1
    mcus = ((W + 8 * hmax - 1) // (8 * hmax)) * ((H + 8 * vmax - 1) // (8 * vmax))
    # unstuff
    raw = bytearray(); i = 0
    while i < len(ent):
        if ent[i] == 0xFF:
            if ent[i + 1] == 0: raw.append(0xFF); i += 2; continue
            break
        raw.append(ent[i]); i += 1
    tail = ent[i:]
    bits = ''.join('{:08b}'.format(b) for b in raw); pos = 0
    dec = {k: codes(*v)[1] for k, v in tabs.items()}; enc = {k: codes(*v)[0] for k, v in tabs.items()}
    def sym(tab):
        nonlocal pos
        code = 0
        for l in range(1, 17):
            code = (code << 1) | (bits[pos] == '1'); pos += 1
            if (code, l) in dec[tab]: return dec[tab][(code, l)]
        raise ValueError('bad code')
    def rbits(n):
        nonlocal pos
        v = int(bits[pos:pos + n], 2) if n else 0; pos += n; return v
    pred = [0] * ncomp; blocks = []
    for m in range(mcus):
        for ci, (cid, h, v) in enumerate(comps):
            dct, act = sel[cid]
            for _ in range(h * v):
                t = sym(0x00 + dct); diff = rbits(t)
                if t and diff < (1 << (t - 1)): diff -= (1 << t) - 1
                pred[ci] += diff; dcabs = pred[ci]; ac = []; k = 1
                while k < 64:
                    rs = sym(0x10 + act); r, s = rs >> 4, rs & 15
                    if s == 0:
                        ac.append((rs, 0, 0))
                        if r == 15: k += 16; continue
                        break
                    val = rbits(s); ac.append((rs, val, s)); k += r + 1
                blocks.append((m, ci, dct, act, dcabs, ac))
    out = ''; pred = [0] * ncomp; rst = 0; res = bytearray(); cur_m = 0
    def flush(final):
        nonlocal out
        pad = (-len(out)) % 8; out += '1' * pad
        for j in range(0, len(out), 8):
            b = int(out[j:j + 8], 2); res.append(b)
            if b == 0xFF: res.append(0)
        out = ''
    last = -1
    for (m, ci, dct, act, dcabs, ac) in blocks:
        if m != last:
            if interval and m and m % interval == 0:
                flush(False); res.extend([0xFF, 0xD0 + (rst & 7)]); rst += 1; pred = [0] * ncomp
            last = m
        diff = dcabs - pred[ci]; pred[ci] = dcabs
        t = abs(diff).bit_length(); c, l = enc[0x00 + dct][t]; out += format(c, '0%db' % l)
        if t: out += format(diff if diff > 0 else diff + (1 << t) - 1, '0%db' % t)
        for (rs, val, s) in ac:
            c, l = enc[0x10 + act][rs]; out += format(c, '0%db' % l)
            if s: out += format(val, '0%db' % s)
    flush(True)
    drisegs = b'\xff\xdd\x00\x04' + struct.pack('>H', interval)
    # insert DRI before SOS
    hdr = d[:2] + b''.join(head) + drisegs
    sosseg = b'\xff\xda' + struct.pack('>H', len(sos) + 2) + sos
    open(dst, 'wb').write(hdr + sosseg + bytes(res) + b'\xff\xd9')

main(sys.argv[1], sys.argv[2], int(sys.argv[3]))
