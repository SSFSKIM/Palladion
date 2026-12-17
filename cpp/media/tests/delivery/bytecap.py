"""Online retention experiment. Real backing sizes, synthetic pictures only."""
import ctypes as c
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parent))
from rates import Activity, Totals, d, encode, lib, num, ptr, audit


class Cache(c.Structure):
    _fields_ = [(x,d.i64) for x in 'keep work actual logical peak packet'.split()]
    _fields_ += [(x,num) for x in 'slots abandon spending refused policy'.split()]


lib.cache_probe.argtypes = [ptr,num,num,c.POINTER(num)]
lib.cache_step.argtypes = [ptr,c.POINTER(Cache)]
N = 59
# The fourth opening will fail its proof even if its proposed source
# exists. Keep each proposal fixed, including after a dropped part.
HINT = [0,1,1,1,4,4,4,4,4,4]
WIDTH = [225,0,46,225,22,24,26,28,28,5]


def run(root,rgb,keep,truth,ref,sizes,strict=False,policy=0,version=18):
    n = len(truth)
    hint,width = (HINT,WIDTH) if version==18 else ([0,1,1],[225,225,25])
    path,dest = root/'trial.mkv',root/'published.mkv'
    job,t = ptr(),Totals()
    state = Cache(keep,keep+(0 if strict else 16*1024**2))
    state.policy = policy
    roots = {}
    resident = {}
    route = []
    bypass = []
    openings = []
    charged_inputs = 0
    raw = full = groups = logical = peak = wasted = 0
    try:
        d.call(lib.pq_lag_new_rate,c.byref(job),os.fsencode(path),225,rgb,46,n,4,30,1)
        d.call(lib.pq_lag_direct,job)
        for i in range(n):
            j = i//6
            if i%6==0:
                openings.append(state.actual)
                proposed = hint[j]
                available = num()
                d.call(lib.cache_probe,job,i,proposed,c.byref(available))
                source = i-6*proposed
                assert available.value==bool(proposed and all(
                    k in resident for k in range(source,source+min(6,n-i))))
                # Only now may the compared mask influence raw acquisition.
                back = proposed if available.value and width[j]!=225 else 0
                active = width[j] if back else 0
                mode = 0 if not back else 1 if active else 2
                route.append('M' if width[j]!=225 and not available.value else 'FSC'[mode])
            ids = (c.c_uint32*active)(*[x for x in range(225) if (x*13+7+j*17)%225<active])
            cells = active*36
            order = (c.c_uint32*cells)()
            size = (cells if back else 8100)*(1024 if rgb else 384)
            charged_inputs += cells if back else 8100
            data = c.create_string_buffer(size)
            if not back:
                d.call(lib.make_input,225,rgb,i,data,version)
            elif active:
                d.call(lib.make_strip,225,rgb,i,active,ids,data,order)
            row = Activity()
            d.call(lib.pq_lag_packet_from,job,i,mode,back,active,ids,order,cells,data,size,c.byref(row))
            del data
            raw += size
            full += row.dense
            groups += row.bank.packets
            # Independent mapping: only clean copies share backing.
            roots[i] = roots[i-6*back] if mode==2 else i
            assert row.copied+row.new==sizes[i] and sizes[roots[i]]==sizes[i]
            rc = lib.cache_step(job,c.byref(state))
            if rc:
                assert strict and state.refused and state.peak>state.work
                assert lib.pq_lag_finish(job,c.byref(t)) and not dest.exists()
                print('working limit refused',i,state.peak,state.work,'raw',raw,flush=True)
                return
            assert state.packet==sizes[i]+64
            occupied = {p for p in range(max(0,i-23),i+1) if state.slots & (1<<(i-p))}
            assert occupied<=set(resident)|{i}
            if state.abandon and j not in bypass and mode!=2:
                # Bytes already carried on earlier writes of the abandoned
                # prefix. No charge for shared clean storage or current write.
                wasted += sum(sizes[p]+64 for p in resident if p//6==j)
            if policy and j==(n-1)//6:
                assert not any(p//6==j for p in occupied)
            resident = {p:roots[p] for p in occupied}
            assert state.actual==sum(sizes[k]+64 for k in set(resident.values()))<=keep
            assert state.logical==sum(sizes[k] for k in resident)
            assert state.peak<=keep+max(sizes)+64
            peak = max(peak,state.actual)
            logical = max(logical,state.logical)
            if state.abandon and j not in bypass:
                bypass.append(j)
            if back:
                for k in range(i+1,min(6*j+6,n)):
                    assert k-6*back in resident
        assert not strict
        d.call(lib.pq_lag_finish,job,c.byref(t))
    finally:
        lib.pq_lag_drop(job)
    seal,_ = audit(path,rgb,(30,1),truth)
    assert bytes(seal.profile)==ref.profile and bytes(seal.packets)==ref.packets
    print('cache',rgb,keep,policy,''.join(route),'bypass',bypass,'wasted',wasted,'peak',peak,'logical_peak',logical,
          'workspace',state.peak,'largest',max(sizes)+64,'full',full,'groups',groups,
          'raw',raw,'cells',charged_inputs,'written',t.written,'checked',seal.read,
          'openings',openings,flush=True)
    if not policy and keep<1024**2:
        assert route[:3]==['F','C','S'] and 2 in bypass and 'M' in route[4:]
        assert sizes[12]+64>keep
        assert openings[2]==openings[1]>0
    if not policy and keep>=48*1024**2:
        assert not bypass and 'M' not in route
    os.link(path,dest)
    return ''.join(route),charged_inputs,wasted


def contrast(temp,rgb,version,n):
    with TemporaryDirectory(dir=temp) as tmp:
        path,_,sizes,truth = encode(Path(tmp),1,rgb,225,6,version,n)
        ref = d.check(path,rgb,truth)
        print('dense',rgb,n,ref.io['read'],flush=True)
    def test(limit,policy):
        with TemporaryDirectory(dir=temp) as tmp:
            return run(Path(tmp),rgb,limit,truth,ref,sizes,policy=policy,version=version)
    if version==18:
        limit = (16 if rgb else 4)*1024**2
        prior = test(limit,1)
        deferred = test(limit,2)
        assert prior[:2]==('FCSFMMMMMM',390636)
        assert deferred[1]<prior[1]
    else:
        # A and B are independently coded despite equality. Force an
        # arbitrary width-25 sparse tail to use B, never A, as donor.
        assert sizes[:6]==sizes[6:12] and truth[:6]==truth[6:12]
        boundary = sum(sizes[:11])+11*64
        assert test(boundary-1,1)[0]=='FFS'
        miss = test(boundary-1,2)
        assert miss[0]=='FFM' and miss[2]==sum(sizes[6:10])+4*64
        assert test(boundary,2)[0]=='FFS'


if __name__=='__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    temp = os.environ['PALLADION_RUNTIME_DIR']
    for rgb in (False,True):
        if '--defer' in sys.argv:
            contrast(temp,rgb,18,59)
            contrast(temp,rgb,15,17)
            continue
        with TemporaryDirectory(dir=temp) as tmp:
            path,_,sizes,truth = encode(Path(tmp),1,rgb,225,6,18,N)
            ref = d.check(path,rgb,truth)
            print('fresh',rgb,ref.io['read'],'six packet sizes incl padding',
                  [sum(x+64 for x in sizes[i:i+6]) for i in range(0,N,6)],flush=True)
        for kib in ((256,16384,196608) if rgb else (128,4096,49152)):
            with TemporaryDirectory(dir=temp) as tmp:
                run(Path(tmp),rgb,kib*1024,truth,ref,sizes)
        if not rgb:
            with TemporaryDirectory(dir=temp) as tmp:
                run(Path(tmp),rgb,128*1024,truth,ref,sizes,True)
    print('maxrss KiB',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
