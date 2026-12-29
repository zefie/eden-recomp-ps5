import re,sys,struct,collections
img=open(sys.argv[1],'rb').read(); init=open(sys.argv[2]).read(); B=0x82000000
funcs={int(a,16) for a in re.findall(r'\{ 0x([0-9A-F]{8}), \w+ \}',init)}
pe=struct.unpack_from('<I',img,0x3c)[0]; n=struct.unpack_from('<H',img,pe+6)[0]; o=pe+24+struct.unpack_from('<H',img,pe+20)[0]
secs=[]
for i in range(n):
    s=img[o+i*40:o+i*40+40]; vs,va=struct.unpack_from('<II',s,8); ch=struct.unpack_from('<I',s,36)[0]
    secs.append((s[:8].rstrip(b'\0').decode(),va,vs,ch)); print(secs[-1][0],hex(B+va),hex(vs),hex(ch))
code=[(B+v,B+v+s) for _,v,s,c in secs if c&0x20000000]
w=lambda a:struct.unpack_from('>I',img,a-B)[0]
incode=lambda a:any(l<=a<h for l,h in code) and a-B+4<=len(img)
miss=collections.defaultdict(list)
for nme,va,vs,c in secs:
    if c&0x20000000: continue
    for a in range(B+va,min(B+va+vs,B+len(img))-3,4):
        v=w(a)
        if v&3==0 and incode(v) and v not in funcs: miss[v].append((nme,a))
print(len(miss),'code addresses in data with no function')
for v in sorted(miss):
    adj=[x for x in miss[v]]
    # vtable-like: a neighbouring word is a known function
    vt=sum(1 for _,a in adj if any((w(a+d) in funcs) for d in (-4,4) if 0<=a+d-B<len(img)-4))
    print(hex(v),'refs',len(adj),'vtable-like',vt,adj[0][0],' '.join('%08x'%w(v+k) for k in range(-4,16,4)))
