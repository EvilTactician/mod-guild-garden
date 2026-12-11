import struct
class Dbc:
    def __init__(s,p):
        d=open(p,'rb').read(); m,s.n,s.f,s.rs,s.ss=struct.unpack('<4s4I',d[:20]); assert m==b'WDBC'
        s.recs=[bytearray(d[20+i*s.rs:20+(i+1)*s.rs]) for i in range(s.n)]
        s.strs=bytearray(d[20+s.n*s.rs:])
    def u(s,r,i): return struct.unpack_from('<I',r,i*4)[0]
    def i32(s,r,i): return struct.unpack_from('<i',r,i*4)[0]
    def fl(s,r,i): return struct.unpack_from('<f',r,i*4)[0]
    def set(s,r,i,v): struct.pack_into('<I' if v>=0 else '<i',r,i*4,v)
    def str(s,off): e=s.strs.index(b'\0',off); return s.strs[off:e].decode('utf8','replace')
    def add_str(s,t):
        if not t: return 0
        o=len(s.strs); s.strs+=t.encode()+b'\0'; return o
    def find(s,id):
        for r in s.recs:
            if s.u(r,0)==id: return r
    def save(s,p):
        open(p,'wb').write(struct.pack('<4s4I',b'WDBC',len(s.recs),s.f,s.rs,len(s.strs))+b''.join(s.recs)+bytes(s.strs))
