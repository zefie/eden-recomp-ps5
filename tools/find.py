import sys,re,os
root=sys.argv[1]
for d,_,fs in os.walk(root):
    for f in fs:
        p=os.path.join(d,f); b=open(p,'rb').read()
        for k in ('xenon','xbla','live arcade','xbox','logo'):
            for tag,enc in (('ascii','latin1'),('utf16be','utf-16-be'),('utf16le','utf-16-le')):
                ms=[m.start() for m in re.finditer(re.escape(k.encode(enc)),b,re.I)]
                if ms:
                    c=b[max(0,ms[0]-24):ms[0]+48]
                    print(os.path.relpath(p,root),k,tag,len(ms),hex(ms[0]),''.join(chr(x) if 32<=x<127 else '.' for x in c))
