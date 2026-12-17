"""2x2: direct bank join vs copy, with and without explicit retirement."""
import ctypes as c
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parent))
from phase import Activity, Totals, d, encode, lib, num, ptr


class Live(c.Structure):
    _fields_ = [('packets',num),('buffers',num)] + [
        (x,d.i64) for x in 'logical unique workspace_peak copy_bytes'.split()]


lib.pq_lag_direct.argtypes = [ptr]
lib.pq_lag_retire.argtypes = [ptr,num,c.c_uint32,c.POINTER(Live)]
N = 35
# A, alias of A, update from A, update from that update, in-place update
# of A, then the surviving alias at the oldest slot on a short tail.
BACK = (0,1,2,1,4,4)
WIDTH = (0,0,25,17,46,0)
MASK = (0,0,0,1,9,15)


def trial(root,rgb,gold,truth,direct,retire,fault=None):
    job,totals = ptr(),Totals()
    dest = root/'checked.mkv'
    path = root/'stage.mkv'
    payload = bank = overlap = previous = 0
    retained = []
    try:
        d.call(lib.pq_lag_new_depth,c.byref(job),os.fsencode(path),225,rgb,46,N,4)
        if direct:
            d.call(lib.pq_lag_direct,job)
        for i in range(N):
            j = i//6
            back,width = BACK[j],WIDTH[j]
            mode = 0 if not back else 1 if width else 2
            selected = [x for x in range(225) if (x*13+7+j*17)%225<width]
            ids = (c.c_uint32*width)(*selected)
            cells = width*36
            order = (c.c_uint32*cells)()
            amount = (8100 if not mode else cells)*(1024 if rgb else 384)
            data = c.create_string_buffer(amount)
            if not mode:
                d.call(lib.make_dense,225,rgb,i,data)
            elif mode==1:
                d.call(lib.make_strip,225,rgb,i,width,ids,data,order)
            row,live = Activity(),Live()
            rc = lib.pq_lag_packet_from(job,i,mode,back,width,ids,order,cells,data,amount,c.byref(row))
            del data
            if rc:
                assert fault=='retired' and i==12 and lib.pq_lag_finish(job,c.byref(totals))
                print('retired origin refused',i,flush=True)
                return
            assert row.position==i and row.bank.relocated==width
            if mode==1:
                size = row.copied+row.new
                payload += size
                bank = max(bank,row.bank.buffer_capacity)
                assert (bank==0 if direct else bank>=size)
                overlap = max(overlap,previous+(size+64 if direct else bank))
            overlap = max(overlap,row.buffers+bank)
            previous = row.buffers
            if fault=='early' and i==0:
                assert lib.pq_lag_retire(job,0,0,c.byref(live))
                assert lib.pq_lag_finish(job,c.byref(totals))
                print('early retirement refused',flush=True)
                return
            if i%6==5 or i==N-1:
                mask = MASK[j] if retire else 0
                if j==1 and fault=='retired':
                    mask = 1
                d.call(lib.pq_lag_retire,job,6*j,mask,c.byref(live))
                if not fault:
                    assert live.packets==((6,12,18,18,12,5) if retire else (6,12,18,24,24,24))[j]
                    assert live.buffers==((6,6,12,12,12,5) if retire else (6,6,12,18,24,24))[j]
                    assert live.workspace_peak==overlap
                    assert live.copy_bytes==(0 if direct else payload)
                previous = live.unique
                retained.append(previous)
        assert not fault
        d.call(lib.pq_lag_finish,job,c.byref(totals))
    finally:
        lib.pq_lag_drop(job)
    checked = d.check(path,rgb,truth,gold.packets)
    assert checked.profile==gold.profile
    os.link(path,dest)
    print('layout direct retire',rgb,direct,retire,'joined',payload,'copied',live.copy_bytes,
          'bank',bank,'phase_peak',totals.buffers,'with_join',overlap,'live',retained,
          'written',totals.written,'checked',checked.io['read'],flush=True)


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    for rgb in (False,True):
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
            path,_,_,truth = encode(Path(tmp),1,rgb,225,6,15,N)
            gold = d.check(path,rgb,truth)
            print('dense',rgb,gold.io['read'],flush=True)
        for direct,retire in ((0,0),(1,0),(0,1),(1,1)):
            with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
                trial(Path(tmp),rgb,gold,truth,direct,retire)
    for fault in ('retired','early'):
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
            trial(Path(tmp),False,None,None,True,True,fault)
    print('maxrss KiB',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
