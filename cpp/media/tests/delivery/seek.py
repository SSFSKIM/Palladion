"""Address closed video by Matroska timestamp, not by ordinal packet memory."""
import ctypes as c
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parent))
from rates import Activity, Totals, d, encode, lib, num, ptr, tick, write, audit


class Seek(c.Structure):
    _fields_ = [(x,d.i64) for x in ('opens','bytes','calls','seeks','positions','early','max_prefix',
                                     'entries','exact_index','index_payload')]


lib.seek_check.argtypes = [c.c_char_p,num,num,num,num,ptr,num,num,c.POINTER(Seek)]


def solid(path,n,rate):
    job,totals = ptr(),Totals()
    try:
        d.call(lib.pq_lag_new_rate,c.byref(job),os.fsencode(path),225,0,46,n,1,*rate)
        image = bytes([128])*3110400
        for i in range(n):
            row = Activity()
            data = image if i<6 else b''
            d.call(lib.pq_lag_packet,job,i,0 if data else 2,0,None,None,0,data,len(data),c.byref(row))
        d.call(lib.pq_lag_finish,job,c.byref(totals))
        return totals.written
    finally:
        lib.pq_lag_drop(job)


def run(root,rgb,rate,hold):
    n = 65 if hold else 17
    path = root/'verified.mkv'
    fresh,_,_,truth = encode(root,1,rgb,225,6,9 if hold else 15,n)
    gold = d.check(fresh,rgb,truth)
    written = solid(path,n,rate) if hold else write(path,rgb,rate,n)
    seal,_ = audit(path,rgb,rate,truth)
    assert bytes(seal.packets)==gold.packets and bytes(seal.profile)==gold.profile
    print('source',rgb,rate,hold,n,'written',written,'checked',seal.read,flush=True)
    # Unlike normal publication, these are subsequent viewer requests:
    # open from scratch or use one index from the same file. Reverse order
    # forces the short terminal part to be the first requested.
    for retain,floor in ((0,0),(1,0),(1,1)):
        stats = Seek()
        rc = lib.seek_check(os.fsencode(path),rgb,n,*rate,b''.join(truth),retain,floor,c.byref(stats))
        print('access',retain,floor,'rc',rc,*(f'{k}={getattr(stats,k)}' for k,_ in stats._fields_),flush=True)
        assert not rc,f'seek.c:{rc}'
        parts = (n+5)//6
        assert stats.opens==(1 if retain else parts)
        assert stats.positions>=n and stats.positions-n>=6*stats.early
        assert stats.max_prefix%6==0
        wrong = [i for i in range(0,n,6) if tick(i,rate)!=i*1000*rate[1]//rate[0]]
        if not floor:
            assert stats.early==0 and stats.positions==n
        elif wrong:
            # An observable pre-roll (or seeking ahead of the timestamp)
            # is the test here; decoded equality must hold either way.
            print('floor before key',wrong,flush=True)


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    for rgb,rate,hold in [(0,(60,1),True),(0,(60000,1001),True),
                          (0,(24000,1001),False),(1,(24000,1001),False)]:
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
            run(Path(tmp),rgb,rate,hold)
    print('maxrss KiB',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
