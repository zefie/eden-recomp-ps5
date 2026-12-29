#!/usr/bin/env python3
"""String references in a range of guest code, following lis/addi/ori/mr with offsets.  strref.py image.bin init.cpp FROM TO"""
import sys, struct, re, bisect
img = open(sys.argv[1], 'rb').read(); B = 0x82000000; lo, hi = int(sys.argv[3], 16), int(sys.argv[4], 16)
F = sorted({int(a, 16) for a in re.findall(r'\{ 0x([0-9A-F]{8}), \w+ \}', open(sys.argv[2]).read())}); FS = set(F)
sx = lambda v: (v & 0x7FFF) - (v & 0x8000)
def text(a):
    o = a - B
    if not 0x400 <= o < 0x8D3000: return None
    e = img.find(b'\0', o, o + 80); s = img[o:e] if e > 0 else b''
    return s.decode() if len(s) > 3 and all(32 <= c < 127 or c in (9, 10, 13) for c in s) else None
r = {}
for a in range(lo, hi, 4):
    if a in FS: r = {}; print('sub_%08X' % a)
    w = struct.unpack_from('>I', img, a - B)[0]; op, d, s, i = w >> 26, w >> 21 & 31, w >> 16 & 31, w & 0xFFFF
    v = None
    if op == 15: v = (i << 16 if s == 0 else r[s] + (sx(i) << 16) if s in r else None)
    elif op == 14 and s in r: v = r[s] + sx(i)
    elif op == 31 and (w >> 1 & 0x3FF) == 444 and d == (w >> 11 & 31): d = s; v = r.get(w >> 21 & 31)
    elif op == 18 and w & 1:
        t = (a + (((w & 0x3FFFFFC) ^ 0x2000000) - 0x2000000)) & 0xFFFFFFFF
        if '-c' in sys.argv: print('  %08X call %08X' % (a, t))
        for k in list(r):
            if k < 13: del r[k]
        continue
    elif op in (32, 34, 40, 42, 46, 48, 50, 58, 31, 21, 20, 23, 30, 7, 8, 12, 13): v = None; d = s if op in (31, 21, 20, 23, 30) else d
    else: continue
    if v is None: r.pop(d, None)
    else:
        r[d] = v & 0xFFFFFFFF; t = text(r[d])
        if op == 14 and t: print('  %08X %r' % (a, t))
