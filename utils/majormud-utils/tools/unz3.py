"""InstallShield 3 .Z reader (PKWARE DCL implode)."""
import struct
def _tab(rep):
    lens=[]
    for b in rep: lens+= [b&15]*((b>>4)+1)
    cnt=[0]*16
    for l in lens: cnt[l]+=1
    off=[0]*16
    for i in range(1,15): off[i+1]=off[i]+cnt[i]
    sym=[0]*len(lens)
    for s,l in enumerate(lens):
        if l: sym[off[l]]=s; off[l]+=1
    return cnt,sym
LIT=_tab([11,124,8,7,28,7,188,13,76,4,10,8,12,10,12,10,8,23,8,9,7,6,7,8,7,6,55,8,23,24,12,11,7,9,11,12,6,7,22,5,7,24,6,11,9,6,7,22,7,11,38,7,9,8,25,11,8,11,9,12,8,12,5,38,5,38,5,11,7,5,6,21,6,10,53,8,7,24,10,27,44,253,253,253,252,252,252,13,12,45,12,45,12,61,12,45,44,173])
LEN=_tab([2,35,36,53,38,23]); DIST=_tab([2,20,53,230,247,151,248])
BASE=[3,2,4,5,6,7,8,9,10,12,16,24,40,72,136,264]; EXTRA=[0]*8+[1,2,3,4,5,6,7,8]
def explode(d):
    pos=2; buf=0; n=0; out=bytearray(); lit=d[0]; dic=d[1]
    def bits(k):
        nonlocal pos,buf,n
        while n<k: buf|=d[pos]<<n; pos+=1; n+=8
        v=buf&((1<<k)-1); buf>>=k; n-=k; return v
    def dec(t):
        cnt,sym=t; code=first=idx=0; l=1
        while True:
            code|=bits(1)^1
            c=cnt[l]
            if code<first+c: return sym[idx+code-first]
            idx+=c; first=(first+c)<<1; code<<=1; l+=1
    while True:
        if bits(1):
            s=dec(LEN); L=BASE[s]+bits(EXTRA[s])
            if L==519: return bytes(out)
            s=2 if L==2 else dic
            D=(dec(DIST)<<s)+bits(s)+1
            for _ in range(L): out.append(out[-D])
        else: out.append(dec(LIT) if lit else bits(8))
def entries(z):
    assert z[:4]==b'\x13\x5d\x65\x8c'
    nf=struct.unpack_from('<H',z,12)[0]; toc=struct.unpack_from('<I',z,0x29)[0]; nd=struct.unpack_from('<H',z,0x31)[0]
    p=toc; dirs=[]
    for _ in range(nd):
        c,cs,nl=struct.unpack_from('<HHH',z,p); dirs.append((z[p+6:p+6+nl].decode(),c)); p+=cs
    for _ in range(nf):
        di,us,cs,of,dt,tm,at,ch=struct.unpack_from('<HIIIHHIH',z,p+1); nl=z[p+29]
        yield dirs[di][0] if di<len(dirs) else di,z[p+30:p+30+nl].decode('latin-1'),us,cs,of,dt,tm; p+=ch
def read(z,name):
    for d,n,us,cs,of,dt,tm in entries(z):
        if n.lower()==name.lower():
            r=explode(z[of:of+cs]); assert len(r)==us; return r
    raise KeyError(name)
if __name__=='__main__':
    import sys
    z=open(sys.argv[1],'rb').read()
    for e in entries(z): print(e[0],e[1],e[2],e[3],'%04d-%02d-%02d %02d:%02d:%02d'%((e[5]>>9)+1980,e[5]>>5&15,e[5]&31,e[6]>>11,e[6]>>5&63,(e[6]&31)*2))
    for n in sys.argv[3:]: open(sys.argv[2]+'/'+n,'wb').write(read(z,n))
