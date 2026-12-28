import struct, zlib, numpy as np
def save(path, a, level=6):
    a=np.ascontiguousarray(a,np.uint8); h,w=a.shape[:2]; c={2:0}.get(a.ndim) if a.ndim==2 else {3:2,4:6}[a.shape[2]]
    b=a.reshape(h,-1).astype(np.int16); n=1 if a.ndim==2 else a.shape[2]
    left=np.zeros_like(b); left[:,n:]=b[:,:-n]; up=np.zeros_like(b); up[1:]=b[:-1]
    f=((b-((left+up)>>1))&255).astype(np.uint8)
    raw=np.hstack([np.full((h,1),3,np.uint8),f]).tobytes()
    ch=lambda t,d: struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',w,h,8,c,0,0,0))+ch(b'IDAT',zlib.compress(raw,level))+ch(b'IEND',b''))
