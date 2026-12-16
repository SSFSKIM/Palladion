"""Closed-file proof of the cold compressed lag ring against dense input."""
import ctypes as c
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from native import d, Row, encode, lib, num, ptr


class Activity(c.Structure):
    _fields_ = [('bank',Row)] + [(x,num) for x in 'position mode dense'.split()] + [
        (x,d.i64) for x in 'copied new ring raw buffers'.split()]


class Totals(c.Structure):
    _fields_ = [(x,d.i64) for x in 'written seeks peak buffers'.split()]


lib.pq_lag_new.argtypes = [c.POINTER(ptr), c.c_char_p, num, num, num, num]
lib.pq_lag_drop.argtypes = [ptr]
lib.pq_lag_drop.restype = None
lib.pq_lag_packet.argtypes = [ptr,num,num,num,ptr,ptr,num,ptr,num,c.POINTER(Activity)]
lib.pq_lag_finish.argtypes = [ptr,c.POINTER(Totals)]
lib.make_dense.argtypes = [num,num,num,ptr]


def run(root, rgb, n, peak, a, b, fault=None):
    modes = [0,1,1,2,0,1]
    widths = [0,a,b,0,0,peak]
    path = root/'stage.mkv'
    dest = root/'published.mkv'
    job,totals = ptr(),Totals()
    lines = []
    try:
        cap = a-1 if fault=='capacity' else peak
        d.call(lib.pq_lag_new,c.byref(job),os.fsencode(path),n,rgb,cap,35)
        for i in range(35):
            p = i//6
            subset = [j for j in range(n) if (13*j+7+p*17)%n < widths[p]]
            mode = modes[p]
            active = len(subset)
            ids = (c.c_uint32*active)(*subset)
            cells = active*8100//n
            order = (c.c_uint32*cells)()
            amount = (8100 if mode==0 else cells)*(1024 if rgb else 384)
            data = c.create_string_buffer(amount)
            if mode==0:
                d.call(lib.make_dense,n,rgb,i,data)
            elif mode==1:
                d.call(lib.make_strip,n,rgb,i,active,ids,data,order)
            if fault=='start':
                mode = 2
                amount = 0
            if fault=='switch' and i==1:
                mode = 2
                amount = 0
            if fault=='last' and i==34:
                amount -= 1
            row = Activity()
            rc = lib.pq_lag_packet(job,i,mode,active,ids,order,cells,data,amount,c.byref(row))
            del data
            if rc:
                assert fault and i=={'capacity':6,'switch':1,'start':0,'last':34}[fault],(i,rc)
                assert lib.pq_lag_finish(job,c.byref(totals)) and not dest.exists()
                print('refused',fault,'at',i,flush=True)
                return
            assert row.position == i and row.mode == mode and row.raw == amount
            assert row.dense == (mode==0) and row.bank.relocated == active
            assert row.buffers >= row.ring
            lines.append(row)
        assert not fault
        d.call(lib.pq_lag_finish,job,c.byref(totals))
    finally:
        lib.pq_lag_drop(job)
    assert totals.peak == max(r.ring for r in lines)
    fresh, _, _, expected = encode(root,1,rgb,n,6,13,35)
    oracle = d.check(fresh,rgb,expected)
    result = d.check(path,rgb,expected,oracle.packets)
    assert result.profile == oracle.profile
    os.link(path,dest)
    print('lag',rgb,n,'dense',sum(r.dense for r in lines),'groups',sum(r.bank.packets for r in lines),
          'raw',sum(r.raw for r in lines),'retained',sum(r.copied for r in lines),
          'new',sum(r.new for r in lines),'phase_peak',totals.peak,'buffer_peak',totals.buffers,
          'bank_buffer',max(r.bank.buffer_capacity for r in lines),'written',totals.written,
          'seeks',totals.seeks,'checked',result.io['read'],'fresh',oracle.io['read'],
          'rss_kib',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,flush=True)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    for n,peak,a,b in [(100,28,17,18),(225,46,32,30),(450,79,52,46)]:
        for rgb in (False,True):
            with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
                run(Path(tmp),rgb,n,peak,a,b)
    for fault in ('capacity','switch','start','last'):
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
            run(Path(tmp),False,100,28,17,18,fault)
