"""One packet per active square group. No cross-frame parking or unused coded tiles."""
from contextlib import contextmanager
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
import ctypes as c
import os
import resource
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import delivery as d
from profiles import snapshot, trim, crc, evidence, split

lib = d.lib
lib.start_group.argtypes = [c.POINTER(d.ptr), d.num, d.num, d.num]
lib.packet_group.argtypes = [d.ptr, c.POINTER(d.num), d.num, d.num, d.num, c.POINTER(d.ptr), c.POINTER(d.num)]
SIZES = {100:(28,17,18), 225:(46,32,30), 450:(79,52,46)}


def bank_sizes(peak):
    return [16]*(peak//16) + [4]*3 + [1]*3


@contextmanager
def bank(rgb,n,sizes):
    slots = []
    try:
        for m in sizes:
            p = d.ptr()
            slots.append((m,p))
            d.call(lib.start_group,c.byref(p),rgb,n,{1:1,4:2,16:4}[m])
        yield slots
        for _,p in slots:
            d.call(lib.end_mini,p)
    finally:
        for _,p in slots:
            lib.drop_mini(p)


def group(handle,ids,i,version):
    size = len(ids)
    data,amount = d.ptr(),d.num()
    d.call(lib.packet_group,handle,(d.num*size)(*ids),size,i,version,c.byref(data),c.byref(amount))
    packet = c.string_at(data,amount.value)
    d.call(lib.release_mini,handle)
    return split(memoryview(packet),size)


def assign(slots,ids):
    todo = ids
    for m,p in slots:
        if len(todo) >= m:
            yield p,todo[:m]
            todo = todo[m:]
    assert not todo


def memory(rgb,n,sizes):
    trim(0)
    before = snapshot()
    with bank(rgb,n,sizes) as slots:
        for i in range(6):
            for p,ids in assign(slots,list(range(sum(sizes)))):
                group(p,ids,i,10)
        print('warm',rgb,n,sizes,'allocated/rss/virtual',
              *[a-b for a,b in zip(snapshot(),before)],flush=True)


def calibrate(rgb,n,seed):
    # Calibration only. One context per shape, two distinct complete
    # histories to infer the prefix and check non-key residual boundaries.
    heads = {}
    with bank(rgb,n,[16,4,1]) as slots:
        for m,p in slots:
            ids = list(range(m))
            dark = [group(p,ids,i,8) for i in range(6)]
            light = [group(p,ids,i,9) for i in range(6)]
            lengths = []
            for j in ids:
                common = os.path.commonprefix([bytes(dark[0][j]),bytes(light[0][j])])
                assert len(common) == len(dark[0][j])-seed[0][0][1]+2
                lengths.append(len(common))
            heads[m] = [[bytes(v[:k]) for v,k in zip(row,lengths)] for row in dark[:2]]
            for i,row in enumerate(dark):
                for j,piece in enumerate(row):
                    prefix = heads[m][int(i!=0)][j]
                    rebuilt = relocate(piece,prefix,seed[i][0][0][:2])
                    assert sha256(rebuilt).digest() == seed[i][0][2]
    return heads


def relocate(piece,source,dest):
    raw = bytes(piece)
    assert raw.startswith(source) and crc(raw) == bytes(4)
    body = dest+raw[len(source):-8]
    data = body+len(body).to_bytes(3,'big')+bytes(1)
    return data+crc(data)


def exercise(root,rgb,n):
    peak,first,second = SIZES[n]
    sizes = bank_sizes(peak)
    # Every promised occupancy has an exact partition, including zero.
    for k in range(peak+1):
        assert sum(len(q) for _,q in assign(zip(sizes,sizes),list(range(k)))) == k

    seed,profile,_,old,identity,_ = evidence(root,rgb,n,8,6)
    _,config,_,fresh,_,_ = evidence(root,rgb,n,10,6)
    assert profile == config
    _,config,truth,_,_,ordered = evidence(root,rgb,n,11,6)
    assert profile == config
    heads = calibrate(rgb,n,old)
    lengths = [size-old[0][0][1]+2 for _,size,_ in old[0]]
    dest_heads = [[v[0][:k] for v,k in zip(row,lengths)] for row in old[:2]]
    calls = 0
    def supply(slots,ids,i):
        nonlocal calls
        result = {}
        for p,subset in assign(slots,ids):
            row = group(p,subset,i,10)
            calls += 1
            for k,j in enumerate(subset):
                data = relocate(row[k],heads[len(row)][int(i!=0)][k],dest_heads[int(i!=0)][j])
                assert sha256(data).digest() == fresh[i][j][2]
                result[j] = data
        assert len(result) == len(ids)
        return result

    # Successive assignments, including idle groups, a clean cut and
    # five-picture terminal cut. Fresh reference addresses all ordinals.
    widths = [first,second,first,15,peak,0,peak]
    count = 0
    calls_per = []
    with bank(rgb,n,sizes) as slots:
        for cut,width in enumerate(widths):
            prior = calls
            ids = sorted((j*13+cut*19)%n for j in range(width))
            for i in range(5 if cut == len(widths)-1 else 6):
                count += len(supply(slots,ids,i))
            calls_per.append(calls-prior)
    print('changing',rgb,n,widths,count,'calls',calls,calls_per,flush=True)

    # Fresh bank after the short tail: parked slots in that bank would
    # not all be at the same entropy boundary. This test writes a real file.
    marked = [j for j in range(n) if (13*j+7)%n < peak]
    def supplier():
        with bank(rgb,n,sizes) as slots:
            for i in range(6):
                yield supply(slots,marked,i)

    class Checked(d.Reader):
        def pieces(self,i,mask):
            packet = self.take(i)
            parts = split(packet,n)
            assert all(piece[:k] == head for piece,k,head in zip(parts,lengths,dest_heads[int(i!=0)]))
            return parts,len(packet)

    calls = 0
    result,work = d.publish(seed,identity,profile,[set(marked)],supplier(),truth,root/'joined.mkv',
                            rgb,reader=Checked,slots=n)
    assert result.packets == ordered
    print('closed',rgb,n,peak*6,'calls',calls,'new',work['replaced'],'final',result.io['read'],
          'maxrss',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,flush=True)


if __name__ == '__main__':
    for n,(peak,_,_) in SIZES.items():
        for rgb in (False,True):
            memory(rgb,n,[1]*peak)
            memory(rgb,n,bank_sizes(peak))
    for n in SIZES:
        for rgb in (False,True):
            with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
                exercise(Path(tmp),rgb,n)
