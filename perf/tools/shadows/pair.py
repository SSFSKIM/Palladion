"""pair.py SCENE TIMES [ms]: a blurred frame of two views a quarter of a frame apart (the shutter open half a frame, movers' shadows at eight moments of it).
Each view with its own light, or the second taking the first one's. Error against 1,024 rays in both; with `ms` the GPU's times at 1080p and 4K."""
from study import *
from timing import clock

MOM = (2, 6)
def setcam(S, t):
    c = S.S.cam(t); ty = math.tan(c[4] / 2); f = lambda v, w=0.: [*map(float, v), float(w)]; S.camnow = c; S.P.update(eye=f(c[0]), rx=f(c[1], ty * S.w / S.h), ry=f(c[2], ty), rz=f(c[3]))
def at(t, m): return t + (m + .5) / REF / 120


if __name__ == '__main__':
    a = sys.argv; ms = len(a) > 3; z = [0.] * 4
    for w, h in ((1920, 1080), (3840, 2160)) if ms else ((1920, 1080),):
        S = Study(a[1], w, h); rooms = [S.fastroom(), S.fastroom()]; names = ['exact', '4 + 4', '2 + 2', '4 + reuse', '2 + reuse', 'again']; tex = {n: S.tex(FM.rgba32_float) for n in names}; fin = {n: S.tex(FM.rgba16_float) for n in names}; cmp_ = S.tex(FM.rgba32_float); ex = S.tex(FM.rgba16_float, 4); D = {n: [] for n in names}
        ways = {4: WAYS['Z4'], 2: WAYS['Z2']}; [S.prepare(W) for W in ways.values()]; pats = {n: (W.pat, S.sharepat(n * 16, n, False, True, 1)[0]) for n, W in ways.items()}
        for t in map(float, a[2].split(',')):
            S.frame(t, 1 / 120); S.clear(*tex.values()); e = S.d.create_command_encoder(); S.rays(e); S.submit(e); olds = {}; cams = [S.S.cam(at(t, m)) for m in MOM]; parts = {}
            if not ms:
                for v, m in enumerate(MOM):
                    setcam(S, at(t, m)); S.vm = m; e = S.d.create_command_encoder(); S.view(e, m); S.submit(e); S.ambient(128)
                    def add(n, vis): e = S.d.create_command_encoder(); S.shade(e, vis, tex[n]); S.submit(e); S.d.wait_for_idle()
                    S.exact(1024, out=ex); add('exact', ex); S.exact(1024, out=ex, first=777); add('again', ex); S.f = rooms[v]; e = S.d.create_command_encoder(); S.pack(e); S.submit(e)
                    for n, W in ways.items():
                        W.pat = pats[n][v]; e = S.d.create_command_encoder(); S.fast(e, W); S.submit(e); add(f'{n} + {n}', S.f['V'])
                        if v == 0:
                            add(f'{n} + reuse', S.f['V']); q = S.tex(FM.rgb10a2_unorm, 4); e = S.d.create_command_encoder(); [e.copy_texture(q, k, 0, [0, 0, 0], S.f['V'], k, 0, [0, 0, 0]) for k in range(4)]; S.submit(e); olds[n] = dict(K=rooms[0]['K'], V=q, cam=cams[0], moment=MOM[0])
                        else: e = S.d.create_command_encoder(); S.fast(e, W, old=olds[n]); S.submit(e); S.d.wait_for_idle(); add(f'{n} + reuse', S.f['V']); print(f'   {t:g}: surfaces the second view asks for itself after {n}:', round(int(S.f['args'].to_numpy().view(np.uint32)[9]) / (w * h) * 100, 2), '% of pixels')
                e = S.d.create_command_encoder(); [S.go(e, S.kernel('picture', 'csEncode'), (w, h), tA=tex[n], outA=fin[n]) for n in names]; S.submit(e); S.d.wait_for_idle()
                for n in names:
                    save(f'{ROOT}/try/{a[1][:2]}-{t:g}-pair-{n.replace(" ", "")}.png', fin[n].to_numpy()[..., :3]); e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csCompare'), (w, h), curC=fin[n], curR=fin['exact'], prevC=fin[n], prevR=fin['exact'], prevP=S.tP, lin=S.lin, was=z, wrx=z, wry=z, wrz=z, outA=cmp_, tP=S.tP, tC=S.tC); S.submit(e); S.d.wait_for_idle(); D[n].append(cmp_.to_numpy()[..., 0] * 100)
            else:
                for v, m in enumerate(MOM): setcam(S, at(t, m)); S.vm = m; S.f = rooms[v]; e = S.d.create_command_encoder(); S.view(e, m); S.pack(e); S.submit(e)
                W4, W2 = ways[4], ways[2]
                def one(W, v, old=None):
                    def f(e): setcam(S, at(t, MOM[v])); S.vm = MOM[v]; S.f = rooms[v]; W.pat = pats[W.k['n']][v]; S.fast(e, W, old=old)
                    return f
                old = dict(K=rooms[0]['K'], V=rooms[0]['V'], cam=cams[0], moment=MOM[0]); parts = {'4 rays, first view': one(W4, 0), 'second': one(W4, 1), '2 rays, first': one(W2, 0), 'second ': one(W2, 1), 'second from the first': one(W2, 1, old)}
                if S.S.n[2]: parts['structure, 8 moments'] = lambda e: S.rays(e, True, 8) if not S.ndeform else S.rays(e, True, 8, 2)
                r = clock(S, parts, 40); print(a[1], h, '  '.join(f'{k} {x[0]:.3f}/{x[1]:.3f}' for k, x in r.items()), flush=True); g = lambda k: r[k][0] if k in r else 0; st = g('structure, 8 moments')
                print(f'    a blurred frame\'s light: 4 + 4 {g("4 rays, first view") + g("second") + st:.2f}   2 + 2 {g("2 rays, first") + g("second ") + st:.2f}   4 + reuse {g("4 rays, first view") + g("second from the first") + st:.2f}   2 + reuse {g("2 rays, first") + g("second from the first") + st:.2f}', flush=True)
        if not ms:
            print(a[1], 'two views, OKLab x 100: mean, 99th, 99.9th')
            for n in names[1:]: d = np.stack(D[n]); print(f'  {n:10} {d.mean():.3f} {np.quantile(d, .99):.2f} {np.quantile(d, .999):.2f}', flush=True)
        del S
