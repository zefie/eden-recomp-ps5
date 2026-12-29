import re,sys,struct,collections
img=open(sys.argv[1],'rb').read(); init=open(sys.argv[2]).read(); B=0x82000000
F={int(a,16) for a in re.findall(r'\{ 0x([0-9A-F]{8}), \w+ \}',init)}
lo,hi=0x82250000,max(F)
W=struct.unpack('>%dI'%(len(img)//4),img)
m=collections.defaultdict(list)
for i,v in enumerate(W):
    a=B+4*i
    if lo<=a<hi or v&3 or not lo<=v<hi or v in F: continue
    near=sum(1 for d in(-2,-1,1,2) if 0<=i+d<len(W) and W[i+d] in F)
    m[v].append((a,near))
print(len(m),'unregistered pointers')
g={v:r for v,r in m.items() if any(n for _,n in r)}
print(len(g),'next to real function pointers')
for v in sorted(g):
    k=(v-B)//4; print('%08x'%v,'refs',len(g[v]),'at %08x'%g[v][0][0],'prev %08x |'%W[k-1],' '.join('%08x'%x for x in W[k:k+5]))
