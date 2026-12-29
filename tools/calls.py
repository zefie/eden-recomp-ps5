#!/usr/bin/env python3
"""Who calls, jumps to, or points at a guest address.  calls.py image.bin generated/default/eden_init.cpp ADDR..."""
import sys, struct, re, bisect
img = open(sys.argv[1], 'rb').read(); B = 0x82000000; W = struct.unpack('>%dI' % (len(img)//4), img)
F = sorted({int(a, 16) for a in re.findall(r'\{ 0x([0-9A-F]{8}), \w+ \}', open(sys.argv[2]).read())})
own = lambda a: F[bisect.bisect_right(F, a)-1]
T = {int(x, 16) for x in sys.argv[3:]}
for i, v in enumerate(W):
    a = B + 4*i
    if v in T: print('%08X pointer at %08X' % (v, a))
    if v >> 26 == 18 and not v & 2 and F[0] <= a:
        t = (a + (((v & 0x3fffffc) ^ 0x2000000) - 0x2000000)) & 0xffffffff
        if t in T: print('%08X %s at %08X in sub_%08X' % (t, 'called' if v & 1 else 'jumped to', a, own(a)))
# lis/addi pairs
for i in range((F[0]-B)//4, (F[-1]-B)//4):
    if W[i] >> 26 == 15 and not W[i] >> 16 & 31:
        r = W[i] >> 21 & 31; h = (W[i] & 0xFFFF) << 16
        for k in range(1, 12):
            v = W[i+k]
            if v >> 26 in (14, 32, 36, 48, 52, 34, 38, 40, 44) and (v >> 16 & 31) == r:
                t = (h + ((v & 0xFFFF) ^ 0x8000) - 0x8000) & 0xFFFFFFFF
                if t in T: print('%08X %s at %08X in sub_%08X' % (t, {14:'address taken', 32:'read', 36:'written', 48:'read', 52:'written', 34:'read', 38:'written', 40:'read', 44:'written'}[v >> 26], B+4*(i+k), own(B+4*i)))
