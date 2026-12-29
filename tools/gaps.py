# list code ranges not covered by any function, and intra-function branch targets 8 bytes apart (merged thunks)
import re,sys
t=open(sys.argv[1]).read()
f=sorted({int(a,16) for a in re.findall(r'\{ 0x([0-9A-F]{8}), sub_',t)})
print(len(f),'functions',hex(f[0]),hex(f[-1]))
