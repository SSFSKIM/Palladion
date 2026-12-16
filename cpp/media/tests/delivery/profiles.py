"""Calibrate pinned Rice headers, verify all relocated positions and live sparse files."""
from contextlib import contextmanager
import ctypes as c
from hashlib import sha256
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import delivery as d
from grid import encode

lib = d.lib
lib.start_mini.argtypes = [c.POINTER(d.ptr), d.num, d.num]
lib.piece.argtypes = [d.ptr,d.num,d.num,d.num,c.POINTER(d.ptr),c.POINTER(d.num)]
for f in (lib.release_mini,lib.end_mini,lib.drop_mini):
    f.argtypes = [d.ptr]
lib.drop_mini.restype = None
lib.live_bytes.restype = c.c_size_t
trim = c.CDLL(None).malloc_trim

# Rice framing and CRC convention from 695265c2a:cpp/media/tests/sparse/rice.py.
REV = bytes(int(f'{i:08b}'[::-1],2) for i in range(256))


def crc(blob):
    value = zlib.crc32(blob.translate(REV),0xffffffff)^0xffffffff
    return value.to_bytes(4,'little').translate(REV)


def relocate(piece, head):
    body = head + piece[2:-8]
    data = body + len(body).to_bytes(3,'big') + bytes(1)
    return data + crc(data)


def split(packet,n):
    result = []
    for _ in range(n):
        size = d.extent(packet)
        assert 8 < size <= len(packet)
        result.append(packet[-size:])
        packet = packet[:-size]
    assert not packet
    return result[::-1]


@contextmanager
def pool(rgb, n):
    slots = []
    def grow(limit):
        while len(slots) < limit:
            slots.append(d.ptr())
            d.call(lib.start_mini,c.byref(slots[-1]),rgb,n)
        return slots
    try:
        yield grow
        for s in slots:
            d.call(lib.end_mini,s)
    finally:
        for s in slots:
            lib.drop_mini(s)


def tiny(slot,j,i,version):
    data,size = d.ptr(),d.num()
    d.call(lib.piece,slot,j,i,version,c.byref(data),c.byref(size))
    result = c.string_at(data,size.value)
    d.call(lib.release_mini,slot)
    assert d.extent(result) == len(result) and crc(result) == bytes(4)
    return result


def snapshot():
    fields = {}
    with open('/proc/self/status') as f:
        for line in f:
            if line.startswith(('VmRSS:', 'VmSize:')):
                fields[line.split(':')[0]] = int(line.split()[1])*1024
    return lib.live_bytes(), fields['VmRSS'], fields['VmSize']


def memory(rgb,n,peak):
    # Within one pool: previous contexts stay live and advance through
    # whole six-position groups. Test the same payloads at every size.
    trim(0)
    with pool(rgb,n) as grow:
        base = snapshot()
        for count in (1,18,peak):
            slots = grow(count)
            for i in range(6):
                for j, slot in enumerate(slots):
                    tiny(slot,j,i,10)
            delta = [x-y for x,y in zip(snapshot(),base)]
            print('pool', rgb,n,count,'heap+maps/rss/vsize',*delta,flush=True)


def evidence(root,rgb,n,version,frames):
    path,_,_,hashes = encode(root,1,rgb,n,6,version,frames)
    pieces = []
    packet_sha = sha256()
    with d.Reader(path,rgb) as reader:
        for i,expected in enumerate(hashes):
            packet = reader.take(i)
            d.call(lib.prove_single, reader.handle,expected)
            packet_sha.update(sha256(packet).digest())
            pieces.append([(bytes(p[:8]),len(p),sha256(p).digest()) for p in split(packet,n)])
        identity = reader.finish()
    return path,reader.profile,hashes,pieces,identity,packet_sha.digest()


def verify(root,rgb,n,peak):
    seed,profile,_,old,identity,_ = evidence(root,rgb,n,8,6)
    _,config,_,contrast,_,_ = evidence(root,rgb,n,9,1)
    assert profile == config
    with pool(rgb,n) as grow:
        slot, = grow(1)
        dark = [tiny(slot,0,i,8) for i in range(6)]
        light = tiny(slot,0,0,9)
    assert os.path.commonprefix([dark[0],light]) == dark[0][:2]
    # Independent inference: first different byte of constant encodes, and
    # size difference from the same residual in the miniature. Test both.
    lengths = []
    for j in range(n):
        prefix = os.path.commonprefix([old[0][j][0],contrast[0][j][0]])
        assert len(prefix) == old[0][j][1]-len(dark[0])+2 == contrast[0][j][1]-len(light)+2
        lengths.append(len(prefix))
    heads = [[p[0][:k] for p,k in zip(row,lengths,strict=True)] for row in old[:2]]
    for i,row in enumerate(old):
        for j,(_,_,sha) in enumerate(row):
            assert sha256(relocate(dark[i], heads[int(i!=0)][j])).digest() == sha
    print('table',rgb,n, ''.join(map(str,lengths)),
          sha256(b''.join(heads[0]+heads[1])).hexdigest(),flush=True)

    def replacement(slot,j,i):
        data = tiny(slot,j,i,10)
        row = heads[int(i!=0)]
        assert data[:2] == row[0]
        return relocate(data,row[j])

    _,config,_,fresh,_,_ = evidence(root,rgb,n,10,6)
    assert profile == config
    with pool(rgb,n) as grow:
        slots = grow(peak)
        for offset in range(0,n,peak):
            for i in range(6):
                for k,j in enumerate(range(offset,min(offset+peak,n))):
                    piece = replacement(slots[k],j,i)
                    assert sha256(piece).digest() == fresh[i][j][2], (i,j)
    _,config,expected,_,_,ordered = evidence(root,rgb,n,11,6)
    assert profile == config
    marked = [j for j in range(n) if (13*j+7)%n < peak]
    assert len(marked) == peak

    class Checked(d.Reader):
        def pieces(self, i, mask):
            packet = self.take(i)
            parts = split(packet,n)
            assert all(p[:k] == head for p,k,head in zip(parts,lengths,heads[int(i!=0)],strict=True))
            return parts,len(packet)

    def supplier():
        with pool(rgb,n) as grow:
            slots = grow(peak)
            for i in range(6):
                yield {j:replacement(slot,j,i) for slot,j in zip(slots,marked,strict=True)}

    result,work = d.publish(seed,identity,profile,[set(marked)],supplier(),expected,
                            root/'joined.mkv',rgb,reader=Checked,slots=n)
    assert result.packets == ordered
    print('checked',rgb,n,'all',n*6,'mixed',peak*6,work,'final',result.io['read'],
          'maxrss',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,flush=True)


if __name__ == '__main__':
    cases = [(rgb,n,k) for n,k in ((100,28),(225,46),(450,79)) for rgb in (False,True)]
    for args in cases:
        memory(*args)
    for args in cases:
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
            verify(Path(tmp),*args)
