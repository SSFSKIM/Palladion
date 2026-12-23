"""whole.py SCENE LAMPSWAY SKYWAY: a blurred frame's light whole, timed: the first view's lamps and sky, the second view taking both from it in one pass."""
from study import *
from timing import clock
from pair import setcam, at, MOM

if __name__ == '__main__':
    a = sys.argv; W, Y = WAYS[a[2]], WAYS[a[3]]
    for w, h in ((1920, 1080), (3840, 2160)):
        S = Study(a[1], w, h); S.frame(1., 1 / 120); e = S.d.create_command_encoder(); S.rays(e); S.submit(e); S.prepare(W); rooms = [S.fastroom(), S.fastroom()]; amb2 = S.tex(FM.rgb10a2_unorm, 4); setcam(S, at(1., MOM[0])); S.vm = MOM[0]; e = S.d.create_command_encoder(); S.view(e, MOM[0]); S.submit(e); sky, amb = S.sky(Y)
        for v, m in enumerate(MOM): setcam(S, at(1., m)); S.vm = m; S.f = rooms[v]; e = S.d.create_command_encoder(); S.view(e, m); S.pack(e); S.submit(e)
        def go(v): setcam(S, at(1., MOM[v])); S.vm = MOM[v]; S.f = rooms[v]
        def lamps(e): go(0); S.fast(e, W)
        def light(e): go(0); sky['pixels'](e)
        def second(e): go(1); S.fast(e, W, old=dict(K=rooms[0]['K'], V=rooms[0]['V'], A=amb, outA=amb2, cam=S.S.cam(at(1., MOM[0])), moment=MOM[0]), skypat=Y.pat)
        parts = {'lamps': lamps, 'sky': light, 'second view, both': second}
        if S.S.n[2]: parts['structure'] = lambda e: S.rays(e, True, 8, 2 if S.ndeform else None)
        e = S.d.create_command_encoder(); [p(e) for p in parts.values()]; S.submit(e); S.d.wait_for_idle(); r = clock(S, parts, 40); print(a[1], h, a[3], '  '.join(f'{k} {x[0]:.3f}/{x[1]:.3f}' for k, x in r.items()), f'| whole {sum(x[0] for x in r.values()):.2f}/{sum(x[1] for x in r.values()):.2f}', '| the second view asks for', int(rooms[1]['args'].to_numpy().view(np.uint32)[9]), 'surfaces', flush=True); del S
