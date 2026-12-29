#!/usr/bin/env python3
"""Disassembles guest code with addresses.  dis.py image.bin START [COUNT]"""
import sys, subprocess
img = open(sys.argv[1], 'rb').read(); a = int(sys.argv[2], 16); n = int(sys.argv[3], 0) if len(sys.argv) > 3 else 40
b = img[a-0x82000000:a-0x82000000+n*4]
src = '\n'.join(' '.join('0x%02x' % x for x in b[i:i+4]) for i in range(0, len(b), 4))
# one tool run per word would be slow: bad words are found from the warnings' line numbers
r = subprocess.run(['llvm-mc-22', '-disassemble', '-triple=powerpc64', '-mcpu=pwr7'], input=src, capture_output=True, text=True)
bad = {int(l.split(':')[1]) - 1 for l in r.stderr.splitlines() if 'warning: invalid' in l}
out = [l.strip().replace('\t', ' ') for l in r.stdout.splitlines() if l.strip() and not l.strip().startswith('.')]
it = iter(out)
for i in range(len(b) // 4):
    w = int.from_bytes(b[i*4:i*4+4], 'big'); t = '(unknown to llvm)' if i in bad else next(it, '?')
    op = w >> 26
    if op == 18: d = w & 0x3FFFFFC; d -= (d & 0x2000000) << 1; t += '   -> %08X' % ((a+i*4+d) & 0xFFFFFFFF)
    if op == 16: d = w & 0xFFFC; d -= (d & 0x8000) << 1; t += '   -> %08X' % ((a+i*4+d) & 0xFFFFFFFF)
    print('%08X %08X %s' % (a+i*4, w, t))
