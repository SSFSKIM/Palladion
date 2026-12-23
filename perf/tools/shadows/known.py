"""known.py: rays of the lamps left out where the key views of the still scene know the answer. A key view keeps of each surface and lamp whether it and all within ROUND of its pixels is lit, or dark.
Run: known.py SCENE FIRST FRAMES MODE [--boxes x,y,k ...]   MODE: count | film | ms (at one frame)
The scene may end in @fixed: the lamps stand where they are at 2.5 s. Env: KEYDIV, KEYRAYS, ROUND, STRICT, SWEEP=1 (a lamp that moves is tested where it stands between a key view's neighbours), BIG."""
from keyviews import *

RAYS, ROUND, STRICT, SWEEP = (int(os.environ.get(k, d)) for k, d in (('KEYRAYS', 4), ('ROUND', 2), ('STRICT', 0), ('SWEEP', 1)))


class KeyLamps(KeySky):
    def __init__(s, S, W, last=300):
        super().__init__(S, W, last); s.lampmoves = max(np.abs(np.asarray(a.w) - b.w).max() + np.abs(np.asarray(a.at) - b.at).max() for a, b in zip(S.S.lamps(0), S.S.lamps(1.))) > 1e-9
        s.kpat, _ = S.sharepat(RAYS * 16, RAYS, S.S.L[0].sun and False, True); s.lamproom = S.fastroom(); s.lamproom.update(K=s.live['K'], S=s.live['S']); s.knows = S.tex(FM.r16_uint, 4); s.E = dict(VERDICT=1, STRICT=STRICT, LAMPS=S.nl)
        k = 'q', *s.size; s.q2 = S.tex(FM.r8_uint, 4, *s.size); s.counts = S.d.create_buffer(size=128, struct_size=4, usage=U.unordered_access | U.shader_resource | U.copy_destination)
    M = 8
    def sweep(s, k):
        S = s.S; i = s.times.index(k); a, b = s.times[max(i - 1, 0)], s.times[min(i + 1, len(s.times) - 1)]; ts = np.linspace(a, b, s.M) / 60 if s.lampmoves and SWEEP else [k / 60] * s.M; return S.d.create_buffer(usage=U.shader_resource, struct_size=112, data=np.stack([S.lampdata(t) for t in ts], 1).reshape(-1, 28))
    def more(s, e, room, r, k):
        S = s.S
        if 'Q' not in r: r['Q'] = S.tex(FM.r8_uint, 4)
        r['sweep'] = s.sweep(k); s.verdict(e, room, r)
    def verdict(s, e, room, r):
        S = s.S; keys = dict(tK=room['K'], tS=room['S']); D = dict(LAMPS=S.nl, SAMPLES=RAYS, ROUND=ROUND); S.go(e, S.kernel('fast', 'csVerdict', **D), (S.w, S.h), dict(moment=0, n=s.M), tlas=S.tlasC, pat=s.kpat, sweep=r['sweep'], outQ=r['Q'], **keys)
        S.go(e, S.kernel('fast', 'csWiden', **D), (S.w, S.h), {'pass': 0}, inQ=r['Q'], outQ=s.q2, **keys); S.go(e, S.kernel('fast', 'csWiden', **D), (S.w, S.h), {'pass': 1}, inQ=s.q2, outQ=r['Q'], **keys)
    def also(s, a, b):
        f = s.lamproom; o = dict(keyQ=[a['Q'], b['Q']], outKnown=s.knows, outVL=f['V'], outBL=f['B'], outWL=f['W'], argsL=f['args'], listL=f['list'], boxes=s.boxes)
        return {**o, 'count': s.counts} if s.E.get('COUNT') else o
    def lamps(s, e, W):
        """The lamps' passes with what take() found."""
        S = s.S; old = S.f; S.f = s.lamproom; k = dict(known=s.knows)
        if s.mov: k['tlasB'] = S.tlasM
        S.fast(e, W, known=k); S.f = old
    def take(s, e): s.S.go(e, s.S.kernel('fast', 'csZero'), (1,), args=s.lamproom['args']); super().take(e)


