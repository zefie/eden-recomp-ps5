# find strings, then lis/addi pairs and data words that reference them; report the owning function
import sys,struct,re,bisect
img=open(sys.argv[1],'rb').read(); init=open(sys.argv[2]).read(); B=0x82000000
F=sorted(int(a,16) for a in re.findall(r'\{ 0x([0-9A-F]{8}), \w+ \}',init)); W=struct.unpack('>%dI'%(len(img)//4),img)
own=lambda a:F[bisect.bisect_right(F,a)-1]
for s in sys.argv[3:]:
    T=set()
    for enc in('latin1','utf-16-be'):
        i=-1
        while (i:=img.find(s.encode(enc),i+1))>=0:
            z=1 if enc=='latin1' else 2
            while i>=z and img[i-z:i]!=bytes(z): i-=z
            if B+i in T: break
            T.add(B+i); break
    for t in sorted(T):
        print(s,hex(t))
        for i,v in enumerate(W):
            if v==t: print('   data',hex(B+4*i))
        for i in range(0x250000//4,(F[-1]-B)//4):
            v=W[i]
            if v>>26==15 and (v>>16)&31==0:
                r=(v>>21)&31; hi=(v&0xffff)<<16
                for j in range(i+1,i+24):
                    x=W[j]
                    if x>>26==14 and (x>>16)&31==r:
                        lo=x&0xffff; lo-=(lo&0x8000)<<1
                        if (hi+lo)&0xffffffff==t: print('   code',hex(B+4*j),'in sub_%08X'%own(B+4*j))
                    if (x>>21)&31==r and x>>26 in(15,14): break
