"""The textures (whole DDS files) inside a .csa animation file: list(data) -> [(name, offset, size)]."""
import struct
def textures(d):
    out=[]; i=-1
    while (i:=d.find(b'DDS |\0\0\0',i+1))>=0:
        h,w=struct.unpack_from('<II',d,i+12); mips=max(1,struct.unpack_from('<I',d,i+28)[0]); cc=d[i+84:i+88]
        b=8 if cc==b'DXT1' else 16; size=128
        for _ in range(mips): size+=max(1,(w+3)//4)*max(1,(h+3)//4)*b; w=max(1,w//2); h=max(1,h//2)
        out.append((d[i-32:i].split(b'\0')[0].decode('latin1'),i,size))
    return out
