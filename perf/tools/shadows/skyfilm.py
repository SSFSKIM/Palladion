"""skyfilm.py SCENE FRAMES WAYS [--boxes x,y,k ...]: the sky's light alone moving: every way beside 2,048 rays, the lamps' shadows the same in all. Error, crawl, and a film of cuts."""
from study import *
from sequence import Film, label
from keyviews import KeySky

NAME = {'exact': 'Exact sky: 2,048 rays', 'again': 'Exact, other rays', 'skyf4': 'Sky: 4 rays, every pixel'}
if __name__ == '__main__':
    a = sys.argv; boxes = [tuple(map(int, x.split(','))) for x in a[a.index('--boxes') + 1:]] if '--boxes' in a else []; still = int(os.environ.get('STILL', -1)); first = int(os.environ.get('FIRST', 0)); big = bool(os.environ.get('BIG')); S = Study(a[1], *((3840, 2160) if big else (1920, 1080))); n = int(a[2]); names = a[3].split(','); order = ['exact'] + names; tag = 'sky-' + a[1][:2] + ('-' + a[1].split('@')[1] if '@' in a[1] else '') + ('-4k' if big else ''); prev = None; rows = []
    keyed = {k: KeySky(S, WAYS[k], first + n) for k in names if WAYS[k].kind == 'skykeys'}
    title = lambda k: NAME.get(k) or (f'Sky: key views, {"by movement" if not WAYS[k].k["every"] else "every " + str(WAYS[k].k["every"])}, {WAYS[k].k["n"]} rays' if k in keyed else '') or f'Sky: {WAYS[k].k["n"]} rays, one pixel in {WAYS[k].k["coarse"]} x {WAYS[k].k["coarse"]}'
    films = [Film(f'{ROOT}/film/{tag}-cut{i + 1}.mp4', 1920, 1080) for i in range(len(boxes))]; lab = [label(title(k)) for k in order[:6]]
    acc, cmp_, oldP = S.tex(FM.rgba32_float), S.tex(FM.rgba32_float), S.tex(FM.rgba32_float); cur = {k: S.tex(FM.rgba16_float) for k in order}; old = {k: S.tex(FM.rgba16_float) for k in order}; V = WAYS['Z4']; S.prepare(V); vpat = V.pat; vroom = S.fastroom()
    for f in range(first, first + n):
        for Q in keyed.values(): Q.make(f / 60)
        S.frame(f / 60); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e, parted=bool(keyed)); S.submit(e); S.f = vroom; V.pat = vpat; e = S.d.create_command_encoder(); S.pack(e); S.fast(e, V); S.submit(e); S.d.wait_for_idle(); vis = vroom['V']
        for k in order:
            if k in ('exact', 'again'):
                S.clear(S.acc); q = S.kernel('shadow', 'csAmbient', MAPSIZE=S.mapsize, METHOD=9)
                for i in range(64): e = S.d.create_command_encoder(); S.go(e, q, (S.w, S.h), dict(spp=32, moment=0, **{'pass': i + (64 if k == 'again' else 0)}), acc=S.acc, tlas=S.tlasA, **S.surf); S.submit(e)
                S.mean(S.amb); amb = S.amb
            elif k in keyed: e = S.d.create_command_encoder(); keyed[k].frame(e); S.submit(e); amb = keyed[k].live['V']
            else:
                W = WAYS[k]
                if f == first or W.kind == 'skyfast': W.parts2, W.out2 = S.sky(W)
                if W.kind == 'skycoarse': S.f = W.rooms[1]; e = S.d.create_command_encoder(); S.pack(e); S.submit(e)
                e = S.d.create_command_encoder(); [p(e) for p in W.parts2.values()]; S.submit(e); amb = W.out2
            S.clear(acc); e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csShade'), (S.w, S.h), dict(moment=0), tVis=vis, tAmb=amb, outA=acc, tP=S.tP, tG=S.tG, tN=S.tN, tC=S.tC); S.go(e, S.kernel('picture', 'csEncode'), (S.w, S.h), tA=acc, outA=cur[k]); S.submit(e); S.d.wait_for_idle()
        c = S.camnow; ty = math.tan(c[4] / 2); w = prev or c; v4 = lambda v, q=0.: [*map(float, v), float(q)]; row = {}
        for k in order[1:]:
            e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csCompare'), (S.w, S.h), curC=cur[k], curR=cur['exact'], prevC=old[k], prevR=old['exact'], prevP=oldP, lin=S.lin, was=v4(w[0]), wrx=v4(w[1], ty * S.w / S.h), wry=v4(w[2], ty), wrz=v4(w[3]), outA=cmp_, tP=S.tP, tC=S.tC); S.submit(e); S.d.wait_for_idle(); m = cmp_.to_numpy(); d = m[::2, ::2, 0]; row[k] = [d.mean() * 100, np.quantile(d, .99) * 100]
            if prev: z = m[..., 1][m[..., 2] > 0]; row[k] += [z.mean() * 100, np.quantile(z[::4], .99) * 100, np.quantile(z[::2], .999) * 100]
        if f > first: rows.append(row)
        if f == still: [save(f'{ROOT}/try/{tag}-{f}-{k}{os.environ.get("TAG", "")}.png', cur[k].to_numpy()[..., :3]) for k in order]
        pics = [cur[k].to_numpy()[..., :3].astype(np.float32) for k in order[:6]] if films else []
        for F, (x, y, z) in zip(films, boxes):
            G = np.zeros((1080, 1920, 3), np.float32) + .07
            for q, p in enumerate(pics): u, v = q % 3 * 640, q // 3 * 540; G[v:v + 30, u:u + 640] = lab[q]; G[v + 30:v + 540, u:u + 638] = p[y:y + 510 // z + 1, x:x + 638 // z + 1].repeat(z, 0).repeat(z, 1)[:510, :638]
            F.add(G)
        e = S.d.create_command_encoder(); [e.copy_texture(old[k], 0, 0, [0, 0, 0], cur[k], 0, 0, [0, 0, 0]) for k in order]; e.copy_texture(oldP, 0, 0, [0, 0, 0], S.tP, 0, 0, [0, 0, 0]); S.submit(e); S.d.wait_for_idle(); prev = c
    [F.end() for F in films]; print(a[1], n, 'frames', *[f'{k}: {len(Q.times)} keys, {Q.made} made' for k, Q in keyed.items()], 'the sky alone, OKLab x 100: error mean, 99th | crawl mean, 99th, 99.9th')
    for k in order[1:]: v = np.mean([r[k] for r in rows], 0); print(f'  {k:6} {v[0]:.3f} {v[1]:.2f} | {v[2]:.3f} {v[3]:.2f} {v[4]:.2f}', flush=True)
