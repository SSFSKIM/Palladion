"""The ways to draw light inside things, beside the exact picture. ways.py SCENES [spp] [WxH] [t] [WAYS]"""
import sys, time, types
import numpy as np
from study import *
import kept
env = lambda k, d: type(d)(os.environ.get(k, d))


def packed(i, w):
    """Entries in 8 bytes: place or group (24 bits), how much of it comes from far (8); the three weights on one exponent (9, 9, 9, 5)."""
    m = np.maximum(w[..., :3], 0); e = np.clip(np.floor(np.log2(np.maximum(m.max(-1), 1e-12))) + 1, -15, 16); q = np.minimum(np.round(m / 2.**(e - 9)[..., None]), 511).astype(np.uint32); out = np.empty((*i.shape, 2), np.uint32); out[..., 0] = np.where(i == 0xffffffff, 0xffffffff, (i & 0xffffff) | (np.round(np.clip(w[..., 3], 0, 1) * 254).astype(np.uint32) << 24)); out[..., 1] = q[..., 0] | q[..., 1] << 9 | q[..., 2] << 18 | (e + 15).astype(np.uint32) << 27; return out
class Ways(Study):
    READ = 1.5; LEVELS = 7; patience = env('PATIENCE', 75.); born = time.time()  # a turn on the shared card is 2 minutes: rows not done by then are gone on with in the next
    BUILD_T = env('BUILD_T', -1.)  # the time whose shapes the ways inside are found in; -1: the time drawn
    def build(s, most=env('MOST', 16384), S=env('SPOTS', 8), walks=env('WALKS', 384), M=env('ROW', 256), spacing=env('SPACING', .5)):
        """Places and rows of every thing with a medium."""
        os.makedirs(f'{ROOT}/kept', exist_ok=True); s.K = K = []; at = {}
        for i in s.media: T = s.S.things[i]; k = at[i] = kept.Kept(s, i, spacing * float(np.median(T.mfp)), most, S, walks, M, env('RELIEF', 1) > 0, env('SEEN', 1) > 0) if T.same is None else kept.copied(at[T.same], i, *T.pose); K.append(k)
        s.np_ = np.cumsum([0] + [k.n for k in K]); s.S_ = S; s.M = M; s.walks = walks; cells, inc, cb = [], [], 0; pl = np.zeros(s.np_[-1], dtype=[('rest', '<f4', 3), ('obj', '<u4'), ('n', '<f4', 3), ('area', '<f4'), ('c', '<f4', 3), ('pad', '<f4')]); sp = np.zeros((s.np_[-1] * S, 4), np.uint32)
        for k, a in zip(K, s.np_):
            q = pl[a:a + k.n]; q['rest'], q['obj'], q['n'], q['area'], q['c'] = k.P, k.i, k.N, k.area, k.colour; side = float(np.median(k.r[k.seen])) * 1.2; q['pad'] = k.r * s.READ * 1.25; h, o, m = kept.grid(k.P, q['pad'].astype(float), side, k.seen); h[:, 0] += sum(map(len, inc)); cells.append(h); inc.append((o + a).astype(np.uint32)); z = sp[a * S:(a + k.n) * S]; z[:, 0] = k.st.ravel() + s.nf[k.i]; z[:, 1:3] = k.sb.reshape(-1, 2).astype(np.float32).view(np.uint32)
            s.objs[k.i, 5] = [a, k.n, side, cb]; s.objs[k.i, 6, 3] = bits(m); k.side, k.m, k.cb = side, m, cb; cb += m
        s.g.update(places=s.buf(pl, 48), cells=s.buf(np.concatenate(cells), 8), inCell=s.buf(np.concatenate(inc), 4), spotsAt=s.buf(sp, 16)); s.pl = pl; s.groups()
    def groups(s):
        """All coarser levels of all things, after all places."""
        n0 = s.np_[-1]; at = n0; s.lev = []; kids, kid = [np.zeros((n0, 2), np.uint32)], []; nk = 0
        for l in range(1, kept.LEVELS):
            first = at
            for k, a in zip(s.K, s.np_):
                k.base = k.base if l > 1 else [a]; up = k.up[l - 1]; n = k.nlev[l]; w = k.area if l == 1 else k.garea; k.garea = np.bincount(up, weights=w, minlength=n); o = np.argsort(up, kind='stable'); c = np.bincount(up, minlength=n); h = np.zeros((n, 2), np.uint32); h[:, 1] = c; f = np.r_[0, np.cumsum(c)[:-1]]; h[:, 0] = nk + 2 * f; q = np.zeros(2 * len(up), np.uint32)
                for g in range(n): q[2 * f[g]:2 * f[g] + c[g]] = o[f[g]:f[g] + c[g]] + k.base[l - 1]; q[2 * f[g] + c[g]:2 * f[g] + 2 * c[g]] = w[o[f[g]:f[g] + c[g]]].astype(np.float32).view(np.uint32)
                kids.append(h); kid.append(q); nk += len(q); k.base.append(at); at += n
            s.lev.append((first, at - first))
        s.g['kids'] = s.buf(np.concatenate(kids), 8); s.g['kid'] = s.buf(np.concatenate(kid), 4); s.f['plE'] = s.new(at); s.f['plB'] = s.new(n0); s.f['plF'] = s.f['plFr'] = s.new(n0); s.f['plL'] = s.f['plLr'] = s.new(n0); s.f['plEr'], s.f['plBr'] = s.f['plE'], s.f['plB']
    def number(s, k, x): b = np.r_[0, np.cumsum(k.nlev)]; l = np.searchsorted(b, np.maximum(x, 0), 'right') - 1; return x - b[l] + np.array(k.base)[l]  # a body's own numbering, places and groups, in that of all bodies
    def rows(s):
        """The exchange, by walks through each thing at rest. Kept on disk."""
        I, Z = [], []; s.t_rows = 0.
        for k, a in zip(s.K, s.np_):
            if s.BUILD_T >= 0 and not k.path.endswith(f'-at{s.BUILD_T:g}.npz') and s.S.things[k.i].at is not None: k.path = k.path[:-4] + f'-at{s.BUILD_T:g}.npz'
            if not env('SMOOTH', 0): k.path = k.path[:-4] + '-plain.npz'
            raw = k.path[:-4].replace('-plain', '') + '.raw.npz'
            if not os.path.exists(k.path) and os.path.exists(raw): z = np.load(raw); np.savez(k.path, x=z['x'], w=z['w'] if not env('SMOOTH', 0) else kept.smooth_far(k, z['x'], z['w'], [z[f'G{l}'] for l in range(kept.LEVELS)], int(z['W']), kept.diffusion_length(k.colour.mean(0).clip(.02, .999), np.array(s.S.things[k.i].mfp))))
            if not os.path.exists(k.path):
                T0 = time.time(); keep = s.g['V'], s.g['N']; B = min(256, max(8, int(1.2e8 / k.n / 12))); acc = s.d.create_buffer(usage=s.rw | U.copy_source, struct_size=4, size=B * k.n * 12); lost = s.d.create_buffer(usage=s.rw | U.copy_source, struct_size=4, size=4); e = s.d.create_command_encoder(); e.clear_buffer(lost); s.submit(e); ii, ww, tot = [], [], []; at0 = 0; W = max(2048, s.walks * 1000000 // k.n // 256 * 256); per = max(64, 64 * int(16384 / max(k.n, 2048))); G = [np.zeros((n, n, 3), np.float32) if 0 < l < kept.LEVELS - 1 else np.zeros(1) for l, n in enumerate(k.nlev)]; T = kept.tree(k)
                part = k.path[:-4] + '.part.npz'
                if os.path.exists(part): z = np.load(part); at0, G = int(z['b']), [z[f'G{l}'] for l in range(kept.LEVELS)]; ii, ww, tot = [z['x']], [z['w']], [z['tot']]; lost0 = int(z['lost'])
                else: lost0 = 0
                for b in range(at0, k.n, B):
                    if time.time() - s.born > s.patience:
                        ii and np.savez(part, b=b, **{f'G{l}': q for l, q in enumerate(G)}, x=np.concatenate(ii), w=np.concatenate(ww), tot=np.concatenate(tot), lost=lost0 + int(lost.to_numpy().view(np.uint32)[0])); print(f'  {s.S.name}/{s.S.things[k.i].name}: {b} of {k.n} places done, more next time', flush=True); sys.exit(3)
                    e = s.d.create_command_encoder(); e.clear_buffer(acc); s.submit(e)
                    for z in range(0, W, per): e = s.d.create_command_encoder(); s.go(e, s.kernel('kept', 'csRows', BUILD=1), (min(B, k.n - b),), {'a': [min(65536., 1.5e9 / W), float(a + b), float(k.n), float(min(B, k.n - b))], 'b': [k.side, float(k.m), float(s.S_), float(k.i)], 'n': per, 'pass': z, 'seed': z + 5}, acc=acc, lost=lost); s.submit(e)
                    s.d.wait_for_idle(); r = acc.to_numpy().view(np.uint32)[:min(B, k.n - b) * k.n * 3].reshape(-1, k.n, 3).astype(np.float32) / min(65536., 1.5e9 / W) / W; tot.append(r.sum(1)); kept.gather_groups(r, b, k, G); x, w = kept.thin(r, b, *T, s.M, W); ii.append(x); ww.append(w)
                x, w = np.concatenate(ii), np.concatenate(ww); w0 = w; env('RAW', 0) and np.savez(k.path[:-4] + '.raw.npz', x=x, w=w0, W=W, **{f'G{l}': q for l, q in enumerate(G)}); w = w0 if not env('SMOOTH', 0) else kept.smooth_far(k, x, w0, G, W, kept.diffusion_length(k.colour.mean(0).clip(.02, .999), np.array(s.S.things[k.i].mfp))); print(f'  {s.S.name}/{s.S.things[k.i].name}: {k.n} places {k.d * 1e3:.2f} mm apart, groups {k.nlev[1:]}, {W} walks each {time.time() - T0:.1f}s, lost {(lost0 + int(lost.to_numpy().view(np.uint32)[0])) / k.n / W:.2%}, light out / colour {(np.concatenate(tot) / k.colour).mean(0).round(3)}, entries kept {(x >= 0).sum(1).mean():.0f}, told {w0.sum((0, 1)) / np.concatenate(tot).sum(0)}, smoothed {w.sum((0, 1)) / np.concatenate(tot).sum(0)}', flush=True); np.savez(k.path, x=x, w=w); os.path.exists(part) and os.remove(part)
            z = np.load(k.path); x, w = z['x'], z['w'].astype(np.float32); g = s.number(k, x); I.append(np.where(x < 0, 0xffffffff, g).astype(np.uint32)); c, cn = (np.concatenate(q) for q in kept.centres(k)[:2]); k.D = 1.5 * float(np.median(s.S.things[k.i].mfp)) + float(np.median(k.r[k.seen])); u = np.clip(np.einsum('ijk,ik->ij', cn[np.maximum(x, 0)], k.N) + .5, 0, 1); far = 1 - np.exp(-(((c[np.maximum(x, 0)] - k.P[:, None])**2).sum(2) / k.D**2)) * u * u * (3 - 2 * u); Z.append(np.concatenate([w, far[..., None].astype(np.float32)], 2)); s.relief(k, a, w, far)
        s.g['rowP'] = s.buf(packed(np.concatenate(I), np.concatenate(Z)), 8); s.g['relief'] = s.buf(s.fac, 12)
    def relief(s, k, a, w, far, walks=env('FINE', 8192)):
        """How much more or less light comes out at each corner of the mesh than the places about it say, for light from near and from far: folds, rims, bones under the skin. Two numbers a colour, found by walks at build."""
        f = s.__dict__.setdefault('fac', np.ones((len(s.rest), 2, 3), np.float32)); T = s.S.things[k.i]; v = slice(s.nv[k.i], s.nv[k.i + 1]); path = k.path[:-4] + '.fine2.npz'
        if not walks: return
        if getattr(k, 'of', None) is not None: f[v] = f[s.nv[k.of.i]:s.nv[k.of.i + 1]]; return
        p = kept.fine_points(k, T.V, T.F); n = len(p['P'])
        if not n: return
        if os.path.exists(path): G = np.load(path)['G']
        else:
            T0 = time.time(); own = np.r_[kept.nearest(p['P'], p['N'], k.P, k.N), np.arange(k.n)]; n += k.n; q = np.zeros((n, 12), np.float32); q[:, 8:11] = k.colour[own]; q[:, :3] = np.concatenate([p['P'], k.P]); sp = np.zeros((n * 8, 4), np.uint32); sp[:, 0] = np.r_[p['tri'].ravel(), k.st.ravel()] + s.nf[k.i]; sp[:, 1:3] = np.concatenate([p['b'].reshape(-1, 2), k.sb.reshape(-1, 2)]).astype(np.float32).view(np.uint32);  # the places' own numbers by the same walks: only their proportion counts
            scale = 1.5e9 / walks; b = dict(places=s.buf(q, 48), spotsAt=s.buf(sp, 16), acc=s.d.create_buffer(usage=s.rw | U.copy_source, struct_size=4, size=n * 24)); e = s.d.create_command_encoder(); e.clear_buffer(b['acc']); s.submit(e)
            for z in range(0, walks, 64): e = s.d.create_command_encoder(); s.go(e, s.kernel('kept', 'csFine', BUILD=1), (n,), {'a': [scale, 0., k.D, float(n)], 'b': [0., 0., 8., float(k.i)], 'n': 64, 'pass': z, 'seed': z + 991}, **b); s.submit(e)
            s.d.wait_for_idle(); G = b['acc'].to_numpy().view(np.uint32).reshape(n, 2, 3) / scale / walks / np.maximum(k.colour[own], 1e-3)[:, None]; np.savez(path, G=G); print(f'  {s.S.name}/{T.name}: light out told at {n} corners by {walks} walks each, {time.time() - T0:.1f}s, near and far {G.mean(0).round(3).tolist()}', flush=True)
        n = len(p['P']); val, G = G[n:], G[:n]; e = 4. / walks; Q = types.SimpleNamespace(P=k.P, N=k.N, r=k.r, n=k.n); val = np.concatenate([kept.sure(Q, val[:, z] + e, 1.5 / (val[:, z] + e) / walks, 24, True) for z in (0, 1)], 1); reach = s.pl['pad'][a:a + k.n]; m = kept.read_at(k, p['P'], p['N'], reach, val).reshape(n, 2, 3); q = types.SimpleNamespace(P=p['P'], N=p['N'], r=p['r'], n=n)
        out = np.stack([(kept.sure(q, G[:, z] + e, 1.5 / (G[:, z] + e) / walks, 24, True)) / m[:, z] for z in (0, 1)], 1); print(f'  {s.S.name}/{T.name}: factors near 1/50/99 % {np.percentile(out[:, 0], (1, 50, 99)).round(2)}, far {np.percentile(out[:, 1], (1, 50, 99)).round(2)}'); f[v] = kept.to_vertices(p, np.clip(out, .2, 5).reshape(n, 6)).reshape(-1, 2, 3)
    def rows_by_formula(s):
        I, Z = [], []
        for k, a in zip(s.K, s.np_):
            T = kept.tree(k); x, w = [], []
            for b in range(0, k.n, 256): r = kept.by_formula(k.P, k.N, k.area, k.colour, np.array(s.S.things[k.i].mfp), b, min(256, k.n - b)); q = kept.thin(r, b, *T, s.M, 1 << 30); x.append(q[0]); w.append(q[1])
            x, w = np.concatenate(x), np.concatenate(w); I.append(np.where(x < 0, 0xffffffff, s.number(k, x)).astype(np.uint32)); Z.append(np.concatenate([w, np.zeros((*w.shape[:2], 1), np.float32)], 2))
        return dict(rowP=s.buf(packed(np.concatenate(I), np.concatenate(Z)), 8))
    def mark(s, e, n):
        if getattr(s, 'clock', None) is not None: s.clock.append(n); e.write_timestamp(s.q, len(s.clock))
    def keptlight(s, e):
        n = int(s.np_[-1]); s.go(e, s.kernel('kept', 'csSpots'), (n,), {'a': [0., float(n), 0., 0.], 'b': [0., 0., float(s.S_), 0.]}, plE=s.f['plE']); s.mark(e, 'light at places')
        for f, c in s.lev: s.go(e, s.kernel('kept', 'csGroups'), (c,), {'a': [0., float(f), float(c), 0.]})
        s.go(e, s.kernel('kept', 'csExchange'), (n,), {'a': [0., float(n), 0., 0.], 'b': [float(s.M), 0., 0., 0.]}); s.mark(e, 'exchange'); s.go(e, s.kernel('kept', 'csRead', READ=s.READ), (s.ns,), {}, sOut=s.f['sB'], sDet=s.f['sD0']); s.mark(e, 'reading')
    def detail(s, e, levels=None, found=0.):
        levels = levels or s.LEVELS; a, b = s.f['sD0'], s.f['sD1']
        for l in range(levels + 1):
            s.go(e, s.kernel('detail', 'csAdd'), (s.w, s.h), {'b': [float(l), float(levels), 0., 0.]}, sD=a, sSum=s.f['sB'])
            if l < levels: s.go(e, s.kernel('detail', 'csSpread'), (s.w, s.h), {'b': [float(l), float(levels), 0., found]}, sD=a, sDo=b); a, b = b, a
        s.mark(e, 'fine part')
    def through(s, e, n=4, levels=None, bare=0.):
        t = s.f.setdefault('sThru', s.new(s.px * 2))
        if levels is False: s.go(e, s.kernel('kept', 'csThrough', READ=s.READ, THROUGH=1), (s.ns,), {'n': n, 'b': [0., 0., 0., bare]}, sThru=t, sDet=s.f['sD0']); s.mark(e, 'other side'); return
        levels = levels or s.LEVELS; t = s.f.setdefault('sThru', s.new(s.px * 2)); s.go(e, s.kernel('kept', 'csThrough', READ=s.READ, THROUGH=1), (s.ns,), {'n': n, 'b': [0., 0., 0., bare]}, sThru=t, sDet=s.f['sD0']); s.mark(e, 'other side')
        a, b = t, s.f.setdefault('sD2', s.new(s.px * 2)); c = s.f['sD1']
        for l in range(levels + 1):
            s.go(e, s.kernel('detail', 'csAddThrough'), (s.w, s.h), {'b': [float(l), float(levels), 0., 0.]}, sD=a, sThruR=t, sSum=s.f['sB'])
            if l < levels: s.go(e, s.kernel('detail', 'csSpread'), (s.w, s.h), {'b': [float(l), float(levels), 1., 0.]}, sD=a, sDo=b); a, b = b, (c if a is t else a)
        s.mark(e, 'its fine part')
    def enough(s):
        """How many levels the fine part needs in this view: up to where the medium spreads no further, or the places are fine enough."""
        eye = np.array(s.P['eye'][:3]); most = 1
        for k in s.K:
            T = s.S.things[k.i]; V = s.now[s.nv[k.i]:s.nv[k.i + 1]]; z = max(np.linalg.norm(V[::7] - eye, axis=1).min() * .95, 1e-4); px = z * 2 * s.P['ry'][3] / s.h; c = np.clip(k.colour.mean(0), 0, .999); kap = ((1.9 - c + 3.5 * (c - .8)**2) / np.array(T.mfp)).min(); most = max(most, min(8.5 / kap, 2.5 * float(np.percentile(k.r, 95))) / px)
        return int(min(max(math.ceil(math.log2(most * 1.732)), 2), 10))
    def quick(s, e, levels=None, wide=True):
        """The fine part and the other side's. wide: levels over 2 on pictures of half the size, a quarter and so on."""
        n = levels or s.enough(); s.used = n; tex = lambda f, w, h: s.d.create_texture(format=f, width=w, height=h, usage=TU.unordered_access | TU.shader_resource); T = s.__dict__.setdefault('tq', None) or [tex(f, s.w, s.h) for f in [FM.rg32_uint] + [FM.rgba16_float] * 7]; s.tq = T; K, D0, T0, S0, D1, T1, S1, H = T; g = lambda en, b=0., **v: s.go(e, s.kernel('fast', en), (s.w, s.h), {'b': [float(b), float(n), 2. if wide else 99., 0.]}, **v)
        g('csKey', outK=K, outD=D0, outT=H, outS=S0, sDetR=s.f['sD0'], sThruR=s.f['sThru']); a, b = (D0, H, S0), (D1, T1, S1)
        for l in range((min(n, 2) if wide else n) + 1):
            g('csLevel', l, tK=K, tH=H, tD=a[0], tT=a[1], tS=a[2], outD=b[0], outT=b[1], outS=b[2]); last = a, b; a, b = b, ((D0, T0, S0) if l == 0 else a)
        if not wide or n <= 2: g('csPut', tK=K, tS=a[2], sOut=s.f['sB']); s.mark(e, 'fine part, both'); return
        D2, T2, S = last[0][0], last[0][1], a[2]; size = [(s.w, s.h)]; [size.append(((size[-1][0] + 1) // 2, (size[-1][1] + 1) // 2)) for _ in range(2, n)]
        if not hasattr(s, 'tc'): s.tc = {}
        for r in range(1, len(size)):
            if r not in s.tc: s.tc[r] = [tex(FM.rgba32_uint if q == 0 else FM.rgba16_float, *size[r]) for q in range(5)]
            q, w = s.tc[r], size[r - 1]; o = dict(cK=q[0], cC=q[1], cD=q[2], cT=q[3], cS=q[4]); i = dict(tK=K, tH=H, tD=D2, tT=T2) if r == 1 else dict(zip(('fK', 'fC', 'fD', 'fT'), s.tc[r - 1])); s.go(e, s.kernel('fast', 'csDown', FULL=1) if r == 1 else s.kernel('fast', 'csDown'), size[r], {'b': [float(r + 2), float(n), float(w[0]), float(w[1])]}, **i, **o)
        for r in range(len(size) - 2, 0, -1): s.go(e, s.kernel('fast', 'csUp'), size[r], {'b': [float(2**(r + 1)), 0., float(size[r][0]), float(size[r][1])]}, fK=s.tc[r][0], uK=s.tc[r + 1][0], uS=s.tc[r + 1][4], cS=s.tc[r][4])
        g('csPutUp', tK=K, tS=S, uK=s.tc[1][0], uS=s.tc[1][4], sOut=s.f['sB']); s.mark(e, 'fine part, both')
    def way(s, name, e=None):
        own = e is None; e = e or s.d.create_command_encoder(); s.f.setdefault('sD0', s.new(s.px * 2)); s.f.setdefault('sD1', s.new(s.px * 2)); n, _, how = name.partition(':')
        if n == 'today': s.go(e, s.kernel('ways', 'csPlain'), (s.ns,), sOut=s.f['sB'])
        elif n == 'screen': s.go(e, s.kernel('ways', 'csPlain'), (s.ns,), sOut=s.f['sB']); s.go(e, s.kernel('detail', 'csScreen'), (s.w, s.h), {'n': int(how or 256), 'b': [0., 0., 1., 0.]}, sSum=s.f['sB'])
        elif n == 'walk': e.clear_buffer(s.f['sB']); s.go(e, s.kernel('frame', 'csWalk'), (s.ns,), dict(n=int(how or 4), seed=77), sT=s.f['sB'])
        elif n == 'kept': s.keptlight(e)
        elif n == 'both': s.keptlight(e); s.detail(e)
        elif n == 'formula': keep = {q: s.g[q] for q in ('rowP',)}; s.g.update(s.formula if hasattr(s, 'formula') else s.__dict__.setdefault('formula', s.rows_by_formula())); s.keptlight(e); s.through(e); s.detail(e); s.g.update(keep)
        elif n == 'found': s.keptlight(e); s.through(e); s.detail(e, None, 1.)
        elif n == 'bare': s.go(e, s.kernel('kept', 'csBare'), (s.ns,), {}, sOut=s.f['sB'], sDet=s.f['sD0']); s.through(e, int(how or 4), None, 1.); s.detail(e, None, 1.)
        elif n in ('fast', 'full'): s.keptlight(e); s.through(e, int(how or 4), False); s.quick(e, None, n == 'fast')
        elif n == 'all': s.keptlight(e); s.through(e, int(how or 4)); s.detail(e)
        if own: s.submit(e, True)
    def see(s, t): s.frame(t); s.view(); s.light(64)


def crop(a, c, r): return a[max(c[1] - r[1], 0):c[1] + r[1], max(c[0] - r[0], 0):c[0] + r[0]]
def exact(s, n, t, spp, budget=env('EXACT_S', 40.)):
    """The exact light, two halves apart, kept on disk and added to by each run until each half has spp walks a pixel."""
    p = f'{ROOT}/truth/{n.replace("@", "-")}-{s.w}x{s.h}-{t:.4f}.npz'; os.makedirs(f'{ROOT}/truth', exist_ok=True); H = [None, None]; done = 0; T0 = time.time(); more = s.f['more'].to_numpy().view(np.uint32)[:s.px].copy()
    if os.path.exists(p):
        z = np.load(p); done = int(z['spp']); H = [z['a'], z['b']]
        if 'more' in z.files:  # a pixel's further surfaces are listed in the order the card came to them: another in each run
            c = more & 3; q = np.flatnonzero((c > 0) & ((z['more'] & 3) == c)); h = [H[0].copy(), H[1].copy()]
            for j in range(3):
                r = q[c[q] > j]
                for a, b in zip(H, h): a[s.px + (more[r] >> 2) + j] = b[s.px + (z['more'][r] >> 2) + j]
        elif s.extra > 3000: done, H = 0, [None, None]
    add = min(spp - done, 1024) if done else min(spp, 1024)
    while add > 0 and time.time() - T0 < budget:
        for i in (0, 1): s.truth(add, per=4, seed=1 + done + 500000 * i); q = s.f['sT'].to_numpy().view(np.float32).reshape(-1, 4)[:s.ns].copy(); H[i] = q if H[i] is None else H[i] + q
        done += add; add = min(spp - done, 1024)
    if done > (int(z['spp']) if os.path.exists(p) and ('more' in z.files or s.extra <= 3000) else 0): np.savez(p, a=H[0], b=H[1], spp=done, more=more)
    up = lambda q: s.buf(np.concatenate([q, np.zeros((s.px * 2 - len(q), 4), np.float32)]).astype(np.float32), 16); s.spp = done; return s.picture(up(H[0] + H[1])), s.picture(up(H[0])), s.picture(up(H[1]))
def report(n, ways, spp, w, h, t, save_=True):
    s = Ways(n, w, h); b = s.BUILD_T if s.BUILD_T >= 0 else t; s.frame(b); s.build(); s.frame(b); s.rows(); s.see(t); a, h1, h2 = exact(s, n, t, spp); D = {}; ims = {'exact': a}; m = s.mask()
    for y in ways + ['half']:  # half against half: twice the exact picture's own error, about
        if y != 'half': s.way(y); b = ims[y] = s.picture(s.f['sB']); d = differ(a, b)
        else: d = differ(h1, h2)
        D[y] = d; g = blurred(ims[y], 4) if y != 'half' else blurred(h1, 4); g = differ(g, blurred(a if y != 'half' else h2, 4)); print(f'{n:7s} {y:10s} mean {d[m].mean():6.3f}  99th {np.percentile(d[m], 99):6.2f}  over 2: {(d[m] > 2).mean():6.2%}  over 5: {(d[m] > 5).mean():6.2%} | over 9 px: mean {g[m].mean():6.3f} 99th {np.percentile(g[m], 99):6.2f}', flush=True)
    print(f'{n} exact picture: 2 x {s.spp} walks a pixel')
    if save_: np.savez_compressed(f'{OUT}/{n}.npz', **{k: (v * 255 + .5).astype(np.uint8) for k, v in ims.items()}, d=D[ways[-1]].astype(np.float16)); save(np.concatenate([np.concatenate([ims[k] for k in (list(ims) + ['exact'] * (len(ims) % 2))[i:i + 2]], 1) for i in range(0, len(ims), 2)]), f'{n}-ways.png')
    return s, ims, D
def blurred(e, r):
    from scipy.ndimage import uniform_filter
    c = np.where(e <= .04045, e / 12.92, ((e + .055) / 1.055)**2.4); c = uniform_filter(c, (2 * r + 1, 2 * r + 1, 0)); return np.where(c <= .0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9)**(1 / 2.4) - .055)
Ways.mask = lambda s: np.isin(s.f['sG'].to_numpy().view(np.uint32).reshape(-1, 4)[:s.px, 3].reshape(s.h, s.w), s.media) & (s.f['sP'].to_numpy().view(np.uint32).reshape(-1, 4)[:s.px, 3].reshape(s.h, s.w) != 0)
if __name__ == '__main__':
    names = scenes.SCENES if sys.argv[1] == 'all' else sys.argv[1].split(','); spp = int(sys.argv[2]) if len(sys.argv) > 2 else 256; w, h = map(int, (sys.argv[3] if len(sys.argv) > 3 else '960x540').split('x')); t = float(sys.argv[4]) if len(sys.argv) > 4 else 1.; W = sys.argv[5].split(',') if len(sys.argv) > 5 else ['today', 'screen', 'walk:4', 'kept', 'both', 'all']
    for n in names: report(n, W, spp, w, h, t); n
