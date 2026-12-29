#!/usr/bin/env python3
"""Lists the kernel and XAM functions a XEX imports, by name, and what the engine has for each.
imports.py default.xex image.bin rexglue-sdk"""
import sys, re, glob, collections
d = open(sys.argv[1], 'rb').read(); img = open(sys.argv[2], 'rb').read(); sdk = sys.argv[3]
u = lambda b, o, n=4: int.from_bytes(b[o:o+n], 'big')
opt = {u(d, 24+i*8): u(d, 28+i*8) for i in range(u(d, 20))}
o = opt[0x103FF]; ss, cnt = u(d, o+4), u(d, o+8)
names = [x.decode() for x in d[o+12:o+12+ss].split(b'\0') if x]
tables = {}
for p in glob.glob(sdk + '/src/**/export_table*.inc', recursive=True):
    t = {}
    for l in open(p):
        m = re.search(r'0x([0-9A-Fa-f]{8})\s*,\s*(\w+)', l)
        if m: t[int(m[1], 16) & 0xFFFF] = m[2]
    tables[p.split('/')[-2].replace('xam', 'xam.xex').replace('xboxkrnl', 'xboxkrnl.exe')] = t
src = collections.defaultdict(list)
for p in glob.glob(sdk + '/src/**/*.cpp', recursive=True):
    for i, l in enumerate(open(p, errors='replace')):
        for m in re.finditer(r'(REX_\w+)\(\s*(?:__imp__)?(\w+)', l): src[m[2]].append(m[1])
p = o + 12 + ss
for _ in range(cnt):
    size, lib, n = u(d, p), names[u(d, p+36, 2)], u(d, p+38, 2)
    seen = set()
    for i in range(n):
        a = u(d, p+40+i*4) - 0x82000000; v = u(img, a); k = v & 0xFFFF
        if k in seen: continue
        seen.add(k); name = tables.get(lib, {}).get(k, 'ordinal_%X' % k)
        print('%-13s %4X %-44s %s' % (lib, k, name, ','.join(sorted(set(src.get(name, ['MISSING']))))))
    p += size
