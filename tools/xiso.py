#!/usr/bin/env python3
"""List or extract an Xbox 360 disc image (XDVDFS).  xiso.py IMAGE [OUTDIR] [glob ...]"""
import sys, os, struct, fnmatch
SEC = 2048
f = open(sys.argv[1], 'rb')
out = sys.argv[2] if len(sys.argv) > 2 else None
globs = [g.lower() for g in sys.argv[3:]]
for base in (0, 0xFD90000, 0x2080000, 0x18300000, 0x89D80000):
    f.seek(base + 32 * SEC)
    h = f.read(28)
    if h[:20] == b'MICROSOFT*XBOX*MEDIA':
        break
else:
    sys.exit('no game partition found')
print('# partition at 0x%X' % base, file=sys.stderr)
root, size = struct.unpack('<II', h[20:28])

def entries(sector, size):
    f.seek(base + sector * SEC)
    d = f.read(size)
    seen, todo = set(), [0]
    while todo:
        o = todo.pop()
        if o in seen or o + 14 > len(d):
            continue
        seen.add(o)
        l, r, s, n, a, k = struct.unpack_from('<HHIIBB', d, o)
        if l == 0xFFFF:
            continue
        yield d[o + 14:o + 14 + k].decode('latin1'), s, n, a
        if l: todo.append(l * 4)
        if r: todo.append(r * 4)

def walk(sector, size, path):
    for name, s, n, a in sorted(entries(sector, size)):
        if name in ('', '.', '..') or '/' in name or '\\' in name or '\0' in name:
            sys.exit('bad name in image: %r' % name)
        p = path + name
        if a & 0x10:
            if n: walk(s, n, p + '/')
            continue
        if globs and not any(fnmatch.fnmatch(p.lower(), g) for g in globs):
            continue
        print('%12d %8d %s' % (n, s, p))
        if out:
            t = os.path.join(out, p)
            os.makedirs(os.path.dirname(t), exist_ok=True)
            f.seek(base + s * SEC)
            with open(t, 'wb') as g:
                while n:
                    b = f.read(min(n, 1 << 24))
                    if not b: sys.exit('image is cut short at ' + p)
                    g.write(b); n -= len(b)
walk(root, size, '')
