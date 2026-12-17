"""Timed private FFV1 profiles; independent integer/rational clock oracle."""
import ctypes as c
from fractions import Fraction
from hashlib import sha256
import os
from pathlib import Path
import resource
from struct import pack
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parent))
from phase import Activity, Totals, d, encode, lib, num, ptr

RATES = [(30,1),(60,1),(30000,1001),(60000,1001),(24000,1001),(24,1)]
N = 17


class Seal(c.Structure):
    _fields_ = [(x,c.c_ubyte*32) for x in ('file','profile','domain','packets','publication')]
    _fields_ += [(x,d.i64) for x in ('read','end','minimum','maximum','different','ns')]
    _fields_ += [('avg_num',num),('avg_den',num)]


lib.pq_lag_new_rate.argtypes = [*lib.pq_lag_new_depth.argtypes,num,num]
lib.pq_rate_check.argtypes = [c.c_char_p,num,num,num,num,ptr,c.c_size_t,ptr,c.c_size_t,c.POINTER(Seal)]
lib.test_tick.argtypes = [num,num,num]
lib.test_tick.restype = d.i64
lib.test_fault.argtypes = [ptr,num]
lib.test_default.argtypes = []
lib.test_default.restype = None


def tick(i,rate):
    t = Fraction(1000*i*rate[1],rate[0])
    return int(t+Fraction(1,2))


def clock_controls():
    for r in RATES:
        for i in [*range(1002),1000001,2147483647]:
            assert lib.test_tick(i,*r)==tick(i,r)
    assert tick(12,(24000,1001))==tick(15,(30000,1001))==tick(30,(60000,1001))==501
    for bad in [(0,1),(1,0),(-60,1),(120,2),(1001,1)]:
        job = ptr()
        path = Path(os.environ['PALLADION_RUNTIME_DIR'])/'invalid.mkv'
        assert lib.pq_lag_new_rate(c.byref(job),os.fsencode(path),225,0,46,N,1,*bad)
        assert not path.exists()
        lib.pq_lag_drop(job)
    print('clock controls ok',flush=True)


def write(path,rgb,rate,n,*,fault=0,legacy=False):
    job,totals = ptr(),Totals()
    try:
        args = c.byref(job),os.fsencode(path),225,rgb,46,n,1
        if legacy:
            d.call(lib.pq_lag_new_depth,*args)
        else:
            d.call(lib.pq_lag_new_rate,*args,*rate)
        d.call(lib.pq_lag_direct,job)
        for i in range(n):
            # Full -> clean -> sparse five-position tail from that alias.
            mode = 0 if i<6 else 2 if i<12 else 1
            active = 25 if mode==1 else 0
            selected = [x for x in range(225) if (x*13+41)%225<active]
            ids = (c.c_uint32*active)(*selected)
            cells = active*36
            order = (c.c_uint32*cells)()
            amount = (8100 if not mode else cells)*(1024 if rgb else 384)
            data = c.create_string_buffer(amount)
            if not mode:
                d.call(lib.make_dense,225,rgb,i,data)
            elif mode==1:
                d.call(lib.make_strip,225,rgb,i,active,ids,data,order)
            if fault and i==n-1:
                d.call(lib.test_fault,job,fault)
            row = Activity()
            d.call(lib.pq_lag_packet,job,i,mode,active,ids,order,cells,data,amount,c.byref(row))
            assert row.mode==mode and row.bank.relocated==active
            del data
        d.call(lib.pq_lag_finish,job,c.byref(totals))
    finally:
        lib.pq_lag_drop(job)
    return totals.written


def audit(path,rgb,rate,truth,*,reject=None):
    n = len(truth)
    result = Seal()
    parts = c.create_string_buffer(32*((n+5)//6))
    rc = lib.pq_rate_check(os.fsencode(path),rgb,n,*rate,b''.join(truth),32*n,
                           parts,len(parts),c.byref(result))
    if reject:
        assert rc and not any(result.publication),reject
        print('refused',reject,rc,flush=True)
        return
    assert not rc,f'rate_check.inc:{rc} {rate}'
    assert result.read==path.stat().st_size and result.end==tick(n,rate)
    assert abs(Fraction(10**9*rate[1],rate[0])-result.ns)<1
    return result,parts.raw


def h(data):
    return sha256(data).digest()


def run(root,rgb):
    fresh,_,_,truth = encode(root,1,rgb,225,6,15,N)
    gold = d.check(fresh,rgb,truth)
    with d.Reader(fresh,rgb) as f:
        hashes = [h(f.take(i)) for i in range(N)]
        assert f.finish()==gold.identity
    seen = []
    for j,r in enumerate(RATES):
        private = root/f'stage{j}.mkv'
        written = write(private,rgb,r,N)
        result,parts = audit(private,rgb,r,truth)
        assert bytes(result.packets)==gold.packets and bytes(result.profile)==gold.profile
        domain = h(b'PQ/FFV1/G6/clock-v1'+gold.profile+pack('>4I',*r,1,1000))
        assert bytes(result.domain)==domain
        want = []
        for start in range(0,N,6):
            count = min(N-start,6)
            items = [pack('>2Q',tick(i,r),tick(i+1,r))+hashes[i]+truth[i]
                     for i in range(start,start+count)]
            want.append(h(domain+pack('>2I',start,count)+b''.join(items)))
        assert parts==b''.join(want)
        pub = h(domain+pack('>I',N)+parts+bytes(result.file))
        assert bytes(result.publication)==pub
        assert all(all(a!=b for a,b in zip(want,old)) for old in seen)
        seen.append(want)
        print('rate',rgb,r,'ns',result.ns,'avg',result.avg_num,result.avg_den,
              'pts',tick(N-1,r),'end',result.end,'duration range',
              result.minimum,result.maximum,'not adjacent',result.different,
              'written',written,'checked',result.read,'first',parts[:6].hex(),flush=True)
        if r==(30,1):
            assert d.check(private,rgb,truth).identity==bytes(result.file)
        if r==(60,1):
            audit(private,rgb,(60000,1001),truth,reject='wrong rate')
            audit(private,rgb,r,truth[:-1],reject='short truth')
            audit(private,rgb,r,truth[:-1]+[bytes(32)],reject='wrong last truth')
        os.link(private,root/f'checked{j}.mkv')
    if not rgb:
        # One frame and a complete cut plus one. A 60 Hz single-frame
        # file and 60000/1001 have indistinguishable millisecond clocks.
        for n in (1,13):
            path = root/f'short{n}.mkv'
            write(path,rgb,(60,1),n)
            result,_ = audit(path,rgb,(60,1),truth[:n])
            print('tail',n,'end',result.end,'checked',result.read,flush=True)
            audit(path,rgb,(60000,1001),truth[:n],reject='same rounded clock' if n==1 else 'wrong clock')
        path = root/'wrong-default.mkv'
        lib.test_default()
        write(path,rgb,(60,1),1)
        audit(path,rgb,(60,1),truth[:1],reject='wrong DefaultDuration')
        path = root/'legacy.mkv'
        write(path,rgb,(30,1),N,legacy=True)
        assert d.check(path,rgb,truth).packets==gold.packets
        audit(path,rgb,(30,1),truth,reject='legacy outside rate domain')
        for fault in (1,2):
            path = root/f'bad{fault}.mkv'
            write(path,rgb,(60,1),13,fault=fault)
            audit(path,rgb,(60,1),truth[:13],reject=('late PTS' if fault==1 else 'late end'))


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    clock_controls()
    for rgb in (False,True):
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
            run(Path(tmp),rgb)
    print('maxrss KiB',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
