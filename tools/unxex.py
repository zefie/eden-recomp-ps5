#!/usr/bin/env python3
"""Writes the flat memory image of a XEX with basic compression, with the key in ReXGlue's source.
unxex.py default.xex image.bin"""
import os, re, sys
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
d = open(sys.argv[1], 'rb').read(); u = lambda o, n=4: int.from_bytes(d[o:o+n], 'big')
opt = {u(24+i*8): u(28+i*8) for i in range(u(20))}
pe, sec, ff = u(8), u(16), opt[0x3FF]
def cbc(key, data):
    c = Cipher(algorithms.AES(key), modes.CBC(bytes(16))).decryptor(); return c.update(data) + c.finalize()
body = d[pe:]
if u(ff+4, 2):
    source = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'rexglue-sdk', 'src', 'filesystem', 'xex.cpp')).read()
    keys = [bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})\b', k)) for k in re.findall(r'\{((?:\s*0x[0-9A-Fa-f]{2},?){16})\s*\}', source)]
    retail = next(k for k in keys if any(k))
    key = cbc(retail, d[sec+0x150:sec+0x160])
    body = cbc(key, body[:len(body) & ~15])
if u(ff+6, 2) != 1: sys.exit('compression %d is not handled' % u(ff+6, 2))
out, at = bytearray(), 0
for o in range(ff+8, ff+u(ff), 8):
    n, z = u(o), u(o+4); out += body[at:at+n] + bytes(z); at += n
if out[:2] != b'MZ': sys.exit('wrong key')
open(sys.argv[2], 'wb').write(out); print('image', hex(len(out)))
