"""Direct tile bank, closed source and output controls for every aligned grid."""
import ctypes as c
from contextlib import contextmanager
from hashlib import sha256
from pathlib import Path
import os
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
import delivery as d
from grid import encode

N = 29
lib, num, ptr = d.lib, d.num, d.ptr


class Row(c.Structure):
    _fields_ = [(k,num) for k in 'grid capacity contexts resident position active packets relocated'.split()]
    _fields_ += [(k,d.i64) for k in 'copied replaced buffer_capacity'.split()]


lib.pq_bank_new.argtypes = [c.POINTER(ptr),num,num,num,num]
lib.pq_bank_packet.argtypes = [ptr,num,ptr,num,num,ptr,ptr,num,ptr,num,c.POINTER(ptr),c.POINTER(Row)]
lib.pq_bank_finish.argtypes = lib.pq_bank_drop.argtypes = [ptr]
lib.pq_bank_drop.restype = None
lib.make_strip.argtypes = [num,num,num,num,ptr,ptr,ptr]
lib.emit.argtypes = [ptr,ptr,num,num]


@contextmanager
def bank(n,rgb,cap):
    handle = ptr()
    try:
        d.call(lib.pq_bank_new,c.byref(handle),n,rgb,cap,N)
        yield handle
    finally:
        lib.pq_bank_drop(handle)


def faulty(n,rgb,seed,marked):
    # A malformed source address, short plane, unsorted IDs, part change,
    # capacity overflow, and early finish must not produce a usable job.
    with d.Reader(seed,rgb) as f:
        old = bytes(f.take(0))
        second = bytes(f.take(1))
    active = len(marked)
    cells = active*8100//n
    size = cells*(1024 if rgb else 384)
    data = c.create_string_buffer(size)
    row, out = Row(),ptr()
    for fault in ('map','short','order','mask','capacity','early'):
        with bank(n,rgb,active-(fault=='capacity')) as b:
            if fault=='early':
                assert lib.pq_bank_finish(b)
                continue
            ids = (c.c_uint32*active)(*marked)
            order = (c.c_uint32*cells)(*range(cells))
            if fault=='map':
                order[-1] = order[0]
            if fault=='order':
                ids[1] = ids[0]
            def submit(i,packet):
                return lib.pq_bank_packet(b,i,packet,len(packet),active,ids,order,cells,
                                          data,size-(fault=='short'),c.byref(out),c.byref(row))
            if fault=='mask':
                assert not submit(0,old)
                ids = (c.c_uint32*active)(*range(active))
                assert submit(1,second)
            else:
                assert submit(0,old)
            assert not out and lib.pq_bank_finish(b)
    print('six refusals',rgb,n,flush=True)


def exercise(root,n,rgb,peak,a,b):
    widths = [a,b,a,0,peak]
    masks = [[j for j in range(n) if (j*13+7+part*17)%n < k] for part,k in enumerate(widths)]
    seed,_,_,raw = encode(root,1,rgb,n,6,8,N)
    fresh,_,_,expected = encode(root,1,rgb,n,6,12,N)
    # The seed check is cold work. The fresh comparator is outside delivery.
    prior = d.check(seed,rgb,raw)
    reference = d.check(fresh,rgb,expected)
    assert prior.profile == reference.profile
    if n == 100:
        faulty(n,rgb,seed,masks[0])
    dest = root/'published.mkv'
    staged = root/'candidate.mkv'
    ordered = sha256()
    calls = [0]*len(widths)
    relocated = readback = copied = replaced = 0
    with d.Reader(seed,rgb) as f, bank(n,rgb,peak) as handle:
        assert f.profile == prior.profile
        d.call(lib.writer,f.handle,os.fsencode(staged))
        for i in range(N):
            packet = f.take(i)
            marked = masks[i//6]
            k = len(marked)
            cells = k*8100//n
            amount = cells*(1024 if rgb else 384)
            ids = (c.c_uint32*k)(*marked)
            order = (c.c_uint32*cells)()
            data = c.create_string_buffer(amount)
            if k:
                d.call(lib.make_strip,n,rgb,i,k,ids,data,order)
            row, out = Row(),ptr()
            d.call(lib.pq_bank_packet,handle,i,c.addressof(packet.obj),len(packet),k,ids,order,cells,
                   data,amount,c.byref(out),c.byref(row))
            del data,order,ids
            assert row.grid == n and row.position == i and row.active == row.relocated == k
            assert row.contexts == peak//16+6 and row.resident == peak//16*16+15
            assert row.packets == k//16+k%16//4+k%4
            calls[i//6] += row.packets
            readback += amount
            copied += row.copied
            replaced += row.replaced
            relocated += row.relocated
            total = row.copied+row.replaced
            ordered.update(sha256((c.c_ubyte*total).from_address(out.value)).digest())
            d.call(lib.emit,f.handle,out,total,i)
        d.call(lib.pq_bank_finish,handle)
        assert f.finish() == prior.identity
    assert ordered.digest() == reference.packets
    result = d.check(staged,rgb,expected,ordered.digest())
    assert result.profile == prior.profile
    os.link(staged,dest)
    print('native',rgb,n,'contexts',row.contexts,'resident',row.resident,'calls',calls,
          'slices',relocated,'input',readback,'copied',copied,'new',replaced,'buffer',row.buffer_capacity,
          'seed',f.io['read'],'written',f.io['written'],'final',result.io['read'],
          'maxrss',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,flush=True)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    for n,peak,a,b in [(100,28,17,18),(225,46,32,30),(450,79,52,46)]:
        for rgb in (False,True):
            with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
                exercise(Path(tmp),n,rgb,peak,a,b)