def scene(name):
    """A study whose lamps may be held still."""
    base, _, how = name.partition('@'); S = Study(base if how == 'fixed' else name, *((3840, 2160) if os.environ.get('BIG') else (1920, 1080)))
    if how == 'fixed': L = S.S.lamps(2.5); S.S.lamps = lambda t: L; S.fit()
    return S


if __name__ == '__main__':
    from timing import clock
    from sequence import Film, label
    a = sys.argv; name, first, n, mode = a[1], int(a[2]), int(a[3]), a[4]; S = scene(name); W = WAYS['Z2']; S.prepare(W); Q = KeyLamps(S, WAYS['kmn4'], first + n); today = S.fastroom(); today.update(K=Q.live['K'], S=Q.live['S']); tag = f'known-{name[:2]}' + ('-fixed' if 'fixed' in name else '') + ('-4k' if S.h > 1080 else '') + f'-k{RAYS}r{ROUND}d{DIV}'
    def begin(f):
        Q.make(f / 60); S.frame(f / 60); S.vm = 0; S.f = Q.live; e = S.d.create_command_encoder(); S.view(e); S.rays(e, parted=True); S.pack(e); S.submit(e)
    def old(e): S.f = today; S.fast(e, W); S.f = Q.live
    def zero(): S.d.wait_for_idle(); Q.counts.copy_from_numpy(np.zeros(32, np.uint32))
    get = lambda: (S.d.wait_for_idle(), Q.counts.to_numpy().view(np.uint32).astype(float))[1]
    print(name, S.h, f'| key views {Q.size[1]} lines, {RAYS} rays, {ROUND} pixels round, strict {STRICT} | lamp moves: {bool(Q.lampmoves)}, sweep {SWEEP} | keys', [t for t in Q.times if first - 60 < t < first + n + 60], flush=True)
    if mode == 'count':
        C = []
        for f in range(first, first + n, 7):
            begin(f); zero(); S.g['count'] = Q.counts; S.extra = dict(COUNT=1); e = S.d.create_command_encoder(); old(e); S.submit(e); t = get(); zero(); Q.E['COUNT'] = 1; e = S.d.create_command_encoder(); Q.movers(e) if Q.mov else 0; Q.take(e); S.submit(e); c = get(); zero(); e = S.d.create_command_encoder(); Q.lamps(e, W); S.submit(e); r = get(); C.append(np.r_[c, t[16], r[16], r[17]])
        c = np.mean(C, 0); p = lambda i: f'{c[i] / c[0] * 100:.1f}'; print(f'  surfaces x lamps that face: decided {p(1)} %, edge {p(4)}, unseen {p(3)}, mover near {p(2)}, on a mover {p(5)} | surfaces with no ray {c[11] / c[10] * 100:.1f} % | tiles with no ray {100 - c[9] / c[8] * 100:.1f} %')
        print(f'  rays a frame, thousands: today {c[32] / 1e3:.0f}, now {c[33] / 1e3:.0f} and {c[34] / 1e3:.0f} against movers alone: {100 - (c[33] + c[34]) / c[32] * 100:.1f} % gone', flush=True)
    if mode == 'ms':
        begin(first); e = S.d.create_command_encoder(); [p(e) for p in Q.parts().values()]; S.submit(e); S.d.wait_for_idle(); E = dict(Q.E)
        def plain(e): Q.E = {}; keep = Q.also; Q.also = lambda a, b: {}; KeySky.take(Q, e); Q.also = keep; Q.E = E
        P = {'lamps today': old, "sky reading": plain, 'reading both': Q.take, 'lamps now': lambda e: (Q.take(e), Q.lamps(e, W))}; r = clock(S, P, 40); m = {k: v[1] for k, v in r.items()}; b = {k: v[0] for k, v in r.items()}
        room = {**Q.work, 'K': Q.kept[Q.pair[1]]['K']}; rec = Q.kept[Q.pair[1]]; S.d.wait_for_idle(); Q.small(True); S.frame(Q.pair[1] / 60); S.vm = 0; S.f = room; e = S.d.create_command_encoder(); S.view(e, 0, True); S.rays(e, parted=True); S.pack(e); S.submit(e); v = clock(S, {'verdict': lambda e: Q.verdict(e, room, rec)}, 24)['verdict']; Q.small(False); N = Q.pair[1] - Q.pair[0]
        for q, x in (('best', b), ('middle', m)): print(f'  {q}: lamps today {x["lamps today"]:.3f} | now {x["lamps now"] - x["reading both"]:.3f}, reading beside the sky {x["reading both"] - x["sky reading"]:.3f} (of {x["reading both"]:.3f}), key view {v[q == "middle"]:.2f} / {N} = {v[q == "middle"] / N:.3f} | together {x["lamps now"] - x["sky reading"] + v[q == "middle"] / N:.3f}', flush=True)
    if mode == 'film':
        boxes = [tuple(map(int, x.split(','))) for x in a[a.index('--boxes') + 1:]] if '--boxes' in a else []; order = ['exact', 'today', 'known']; films = [Film(f'{ROOT}/film/{tag}-cut{i + 1}.mp4', 1920, 540) for i in range(len(boxes))]; lab = [label(x) for x in ('Exact: 1,024 rays', '2 rays shared, today', '2 rays shared, key views decide')]
        ex = S.tex(FM.rgba16_float, 4); acc, cmp_, oldP = (S.tex(FM.rgba32_float) for _ in range(3)); cur, was = ({k: S.tex(FM.rgba16_float) for k in order} for _ in range(2)); prev = None; rows = []; seen = []; worst = {k: [] for k in order[1:]}; still = int(os.environ.get('STILL', -1)); jump = {k: [] for k in order[1:]}
        def light(x, q=0): y = x.to_numpy(layer=q); return y[..., :3].astype(np.float32) if y.dtype != np.uint8 else np.stack([np.ascontiguousarray(y).view(np.uint32).reshape(S.h, S.w) >> 10 * c & 1023 for c in range(3)], 2) / 1023.
        for f in range(first, first + n):
            begin(f); e = S.d.create_command_encoder(); old(e); [p(e) for p in Q.parts().values()]; Q.lamps(e, W); S.submit(e); S.d.wait_for_idle(); S.exact(1024, out=ex); src = dict(exact=ex, today=today['V'], known=Q.lamproom['V']); amb = Q.live['V']
            for k in order: S.clear(acc); e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csShade'), (S.w, S.h), dict(moment=0), tVis=src[k], tAmb=amb, outA=acc, tP=S.tP, tG=S.tG, tN=S.tN, tC=S.tC); S.go(e, S.kernel('picture', 'csEncode'), (S.w, S.h), tA=acc, outA=cur[k]); S.submit(e); S.d.wait_for_idle()
            c = S.camnow; ty = math.tan(c[4] / 2); w = prev or c; v4 = lambda v, q=0.: [*map(float, v), float(q)]; row = {}
            for k in order[1:]:
                e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csCompare'), (S.w, S.h), curC=cur[k], curR=cur['exact'], prevC=was[k], prevR=was['exact'], prevP=oldP, lin=S.lin, was=v4(w[0]), wrx=v4(w[1], ty * S.w / S.h), wry=v4(w[2], ty), wrz=v4(w[3]), outA=cmp_, tP=S.tP, tC=S.tC); S.submit(e); S.d.wait_for_idle(); m = cmp_.to_numpy(); d = m[..., 0]; row[k] = [d.mean() * 100, np.quantile(d[::2, ::2], .99) * 100, np.quantile(d[::2], .999) * 100, (d > .02).mean() * 100]
                if prev: z = m[..., 1][m[..., 2] > 0]; row[k] += [z.mean() * 100, np.quantile(z[::4], .99) * 100, np.quantile(z[::2], .999) * 100]; jump[k].append((f, row[k][4], row[k][6]))
            R, K = light(ex), Q.knows.to_numpy(layer=0).astype(int); X = light(src['known']); T = light(src['today']); on = S.tC.to_numpy() > 0
            e = {k: None for k in order[1:]}; dk = on & np.any([(K >> 3 * j & 7 != 0) & (K >> 3 * j & 7 != 5) for j in range(S.nl)], 0)
            for k in e: S.d.wait_for_idle(); c1 = S.d.create_command_encoder(); S.go(c1, S.kernel('picture', 'csCompare'), (S.w, S.h), curC=cur[k], curR=cur['exact'], prevC=cur[k], prevR=cur['exact'], prevP=oldP, lin=S.lin, was=v4(c[0]), wrx=v4(c[1], ty * S.w / S.h), wry=v4(c[2], ty), wrz=v4(c[3]), outA=cmp_, tP=S.tP, tC=S.tC); S.submit(c1); S.d.wait_for_idle(); e[k] = cmp_.to_numpy()[..., 0] * dk
            q = np.unravel_index(e['known'].argmax(), e['known'].shape); seen.append([(e[k] > .02).sum() for k in e] + [((e['known'] > .02) & (e['today'] < .02)).sum(), ((e['today'] > .02) & (e['known'] < .02)).sum(), e['known'].max() * 100, f, q[1], q[0]])
            for j in range(S.nl):  # where a key view decided and is wrong: the exact share beside it, by pixels and by the largest patch
                b = K >> 3 * j & 7; dec = on & ((b == 1) | (b >= 2) & (b < 4)); d = np.abs(X - R)[..., j] * dec; bad = d > .1; worst['known'].append((float(d.max()), int(bad.sum()), int((d > .3).sum()), f, j, *map(int, np.unravel_index(d.argmax(), d.shape)[::-1])))
            if prev: rows.append(row)
            if f == still: [save(f'{ROOT}/try/{tag}-{f}-{k}.png', cur[k].to_numpy()[..., :3]) for k in order]; save(f'{ROOT}/try/{tag}-{f}-wrong.png', np.stack([np.abs(X - R)[..., 0] * ((K & 7) != 0) * ((K & 7) != 5), R[..., 0], X[..., 0]], 2)); save(f'{ROOT}/try/{tag}-{f}-map.png', np.stack([(K >> 3 * min(c, S.nl - 1) & 7) / 4. for c in range(3)], 2))
            if films: pics = [cur[k].to_numpy()[..., :3].astype(np.float32) for k in order]
            for F, (x, y, z) in zip(films, boxes):
                G = np.zeros((540, 1920, 3), np.float32) + .07
                for q, p in enumerate(pics): u = q * 640; G[:30, u:u + 640] = lab[q]; G[30:540, u:u + 638] = p[y:y + 510 // z + 1, x:x + 638 // z + 1].repeat(z, 0).repeat(z, 1)[:510, :638]
                F.add(G)
            e = S.d.create_command_encoder(); [e.copy_texture(was[k], 0, 0, [0, 0, 0], cur[k], 0, 0, [0, 0, 0]) for k in order]; e.copy_texture(oldP, 0, 0, [0, 0, 0], S.tP, 0, 0, [0, 0, 0]); S.submit(e); S.d.wait_for_idle(); prev = c
        [F.end() for F in films]
        for k in order[1:]: v = np.mean([r[k] for r in rows], 0); print(f'  {k:6} error {v[0]:.3f} {v[1]:.2f} {v[2]:.2f}, over 2: {v[3]:.3f} % | crawl {v[4]:.3f} {v[5]:.2f} {v[6]:.2f}; worst frame {max(jump[k], key=lambda x: x[1])}; at a new key view', ' '.join(f'{x[1]:.3f}' for x in jump[k] if x[0] in Q.times), flush=True)
        z = np.array(seen, float); b = z[z[:, 4].argmax()]; print(f'  in the finished picture, at decided surfaces, pixels off by over 2: today {z[:, 0].mean():.0f}, known {z[:, 1].mean():.0f}; newly {z[:, 2].mean():.0f}, no longer {z[:, 3].mean():.0f}; the farthest {b[4]:.1f} at frame {b[5]:.0f} pixel {b[6]:.0f},{b[7]:.0f}', flush=True)
        q = worst['known']; w = max(q); print(f'  decided places wrong by over a tenth of a lamp: mean {np.mean([x[1] for x in q]):.1f} pixels a lamp and frame, over three tenths {np.mean([x[2] for x in q]):.2f}; most {max(x[1] for x in q)}, {max(x[2] for x in q)} | worst {w[0]:.2f} at frame {w[3]} lamp {w[4]} pixel {w[5]},{w[6]}', flush=True)
