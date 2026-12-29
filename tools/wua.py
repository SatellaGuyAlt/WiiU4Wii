#!/usr/bin/env python3
# Lists or extracts a Cemu .wua (ZArchive):  wua.py file.wua [-x outdir [path-prefix]]
import struct,sys,os,zstandard
class Wua:
    def __init__(s,path):
        s.f=open(path,'rb'); n=s.f.seek(0,2); s.f.seek(n-144); ft=s.f.read(144)
        o=struct.unpack('>12Q',ft[:96]); tot,ver,mag=struct.unpack('>QII',ft[128:])
        if mag!=0x169f52d6 or ver!=0x61bf3a01 or tot!=n: raise SystemExit('not a ZArchive (or damaged)')
        rd=lambda i:(s.f.seek(o[2*i]),s.f.read(o[2*i+1]))[1]
        s.base=o[0]; rec=rd(1); s.names=rd(2); s.tree=rd(3); s.off=[]
        for i in range(0,len(rec),40):
            b,*z=struct.unpack('>Q16H',rec[i:i+40])
            for k in z: s.off.append((b,k+1)); b+=k+1
        s.d=zstandard.ZstdDecompressor(); s.last=(-1,b'')
    def name(s,o):
        if o==0x7fffffff: return ''
        n=s.names[o]; o+=1
        if n&0x80: n=n&0x7f|s.names[o]<<7; o+=1
        return s.names[o:o+n].decode()
    def walk(s,i=0,p=''):
        t,a,b,c,d=struct.unpack('>IIIHH',s.tree[16*i:16*i+16]); q=(p+'/'+s.name(t&0x7fffffff)).strip('/')
        if t>>31: yield q,a|d<<32,b|c<<32
        else:
            for k in range(a,a+b): yield from s.walk(k,q)
    def block(s,i):
        if s.last[0]!=i:
            b,z=s.off[i]; s.f.seek(s.base+b); x=s.f.read(z)
            s.last=(i,x if z==65536 else s.d.decompress(x,65536))
        return s.last[1]
    def read(s,off,n):
        while n: x=s.block(off>>16)[off&65535:][:n]; yield x; off+=len(x); n-=len(x)
if __name__=='__main__':
    if len(sys.argv)<2: sys.exit('usage: wua.py game.wua            list the files\n       wua.py game.wua -x out     unpack into out/')
    w=Wua(sys.argv[1]); out=sys.argv[3] if len(sys.argv)>3 else None; pre=sys.argv[4] if len(sys.argv)>4 else ''
    for q,o,n in w.walk():
        if not q.startswith(pre): continue
        if not out: print(f'{n:12} {q}'); continue
        if '..' in q.split('/'): continue
        t=os.path.join(out,q); os.makedirs(os.path.dirname(t),exist_ok=True)
        with open(t,'wb') as f:
            for x in w.read(o,n): f.write(x)
