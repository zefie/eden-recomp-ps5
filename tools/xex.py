import sys
d=open(sys.argv[1],'rb').read(); u=lambda o,n=4:int.from_bytes(d[o:o+n],'big')
print('magic',d[:4],'flags',hex(u(4)),'pe',hex(u(8)),'sec',hex(u(16)),'nopt',u(20))
names={0x3ff:'fileformat',0x10100:'entry',0x10201:'base',0x103ff:'imports',0x200ff:'staticlibs',0x20200:'stack',0x30000:'sysflags',0x40006:'execinfo',0x183ff:'pename',0x20104:'tls'}
for i in range(u(20)):
    k,v=u(24+i*8),u(28+i*8); print(hex(k),names.get(k,''),hex(v))
    if k==0x3ff: print('   enc',u(v+4,2),'comp',u(v+6,2),'(1 basic,2 lzx)')
    if k==0x200ff:
        for j in range((u(v)-4)//16):
            o=v+4+j*16; print('   ',d[o:o+8].rstrip(b'\0').decode(),u(o+8,2),u(o+10,2),u(o+12,2))
    if k==0x103ff: print('   ',d[v+12:v+12+u(v+4)])
    if k==0x183ff: print('   ',d[v+4:v+4+u(v)])
print('image size',hex(u(u(16)+4)))
