"""many.py SCENE TIMES WAYS [ms]: scenes of many lamps (night.py), drawn by the ways of many.slang beside an exact picture; with `ms` the GPU's time by pass, at 1080p and 4K.
A way is a name of WAYS, with settings after it if wanted: m4:MIXED=.5:own=8."""
import json, math, os, sys
from study import *
import night
from timing import clock

WAYS = {'m4': dict(n=4), 'm2': dict(n=2), 'm1': dict(n=1), 'm8': dict(n=8), 'a8': dict(n=8, ALLC=1), 'a4': dict(n=4, ALLC=1), 'a2': dict(n=2, ALLC=1), 'old1': dict(old=1), 'old2': dict(old=2), 'old4': dict(old=4), 'none': dict(none=1)}
OPTS = dict(own=16, keen=.5, least=.8, calm=16, FLAT=.5)
def way(name):
    a = name.split(':'); k = {**OPTS, **WAYS[a[0]]}
    for x in a[1:]: q, v = x.split('='); k[q] = float(v) if '.' in v or 'e' in v else int(v)
    k['name'] = name; return k


def points(seed=0):
    """A lamp's points for a pixel: 4 blocks of 4 x 4 pixels, 16 places in a block, 4 points a place, as (block * 16 + place) * 4 + r. The r-th points of a block's 16 places lie one in each of 4 x 4 cells of the lamp,
    a place's four in its four quarters, four places after one another (2 x 2 pixels) in four quarters too: so a lamp that gets one ray a pixel is as evenly asked as one that gets four, and all four blocks differ."""
    from study import nested
    X = nested(64, 4, seed); out = np.zeros((256, 5)); q = lambda i: (i & 1, i >> 1 & 1)
    for b in range(4):
        Y = X[b * 64:(b + 1) * 64]; cell = np.floor(Y[:, 0] * 4).astype(int) + 4 * np.floor(Y[:, 1] * 4).astype(int); at = [list(np.flatnonzero(cell == c)) for c in range(16)]
        for p in range(16):
            (hx, hy), (lx, ly) = q(p & 3), q(p >> 2)
            for r in range(4): rx, ry = q(r); c = (hx ^ rx) * 2 + (lx ^ hy) + 4 * ((hy ^ ry) * 2 + (ly ^ hx)); out[(b * 16 + p) * 4 + r] = Y[at[c][(r + p + (p >> 2)) & 3]]
    return out


