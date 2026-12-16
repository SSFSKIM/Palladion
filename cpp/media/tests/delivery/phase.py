"""Declared one-to-four-cut FFV1 ring. No phase inference."""
import ctypes as c
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parent))
from lag_test import Activity, Totals, d, encode, lib, num, ptr

lib.pq_lag_new_depth.argtypes = [*lib.pq_lag_new.argtypes,num]
lib.pq_lag_packet_from.argtypes = [*lib.pq_lag_packet.argtypes[:3],num,*lib.pq_lag_packet.argtypes[3:]]
N = 71
BACK = [0,0,0,0,4,4,4,3,4,2,0,1]
ACTIVE = [0,0,0,0,25,24,25,0,46,5,0,6]


def run(root,rgb,fault=None):
    path = root/'stage.mkv'
    dest = root/'checked.mkv'
    job, totals = ptr(), Totals()
    rows = []
    depth = 3 if fault=='depth' else 4
    try:
        d.call(lib.pq_lag_new_depth,c.byref(job),os.fsencode(path),225,rgb,46,N,depth)
        for i in range(N):
            part = i//6
            back,active = BACK[part],ACTIVE[part]
            if fault=='future' and i == 0:
                back = 1
            if fault=='switch' and i == 25:
                back = 3
            if fault=='wrong' and part == 4:
                back = 1
            mode = 0 if not back else 1 if active else 2
            selected = [j for j in range(225) if (13*j+7+part*17)%225 < active]
            ids = (c.c_uint32*active)(*selected)
            cells = active*36
            order = (c.c_uint32*cells)()
            amount = (8100 if mode==0 else cells)*(1024 if rgb else 384)
            data = c.create_string_buffer(amount)
            if mode==0:
                d.call(lib.make_dense,225,rgb,i,data)
            elif mode==1:
                d.call(lib.make_strip,225,rgb,i,active,ids,data,order)
            row = Activity()
            rc = lib.pq_lag_packet_from(job,i,mode,back,active,ids,order,cells,data,amount,c.byref(row))
            del data
            if rc:
                assert fault and i == {'future':0,'depth':24,'switch':25}[fault],(i,rc)
                assert lib.pq_lag_finish(job,c.byref(totals)) and not dest.exists()
                print('refused',fault,i,flush=True)
                return
            assert row.position==i and row.mode==mode and row.raw==amount
            assert row.bank.relocated==active
            rows.append(row)
        d.call(lib.pq_lag_finish,job,c.byref(totals))
    finally:
        lib.pq_lag_drop(job)
    assert totals.peak == max(r.ring for r in rows) and totals.buffers==max(r.buffers for r in rows)
    assert rows[47].buffers < rows[47].ring and rows[47].copied and not rows[47].new
    fresh,_,_,expected = encode(root,1,rgb,225,6,14,N)
    oracle = d.check(fresh,rgb,expected)
    if fault=='wrong':
        # A plausible in-range source is NOT a colour proof. It must pass
        # all packet checks but fail the independently supplied picture.
        try:
            d.check(path,rgb,expected,oracle.packets)
        except ValueError as e:
            assert 'prove rejected' in str(e),str(e)
            assert not dest.exists()
            print('wrong declared cut refused by oracle',flush=True)
            return
        raise AssertionError('wrong source accepted')
    result = d.check(path,rgb,expected,oracle.packets)
    assert result.profile == oracle.profile
    os.link(path,dest)
    print('phase',rgb,'dense',sum(r.dense for r in rows),'groups',sum(r.bank.packets for r in rows),
          'raw',sum(r.raw for r in rows),'retained',sum(r.copied for r in rows),
          'new',sum(r.new for r in rows),'ring',totals.peak,'unique',totals.buffers,
          'clean_at47',rows[47].ring,rows[47].buffers,
          'bank_buffer',max(r.bank.buffer_capacity for r in rows),'written',totals.written,
          'seeks',totals.seeks,'checked',result.io['read'],'fresh',oracle.io['read'],
          'rss_kib',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,flush=True)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    for rgb,fault in [(False,None),(True,None),(False,'future'),(False,'depth'),
                      (False,'switch'),(False,'wrong')]:
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
            run(Path(tmp),rgb,fault)
