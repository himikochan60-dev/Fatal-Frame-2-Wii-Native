# The program as translated: the original with our few changed instructions (the disc's own file is never changed).
import struct,sys
src,dst=sys.argv[1:3]; d=bytearray(open(src,'rb').read()); h=struct.unpack('>54I',d[:216])
def off(a):
    for i in range(18):
        if h[18+i]<=a<h[18+i]+h[36+i]: return h[i]+a-h[18+i]
    raise SystemExit('no address %08X'%a)
P=[(0x8007DEC0,0x8803001C,0x38000001),(0x8007E10C,None,0x38000001),(0x8007E268,0x8803001C,0x38000001),(0x8007E7F0,0x8804001C,0x38000001),(0x800811C0,0x8803001C,0x38000001)]   # cutscenes and movies can be passed over the first time too: "second game" flag -> yes, in these five places only
for a,old,new in P:
    o=off(a); w=struct.unpack('>I',d[o:o+4])[0]
    if w>>26!=34 or w&0xffff!=0x1c or (old and w!=old): raise SystemExit('%08X is %08X'%(a,w))
    d[o:o+4]=struct.pack('>I',new|(w&0x03e00000))
open(dst,'wb').write(d)
