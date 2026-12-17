"""Open FFV1 groups at first use. Compare exact groups with one padded square."""
import ctypes as c
from hashlib import sha256
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parent))
from native import Row,d,encode,lib,num,ptr

lib.pq_bank_new_mode.argtypes = [*lib.pq_bank_new.argtypes,num]
lib.heap_now.restype = c.c_int64
lib.fail_open.restype = None
lib.fail_open.argtypes = []
WIDTH = [4,1,3,19,19,74,6,79,0,70]
N = 6*len(WIDTH)-1


def shapes(k,mode):
    if mode==2 and k>=70:
        return (1,0,0,0)
    return (0,k//16,k%16//4,k%4)


def trial(root,rgb,mode,seed,prior,reference,expected,fault=False):
    staged = root/'pending.mkv'
    published = root/'published.mkv'
    ordered = sha256()
    calls = copied = replaced = readback = extra = 0
    with d.Reader(seed,rgb) as f:
        assert f.profile==prior.profile
        d.call(lib.writer,f.handle,os.fsencode(staged))
        # Each profile starts a new bank and uses its own local cut index.
        for first,end,cap in [(0,18,46),(18,30,46),(30,N,79)]:
            groups = [0,0,0,0] if mode else [0,cap//16,3,3]
            job = ptr()
            peak = subtotal = padding = 0
            try:
                before = lib.heap_now()
                d.call(lib.pq_bank_new_mode,c.byref(job),225,rgb,cap,end-first,mode)
                initial = delta = lib.heap_now()-before
                for i in range(first,end):
                    old = f.take(i)
                    k = WIDTH[i//6]
                    marked = [j for j in range(225) if (j*13+7+i//6*17)%225 < k]
                    ids = (c.c_uint32*k)(*marked)
                    cells = k*36
                    size = cells*(1024 if rgb else 384)
                    order = (c.c_uint32*cells)()
                    strip = c.create_string_buffer(size)
                    if k:
                        d.call(lib.make_strip,225,rgb,i,k,ids,strip,order)
                    readback += size
                    row,out = Row(),ptr()
                    if fault and i==6:
                        lib.fail_open()
                    before = lib.heap_now()
                    rc = lib.pq_bank_packet(job,i-first,c.addressof(old.obj),len(old),
                            k,ids,order,cells,strip,size,c.byref(out),c.byref(row))
                    delta += lib.heap_now()-before
                    peak = max(peak,delta)
                    del strip,ids,order
                    if rc:
                        assert fault and i==6 and not out and lib.pq_bank_finish(job), (i,rc)
                        assert not published.exists()
                        print('refused deferred open',i,'input charged',readback,flush=True)
                        return
                    current = shapes(k,mode)
                    groups = list(map(max,groups,current))
                    assert row.contexts==sum(groups) and row.resident==sum(
                        n*m for n,m in zip(groups,(81,16,4,1)))
                    assert row.packets==sum(current) and row.relocated==k
                    subtotal += row.packets
                    padding += 81-k if current[0] else 0
                    copied += row.copied
                    replaced += row.replaced
                    total = row.copied+row.replaced
                    ordered.update(sha256((c.c_ubyte*total).from_address(out.value)).digest())
                    d.call(lib.emit,f.handle,out,total,i)
                d.call(lib.pq_bank_finish,job)
                print('bank',rgb,mode,first,cap,'resident',groups,row.resident,'calls',subtotal,
                      'padding',padding,'alloc initial/peak',initial,peak,'join',row.buffer_capacity,
                      flush=True)
                calls += subtotal
                extra += padding
            finally:
                lib.pq_bank_drop(job)
        assert not fault and f.finish()==prior.identity
    assert ordered.digest()==reference.packets
    result = d.check(staged,rgb,expected,ordered.digest())
    assert result.profile==reference.profile
    os.link(staged,published)
    print('file',rgb,mode,'calls',calls,'raw',readback,'padding',extra*36*(1024 if rgb else 384),
          'copied',copied,'replaced',replaced,'seed',f.io['read'],'written',f.io['written'],
          'checked',result.io['read'],flush=True)


def model():
    # Active widths before cap from 091d60ecf:stack-delivery/observed.txt.
    lag = [225]+[0]*4+[74]*5+[75]*6+[6,8,8,5,75,75,79,79,75,71]+[0]*4
    revision = [0]*5+[74]*5+[75]*5+[72]*6+[73,77,75]+[70]*6
    for name,rows,old in [('lag',lag,954),('revision',revision,1122)]:
        assert len(rows)==30
        for mode in (1,2):
            calls = 6*sum(1 if n>79 else sum(shapes(n,mode)) for n in rows)
            pad = 6*sum(81-n for n in rows if mode==2 and 70<=n<=79)
            assert mode==2 or calls==old
            print('projection',name,mode,calls,'extra cells',pad*36,flush=True)


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    model()
    for rgb in (False,True):
        runtime = os.environ['PALLADION_RUNTIME_DIR']
        with TemporaryDirectory(dir=runtime) as tmp:
            seed,_,_,raw = encode(Path(tmp),1,rgb,225,6,8,N)
            fresh,_,_,expected = encode(Path(tmp),1,rgb,225,6,16,N)
            prior = d.check(seed,rgb,raw)
            ref = d.check(fresh,rgb,expected)
            assert prior.profile==ref.profile
            print('references',rgb,prior.io['read'],ref.io['read'],flush=True)
            for mode in ((0,1,2) if not rgb else (2,1,0)):
                with TemporaryDirectory(dir=runtime) as dst:
                    trial(Path(dst),rgb,mode,seed,prior,ref,expected)
            if not rgb:
                with TemporaryDirectory(dir=runtime) as dst:
                    trial(Path(dst),rgb,1,seed,prior,ref,expected,True)
    print('maxrss KiB',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
