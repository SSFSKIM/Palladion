"""Preflight the sparse bank, then issue exactly one raw shape for the cut."""
import ctypes as c
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parent))
from phase import Activity, Totals, d, encode, lib, num, ptr


class Offer(c.Structure):
    _fields_ = [(k,num) for k in 'reason required starts dropped rolled_back resident'.split()]


lib.pq_lag_new_bounded.argtypes = [*lib.pq_lag_new_depth.argtypes,num,num,num]
lib.pq_lag_admit.argtypes = [ptr,num,num,c.POINTER(Offer)]
lib.pq_lag_direct.argtypes = [ptr]
lib.make_input.argtypes = [num,num,num,ptr,num]
lib.fail_after.argtypes = [num]
lib.fail_after.restype = None

WIDTH = (225,64,15,70,6,69,70,69,70,5)
N = 59


def trial(root,rgb,limit,fault,truth,ref):
    job,t = ptr(),Totals()
    path = root/'partial.mkv'
    dest = root/'published.mkv'
    ledger = []
    raw = full = calls = pad = 0
    try:
        d.call(lib.pq_lag_new_bounded,c.byref(job),os.fsencode(path),225,rgb,79,N,1,30,1,limit)
        d.call(lib.pq_lag_direct,job)
        for i in range(N):
            if not i%6:
                k = WIDTH[i//6]
                if i:
                    offer = Offer()
                    if fault=='open' and i==6:
                        lib.fail_after(2)
                    if fault!='missing':
                        d.call(lib.pq_lag_admit,job,i,k,c.byref(offer))
                    need = 81 if k>=70 and limit>=81 else k
                    if fault!='missing':
                        assert offer.required==need and offer.resident<=limit
                    if i==6 and fault=='open':
                        assert offer.reason==2 and offer.starts==2 and offer.rolled_back==1
                        assert offer.resident==0
                    elif fault!='missing':
                        assert offer.reason==int(need>limit)
                    ledger.append(tuple(getattr(offer,key) for key,_ in offer._fields_))
                    if offer.reason and fault!='ignore':
                        k = 225
                    if fault=='different' and i==6:
                        k -= 1
            active = k if k!=225 else 0
            width = active*36
            selected = [j for j in range(225) if (j*13+7+i//6*17)%225<active]
            ids = (c.c_uint32*active)(*selected)
            order = (c.c_uint32*width)()
            size = k*36*(1024 if rgb else 384)
            data = c.create_string_buffer(size)
            if not active:
                d.call(lib.make_input,225,rgb,i,data,17)
            else:
                d.call(lib.make_strip,225,rgb,i,active,ids,data,order)
            raw += size
            row = Activity()
            rc = lib.pq_lag_packet(job,i,int(bool(active)),active,ids,order,width,
                                   data,size,c.byref(row))
            del data
            if rc:
                assert i==6 and fault in ('missing','ignore','different'),(i,rc,fault)
                assert lib.pq_lag_finish(job,c.byref(t)) and not dest.exists()
                print('refused',fault,i,raw,flush=True)
                return
            assert row.bank.relocated==active
            if active:
                assert row.bank.resident==offer.resident
                assert row.bank.packets==(1 if offer.required==81 else active//16+active%16//4+active%4)
                pad += (offer.required-active)*36
            calls += row.bank.packets
            full += row.dense
        assert not fault or fault=='open'
        d.call(lib.pq_lag_finish,job,c.byref(t))
    finally:
        lib.pq_lag_drop(job)
    result = d.check(path,rgb,truth,ref.packets)
    assert result.profile==ref.profile
    if limit in (69,79):
        assert full==(6 if limit==79 else 24) and not pad
        assert all(x[-1]<=limit for x in ledger)
        assert calls==(286 if limit==79 else 160)
    os.link(path,dest)
    print('file',rgb,limit,fault,'full',full,'groups',calls,'raw',raw,'pad cells',pad,
          'starts',sum(x[2] for x in ledger),'dropped',sum(x[3] for x in ledger),
          'kept',[x[-1] for x in ledger],'written',t.written,'checked',result.io['read'],flush=True)


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    temp = os.environ['PALLADION_RUNTIME_DIR']
    for rgb in (False,True):
        with TemporaryDirectory(dir=temp) as tmp:
            path,_,_,truth = encode(Path(tmp),1,rgb,225,6,17,N)
            ref = d.check(path,rgb,truth)
            print('fresh',rgb,ref.io['read'],flush=True)
        cases = [(160,None),(96,None),(96,'open')]
        if '--tight' in sys.argv:
            cases = [(79,None),(69,None)]
        elif not rgb:
            cases += [(32,'ignore'),(96,'missing'),(96,'different')]
        for limit,fault in cases:
            with TemporaryDirectory(dir=temp) as tmp:
                trial(Path(tmp),rgb,limit,fault,truth,ref)
    print('maxrss KiB',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