class Many(Study):
    def __init__(s, scene, w=1920, h=1080, eps=float(os.environ.get('EPS', 5e-4)), **k): s.eps = eps; super().__init__(scene, w, h, **k); s.acc = s.tex(FM.rgba32_float, 16) if h <= 1080 else s.acc
    def fit(s): s.nl = len(s.S.L); s.sunmoves = False
    def lampdata(s, t):
        D = np.array([night.record(L, t, 2**s.S.ev, s.eps) for L in s.S.lamps(t)], np.float32); n = int(os.environ.get('ONLY', 0))
        if n: c = s.S.cam(t); D[np.argsort(np.linalg.norm(D[:, :3] - (c[0] - 4 * c[3]), axis=1) + 1e3 * (D[:, 3] == 1))[n:], 20:] = 0  # the lamps nearest to what the camera sees
        return D
    def bind(s, r, P, v):
        super().bind(r, P, v)
        if r.has_field('lampSet') and s.set_:
            q = r['lampSet']['v']
            for i, L in enumerate(s.set_):
                for n, x in zip(('at', 'u', 'v', 'w', 'fit', 'E', 'z'), L): q[i][n] = x
    def room(s):
        r = s.fastroom(); tn = ((s.w + 7) // 8, (s.h + 7) // 8); us = U.unordered_access | U.shader_resource; r.update(active=s.d.create_buffer(size=8 * tn[0] * tn[1], struct_size=8, usage=us), seen=s.tex(FM.rgba32_uint, w=(s.w + 3) // 4, h=(s.h + 3) // 4), seen2=s.tex(FM.rgba32_uint, w=(s.w + 3) // 4, h=(s.h + 3) // 4), pick=s.tex(FM.rgba32_uint, 4), rough=s.tex(FM.r8_unorm, 4), edge=s.tex(FM.r32_uint, 4), lit=s.tex(FM.r11g11b10_float, 4), litS=s.tex(FM.r11g11b10_float, 4), tile=s.tex(FM.rgba32_uint, w=tn[0], h=tn[1]), **{q: s.tex(FM.rgba32_uint, w=(s.w + 3) // 4, h=(s.h + 3) // 4) for q in ('visA', 'visB', 'pure', 'wide')}, W3=s.tex(FM.r16_float, w=(s.w + 3) // 4, h=(s.h + 3) // 4), faint=s.tex(FM.rg32_uint, w=tn[0], h=tn[1]), big=s.tex(FM.rg32_uint, w=tn[0], h=tn[1]), total=s.tex(FM.r32_float, w=tn[0], h=tn[1]), ref=s.tex(FM.rg16_float, 4), **{q: s.tex(FM.rgba16_float, w=(s.w + 3) // 4, h=(s.h + 3) // 4) for q in ('far', 'farS')}, stand=s.tex(FM.rg32_uint, w=(s.w + 3) // 4, h=(s.h + 3) // 4), open=s.tex(FM.r32_float, w=tn[0], h=tn[1]), stake=s.d.create_buffer(size=256 * tn[0] * tn[1], struct_size=4, usage=us), Sh=[s.tex(FM.rgba16_float, 4), s.tex(FM.rgba16_float, 4)], V=s.tex(FM.rgba16_float, 4), V2=s.tex(FM.rgba16_float, 4), V3=s.tex(FM.rgb10a2_unorm, 4), count=s.d.create_buffer(size=128, struct_size=4, usage=us)); return r
    def open(s, t, shutter=0., moment=0):
        """The frame's own things: lamps, moved things, the ray structure, the surfaces seen."""
        s.frame(t, shutter); s.vm = moment; e = s.d.create_command_encoder(); s.rays(e); s.view(e, moment); s.submit(e)
        if not hasattr(s, 'f') or 'Sh' not in s.f: s.f = s.room()
        e = s.d.create_command_encoder(); s.pack(e); s.submit(e)
    def lamppat(s):
        """The first study's sets for 1, 2, 4 and 8 rays a pixel, one after another: a lamp that gets c of a pixel's rays takes them from the set for c."""
        if 'many' not in s.pats: s.pats['many'] = s.d.create_buffer(usage=U.shader_resource, struct_size=32, data=np.concatenate([s.sharepat(16 * c, c, False, True)[1] for c in (1, 2, 4, 8)]))
        return s.pats['many']
    def deal(s, W, k):
        """The new dealing of the points for fast.slang, whose pixel p of block b asks at (b * 16 + p) * n + t, first where t = (p ^ p >> 2) & (n - 1)."""
        n = k['old']; X = points(k.get('seed', 0)); o = np.zeros((64 * n, 5))
        for q in range(64): b, p = q >> 4, q & 15; f = (q ^ q >> 2) & (n - 1); o[q * n:q * n + n] = [X[q * 4 + ((((t - f) % n) + b) & 3)] for t in range(n)]
        def buf(X): a = np.zeros((len(X), 8), np.float32); a[:, :2] = X[:, :2] * 2 - 1; a[:, 2:4] = X[:, 2:4] - .5; a[:, 4] = X[:, 4]; return s.d.create_buffer(usage=U.shader_resource, struct_size=32, data=a)
        W.pat = buf(o); W.ownpat = buf(X)
    def many(s, e, k, first=None):
        """A view's light by all its lamps, in s.f. first: another view's room, camera and moment, whose light this one takes where it finds its surfaces there."""
        f = s.f; z = (s.w, s.h); tn = ((s.w + 7) // 8, (s.h + 7) // 8); cap = tn[0] * tn[1]; mo = dict(moment=s.vm); n = k['n']; pat = s.lamppat()
        D = dict(SAMPLES=n, OWN=k['own'], KEEN=k['keen'], LEAST=k['least'], CALM=k['calm'], NEAREST=1, GLASS=int(s.glassA > 0), GLASSALPHA=s.glassA, **{q: v for q, v in k.items() if q.isupper()}); K = lambda name, **x: s.kernel('many', name, **{**D, **x}); T = lambda o: (f['args'], o); keys = dict(tK=f['K'], tS=f['S']); tl = dict(inBig=f['big'], inTotal=f['total'], inFaint=f['faint'], inFar=f['far'], inFarS=f['farS'], inStand=f['stand'], inTile=f['tile'], inVisA=f['visA'], inVisB=f['visB'], inOpen=f['open']); rest = {**mo, 'n': 0}
        s.set_ = [[spy.float4(*map(float, L[i:i + 4])) for i in range(0, 28, 4)] for L in s.lampdata(s.t)] if k.get('LAMPSET') else None
        s.go(e, K('csZero'), (1,), args=f['args'])
        if first:
            r, c, m = first; ty = math.tan(c[4] / 2); v4 = lambda v, q=0.: [*map(float, v), float(q)]; s.go(e, K('csMAgain'), z, mo, oldK=r['K'], oldV=r['V'], oldS=r['Sh'][0], oldRef=r['ref'], outRef=f['ref'], was=v4(c[0]), wrx=v4(c[1], ty * s.w / s.h), wry=v4(c[2], ty), wrz=v4(c[3]), wasMoment=m, outV=f['V'], outS2=f['Sh'][0], args=f['args'], own=f['own'], **keys)
            s.go(e, K('csOwnArgs'), (1,), args=f['args']); s.go(e, K('csMOwnAll', ROWS=64, NEAREST=0), T(48), mo, tlas=s.tlas, pat=pat, args=f['args'], owns=f['own'], outV=f['V'], outS2=f['Sh'][0], **keys); return
        s.go(e, K('csMFirst'), z, mo, tlas=s.tlas, pat=pat, outActive=f['active'], outStake=f['stake'], outTotal=f['total'], outSeen=f['seen'], outSeen2=f['seen2'], outPure=f['pure'], outStand=f['stand'], outW=f['W'], **keys); bn = ((s.w + 3) // 4, (s.h + 3) // 4);
        s.go(e, K('csMNeed'), (tn[0] * 64, tn[1]), mo, inSeen=f['seen'], inStake=f['stake'], tileActive=f['active'], outTile=f['tile'], outOpen=f['open'], outFaint=f['faint'], outBig=f['big'], inTotal=f['total']); s.go(e, K('csMBlock'), bn, mo, inPure=f['pure'], inStand=f['stand'], tileActive=f['active'], inFaint=f['faint'], outFar=f['far'], outFarS=f['farS'], **keys, outVisA=f['visA'], outVisB=f['visB']); s.go(e, K('csMNear'), tn, mo, inTile=f['tile'], args=f['args'], list=f['list'])
        s.go(e, K('csMRest', TILEDM=1), T(0), rest, tlas=s.tlas, pat=pat, inSeen=f['seen'], inPure=f['pure'], outSeen2=f['seen2'], outPick=f['pick'], outW=f['W'], tiles=f['list'], **keys, **tl)
        s.go(e, K('csMWide'), bn, mo, inSeen=f['seen2'], outSeen=f['wide'], inStand=f['stand'], inW=f['W'], outW=f['W3'], **keys)
        s.go(e, K('csMKnow', TILEDM=1), T(0), rest, outRough=f['rough'], outRef=f['ref'], outEdge=f['edge'], outLit=f['lit'], outLitS=f['litS'], args=f['args'], own=f['own'], inSeen2=f['wide'], inPick=f['pick'], outV=f['V'], outS2=f['Sh'][0], tiles=f['list'], **keys, **tl); s.go(e, K('csMPlain', TILEDM=1), T(16), {**mo, 'n': cap}, tileActive=f['active'], inSeen2=f['wide'], outRough=f['rough'], outRef=f['ref'], outEdge=f['edge'], outLit=f['lit'], outLitS=f['litS'], args=f['args'], own=f['own'], outV=f['V'], outS2=f['Sh'][0], tiles=f['list'], **keys, **tl)
        s.go(e, K('csMZero'), (1,), args=f['args']); s.go(e, K('csEdges'), tn, mo, inW=f['W3'], args=f['args'], list=f['list'])
        s.go(e, K('csMAlone', TILEDM=1), T(0), rest, inRef=f['ref'], inEdge=f['edge'], inV=f['V'], inW=f['W3'], tiles=f['list'], args=f['args'], own=f['own'], **keys, **tl); s.go(e, K('csOwnArgs'), (1,), args=f['args']); s.go(e, K('csMOwn', NEAREST=0, ROWS=k.get('ownrows', 64)), T(48), mo, tileActive=f['active'], ioRef=f['ref'], inEdge=f['edge'], inLit=f['lit'], inLitS=f['litS'], tlas=s.tlas, pat=pat, args=f['args'], owns=f['own'], inSeen2=f['wide'], outV=f['V'], outS2=f['Sh'][0], **keys, **tl)
        s.tellkeys = dict(inSeen2=f['wide'], inRef=f['ref'], inV=f['V'], inS=f['Sh'][0], **keys, **tl)
        for p in (0, 1): s.go(e, K('csMGather', TILEDM=1), T(16 - 16 * p), {**mo, 'pass': p, 'n': cap * (1 - p)}, inV=f['V' if p == 0 else 'V2'], inS=f['Sh'][p], inW=f['W3'], inRough=f['rough'], inRef=f['ref'], outV=f['V2' if p == 0 else 'V'], outS2=f['Sh'][1 - p], tiles=f['list'], **keys)
    def old(s, e, k, add=True):
        """Today's way: every lamp that is on asked at every pixel it reaches, three at a time."""
        W = Way('Z', 'rays', share=4, wide=1, fast=1, n=k['old']); s.prepare(W); s.deal(W, k) if k.get('deal') else None; all_ = s.fr['lamps']; s.nl, nl = 3, s.nl; f = s.f; data = s.lampdata(s.t); data = data[data[:, 27] > 0]
        if add: e.clear_texture_float(s.acc, clear_value=spy.float4(0))
        for j in range(0, len(data), 3):
            q = np.concatenate([data[j:j + 3], np.zeros((3, 28), np.float32)])[:3]; q[len(data[j:j + 3]):, 3] = 1; q[len(data[j:j + 3]):, 10] = 0; s.fr['lamps'] = s.d.create_buffer(usage=U.shader_resource, struct_size=112, data=q.copy()); s.fast(e, W)
            if add: s.go(e, s.kernel('many', 'csMAdd'), (s.w, s.h), dict(moment=s.vm, n=0), inV=f['V'], acc=s.acc, tK=f['K'], tS=f['S'])
            s.fr['lamps'] = all_
        s.nl = nl
        if add: s.mmean(e)
    def mmean(s, e): s.go(e, s.kernel('many', 'csMMean'), (s.w, s.h), tAcc=s.acc, outV=s.f['X'], outS2=s.f['Sh'][0], tK=s.f['K'])
    def exactm(s, spp=2048, per=32, first=0):
        s.clear(s.acc); k = s.kernel('many', 'csMExact', NEAREST=1)
        for i in range(spp // per): e = s.d.create_command_encoder(); s.go(e, k, (s.w, s.h), dict(spp=per, moment=s.vm, **{'pass': i + first}), acc=s.acc, tlas=s.tlas, tK=s.f['K'], tS=s.f['S']); s.submit(e)
        s.f.setdefault('X', s.tex(FM.rgba16_float, 4)); e = s.d.create_command_encoder(); s.mmean(e); s.submit(e); s.d.wait()
    def shadem(s, e, out, V, flags=0): s.go(e, s.kernel('many', 'csMShade'), (s.w, s.h), dict(flags=flags, moment=s.vm), inV=V, inS=s.f['Sh'][0], tAmb=s.amb, outPic=out, tK=s.f['K'], tS=s.f['S'], inTile=s.f['tile'], inRef=s.f['ref'])
    def draw(s, k, out, spp=2048):
        """One way's picture, added to `out`."""
        s.f.setdefault('X', s.tex(FM.rgba16_float, 4))
        if k.get('exact') is not None: s.exactm(spp, first=k['exact']); e = s.d.create_command_encoder(); s.shadem(e, out, s.f['X'], 2)
        elif 'old' in k: e = s.d.create_command_encoder(); s.old(e, k); s.shadem(e, out, s.f['X'], 2)
        elif 'none' in k: e = s.d.create_command_encoder(); s.shadem(e, out, s.f['X'], 6)
        else: e = s.d.create_command_encoder(); s.many(e, k); s.shadem(e, out, s.f['V'], k.get('flags', 0))
        s.submit(e); s.d.wait_for_idle()


def compare(S, cur, ref, prev=None, prevref=None, was=None, oldP=None, out=None):
    c = was or S.camnow; ty = math.tan(c[4] / 2); v4 = lambda v, q=0.: [*map(float, v), float(q)]; e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csCompare'), (S.w, S.h), curC=cur, curR=ref, prevC=prev or cur, prevR=prevref or ref, prevP=oldP or S.tP, lin=S.lin, was=v4(c[0]), wrx=v4(c[1], ty * S.w / S.h), wry=v4(c[2], ty), wrz=v4(c[3]), outA=out, tP=S.tP, tC=S.tC); S.submit(e); S.d.wait_for_idle(); return out.to_numpy()


def kinds(S, N):
    """By pixel: the lamps in dispute in its tile, and how its first surface got its light: 0 shared, 1 no edge there, 2 rays of its own, 3 the same since it could not tell which lamps have an edge, 4 the same since no block about it lies as it does."""
    c = N(S.f['tile'].to_numpy()[..., 2:]).repeat(8, 0).repeat(8, 1)[:S.h, :S.w]; g = S.f['args'].to_numpy().view(np.uint32)[8]; o = S.f['own'].to_numpy().view(np.uint32).reshape(-1, 2)[:g]; o = o[(o[:, 1] & 3) == 0, 0]
    e = S.f['edge'].to_numpy(); e = (e[0] if e.ndim == 3 else e).reshape(S.h, S.w) >> 24 & 7; z = np.where(e == 0, 1, 0); y, x = o >> 16, o & 0xffff; z[y, x] = np.where(e[y, x] == 6, 4, np.where(e[y, x] == 7, 3, 2)); return c, z


if __name__ == '__main__':
    a = sys.argv; ways = [way(x) for x in a[3].split(',')]; ms = 'ms' in a[4:]; tag = a[1]
    for w, h in ((1920, 1080), (3840, 2160)) if ms else ((1920, 1080),):
        S = Many(a[1], w, h); print(a[1], 'triangles still', S.S.n[0] + S.S.n[1], 'moving', S.S.n[2], 'groups', len(S.S.groups), 'lamps', S.nl, flush=True)
        for t in map(float, a[2].split(',')):
            S.open(t); X = S.f; D = S.lampdata(t); print(f'{h} t {t:g}: lamps on', int((D[:, 27] > 0).sum()), 'faded at, metres', np.round(np.sort(D[:, 18]), 1)[::max(1, len(D) // 6)], flush=True)
            if ms:
                print('  structure %.3f/%.3f' % clock(S, {'s': lambda e: S.rays(e)}, 20)['s'] if S.S.n[2] else '')
                names = []; q = S.d.create_query_pool(spy.QueryType.timestamp, 1024); go, ker, last = S.go, S.kernel, ['']
                def kernel(f, n, **D): last[0] = n; return ker(f, n, **D)
                def tgo(e, *x, **v): e.write_timestamp(q, len(names)); names.append(last[0]); go(e, *x, **v)
                S.shadem_ = lambda k: (S.f['X'] if 'X' in S.f else S.f['V'])
                for k in ways:
                    T = []; tmp = S.tex(FM.rgba32_float)
                    for i in range(40):
                        S.go, S.kernel = tgo, kernel; names.clear(); e = S.d.create_command_encoder(); S.old(e, k, False) if 'old' in k else S.many(e, k) if 'none' not in k else None; S.shadem(e, tmp, S.f['V'], 6 if 'none' in k else 2 if 'old' in k else 0); e.write_timestamp(q, len(names)); S.submit(e); S.go, S.kernel = go, ker; S.d.wait_for_idle(); T.append(np.diff(np.array(q.get_timestamp_results(0, len(names) + 1))) * 1e3)
                    T = np.sort(np.stack(T), 0)[4]; by = {}
                    for n_, x in zip(names, T): by[n_] = by.get(n_, 0) + x
                    g = S.f['args'].to_numpy().view(np.uint32); print(f'  {h} {k["name"]:16} light {T[:-1].sum():.3f} shading {T[-1]:.3f} |', '  '.join(f'{n_[2:]} {x:.3f}' for n_, x in by.items() if x > .004), f'| own {g[9] / (w * h):.4f} a pixel, tiles {g[0] / (((w + 7) // 8) * ((h + 7) // 8)):.2f}', flush=True)
                continue
            S.ambient(256); names = ['exact', 'again'] + [k['name'] for k in ways]; tex = {n: S.tex(FM.rgba32_float) for n in names}; fin = {n: S.tex(FM.rgba16_float) for n in names}; S.clear(*tex.values())
            kept = {n: f'{ROOT}/try/{tag}-{t:g}-{n}' + ''.join(f'-{q}{os.environ[q]}' for q in ('EPS', 'EV', 'ONLY', 'START') if q in os.environ) + '.npy' for n in names[:2]}; keep = all(map(os.path.exists, kept.values())) and 'fresh' not in a
            if not keep: S.draw(dict(exact=0), tex['exact'], 4096); S.draw(dict(exact=5000), tex['again'], 4096)
            cmp_ = S.tex(FM.rgba32_float)
            for k in ways: S.draw(k, tex[k['name']]); T = S.f['tile'].to_numpy() if 'old' not in k and 'none' not in k else None; N = (lambda T: np.unpackbits(np.ascontiguousarray(T).view(np.uint8), axis=-1).sum(-1)) if T is not None else None; S.many_n = kinds(S, N) if T is not None and 'by' in a else S.__dict__.get('many_n'); k['said'] = '' if T is None else 'lamps a tile: in dispute %.1f (most %d, in %.2f of the tiles), others %.1f; own %.4f a pixel' % (N(T[..., 2:]).mean(), N(T[..., 2:]).max(), (N(T[..., 2:]) > 0).mean(), N(T[..., :2]).mean(), S.f['args'].to_numpy().view(np.uint32)[9] / (w * h))
            e = S.d.create_command_encoder(); [S.go(e, S.kernel('picture', 'csEncode'), (w, h), tA=tex[n], outA=fin[n]) for n in names]; S.submit(e); S.d.wait_for_idle()
            for n in names[:2]:  # the pictures by many rays are kept from run to run (`fresh`: draw them again)
                if keep: fin[n] = S.d.create_texture(width=w, height=h, format=FM.rgba16_float, usage=TU.shader_resource, data=np.ascontiguousarray(np.load(kept[n])))
                else: np.save(kept[n], fin[n].to_numpy())
            for n in names:
                save(f'{ROOT}/try/{tag}-{t:g}-{n.replace(":", "_")}.png', fin[n].to_numpy()[..., :3])
                if n != 'exact': d = compare(S, fin[n], fin['exact'], out=cmp_)[..., 0] * 100; print(f'  {n:24} error {d.mean():.3f}  99th {np.quantile(d, .99):.2f}  99.9th {np.quantile(d, .999):.2f}', *[k['said'] for k in ways if k['name'] == n], flush=True)
                if n != 'exact' and 'by' in a and S.__dict__.get('many_n') is not None:
                    A, B = (np.clip(np.nan_to_num(fin[q].to_numpy()[..., :3]), 0, 1) * 255 for q in (n, 'exact')); off = np.abs(A - B).max(-1) > 10; c, z = S.many_n; tell = lambda M: f'{d[M].mean():.3f} ({M.mean():.3f}; off {off[M].sum()})' if M.any() else '-'
                    print(f'      error, pixels off by more than 10 codes: {off.sum()} | by lamps in dispute', '  '.join(f'{lo}-{hi}: {tell((c >= lo) & (c <= hi))}' for lo, hi in ((0, 0), (1, 1), (2, 2), (3, 4), (5, 6), (7, 9), (10, 64))), '| by kind', '  '.join(f'{x}: {tell(z == q)}' for q, x in enumerate(('shared', 'plain', 'own', 'own in doubt', 'own, lonely'))), flush=True)
