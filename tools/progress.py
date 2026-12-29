#!/usr/bin/env python3
"""Where a run got to: the folders the game opened files in, by time.  progress.py run.log (made with --log.level=trace)"""
import re, sys
last = None; first = None
for l in open(sys.argv[1], errors='replace'):
    m = re.match(r'\S+ (\d+):(\d+):([\d.]+) T kernel +\S+ NtCreateFile path=(\S+)', l)
    if not m: continue
    t = int(m[1])*3600 + int(m[2])*60 + float(m[3]); first = first or t
    p = m[4].replace('\\', '/').split('/'); 
    k = '/'.join(p[:6]) if p[-1].endswith('wmv') else '/'.join(p[:-1][:5] if 'stage' in p else p[:-1][:2])
    if k != last: print('%6.1f %s' % (t-first, k))
    last = k
