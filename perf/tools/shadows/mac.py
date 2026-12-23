"""mac.py [SCENE ...]: the prices on a machine whose GPU gives no usable time stamps: a command buffer with a part in it many times over, by the wall, less an empty one. 1080p."""
import time, traceback
from study import *
from keyviews import KeySky


def wall(S, f, tries=5):
    def once(n):
        S.d.wait_for_idle(); e = S.d.create_command_encoder(); keep = []
        for _ in range(n): f(e); keep.append(getattr(S, 'framekeep', None))
        c = e.finish(); t = time.perf_counter(); S.d.submit_command_buffer(c); S.d.wait_for_idle(); return (time.perf_counter() - t) * 1e3
    once(1); once(1); n = int(min(max(60 / max(once(2) / 2, .5), 2), 40)); a = [once(n) for _ in range(tries)]; b = [once(n // 2) for _ in range(tries)]; d = n - n // 2  # what the longer one has more: a buffer's start and end drop out. Recording is done before the clock starts
    return (min(a) - min(b)) / d, (float(np.median(a)) - float(np.median(b))) / d


if __name__ == '__main__':
    if os.environ.get('DRY'):  # every pipeline made and every command recorded, nothing given to the GPU
        Study.submit = lambda S, e: e.finish()
        def wall(S, f, tries=0): e = S.d.create_command_encoder(); f(e); e.finish(); return 0., 0.
    for name in sys.argv[1:] or ['s1_classroom', 's1_classroom@three', 's4_gearbox', 's3_diorama']:
        S = Study(name); S.frame(1.); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e); S.submit(e); S.d.wait_for_idle(); sun = S.S.L[0].sun; print(name, S.nl, 'lamps', S.d.info.adapter_name, 'load', os.getloadavg()[0], flush=True)
        def say(what, f):
            try: v = wall(S, f); print(f'  {what:44} {v[0]:.2f} / {v[1]:.2f}', flush=True)
            except Exception: print('  ', what, 'failed'); traceback.print_exc(); sys.stderr.flush()
        L = WAYS['L16' if sun else 'L64s']; S.prepare(L)
        for k, p in L.parts.items(): say(k, p)
        base = dict(S.fr); S.setmoments(L.own); e = S.d.create_command_encoder(); [p(e) for p in L.parts.values()]; S.submit(e); out = S.tex(FM.rgba16_float, 4); say('maps: read and filter', lambda e: S.ask(e, L, out)); S.fr = base
        S.f = S.fastroom(); e = S.d.create_command_encoder(); S.pack(e); S.submit(e); say('keys', lambda e: S.go(e, S.kernel('shadow', 'csKeys'), (S.w, S.h), dict(moment=0), outK=S.f['K'], **S.surf)) if 0 else None
        for n in ('Z2', 'Z4'): W = WAYS[n]; S.prepare(W); say(f'rays: {n[1]} a pixel', lambda e: S.fast(e, W))
        W = WAYS['Z2']; room = S.f; old = dict(K=room['K'], V=S.tex(FM.rgb10a2_unorm, 4), cam=S.S.cam(1.), moment=0); S.f = S.fastroom(); e = S.d.create_command_encoder(); S.pack(e); [e.copy_texture(old['V'], k, 0, [0, 0, 0], room['V'], k, 0, [0, 0, 0]) for k in range(4)]; S.submit(e); say('second view from the first', lambda e: S.fast(e, W, old=old))
        if S.S.n[2]: say('structure, rigid movers at 8 moments', lambda e: S.rays(e))
        try:
            Q = KeySky(S, WAYS['kmn4']); Q.make(1.); S.frame(1.); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e, parted=True); S.submit(e); e = S.d.create_command_encoder(); Q.frame(e); S.submit(e); S.d.wait_for_idle()
            for k, p in Q.parts().items(): say('sky: ' + k, p)
            S.f = {**Q.work, 'K': Q.kept[Q.pair[1]]['K']}; r = S.f; say('sky: light of a key view', lambda e: Q.light(e, r))
        except Exception: traceback.print_exc()
        del S
