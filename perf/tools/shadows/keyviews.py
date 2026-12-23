"""keyviews.py: the sky's light from key views. At fixed times the still part of the scene is drawn and its sky lit well; a frame takes its light from the one before it and the one after.
What moves takes light away near it, by rays of its own, and asks for its own light. What neither key view shows asks for itself.
Run: keyviews.py SCENE TIMES WAYS [ms]: the price of every part at 1080p and 4K, and the shares of the picture."""
from study import *


def keytimes(S, last, every):
    """The key views' frames up to one past `last`: where the camera starts and stops, and between them every so many frames, or, with every = 0, by the camera's path.
    What a frame finds in neither view grows with the way between them and is paid every frame; a key view is paid once in N: the sum is least where frames times metres is a constant."""
    c = [np.concatenate([np.asarray(x, float).ravel() for x in S.S.cam(f / 60)]) for f in range(last + 66)]; go = [np.abs(a - b).max() > 1e-9 for a, b in zip(c, c[1:])]; out = [0]
    for f in range(1, last + 65):
        k = out[-1]; e = every or 64
        if go[f] != go[f - 1] or (go[f] and f - k >= e): out.append(f); continue
        if every == 0 and go[f]:
            a, b = c[k], c[f + 1]; turn = math.degrees(math.acos(min(1, a[9:12] @ b[9:12])))
            if (f + 1 - k) * np.linalg.norm(a[:3] - b[:3]) > 9 or turn > 25: out.append(f)
    return out if go[-1] else out + [last + 65]


DIV = int(os.environ.get('KEYDIV', 1))  # a side of the key views: the picture's divided by this
class KeySky:
    def __init__(s, S, W, last=300):
        s.S, s.W, s.n = S, W, W.k['n']; s.size = S.w // DIV, S.h // DIV; s.times = keytimes(S, last, W.k['every']); s.kept = {}; s.free = []; s.pat, _ = S.sharepat(s.n * 16, s.n, False, True); s.pat4, _ = S.sharepat(64, 4, False, True); s.work = S.fastroom(*s.size); s.live = S.fastroom(); s.mov = {**S.fastroom(), 'K': s.live['K'], 'S': s.live['S']} if S.S.n[2] else None; s.made = 0
        V, G = S.S.V, S.S.G; B = np.zeros((len(S.S.groups), 8), np.float32)
        for g in range(1, len(B)):
            v = V[G == g]
            if len(v): lo, hi = v.min(0), v.max(0); B[g, :3] = (lo + hi) / 2; B[g, 4:7] = (hi - lo) / 2
            if S.S.kind == 2 and g == 1: B[g, 2], B[g, 6] = 0, .8
        s.boxes = S.d.create_buffer(usage=U.shader_resource, struct_size=32, data=B)
    def more(s, e, room, r, k): pass
    def light(s, e, room):
        """A key view's light: the still scene's alone."""
        S = s.S; old = S.f, S.tlasA; S.f, S.tlasA = room, S.tlasS; S.fast(e, s.key_, sky=True); S.f, S.tlasA = old
    TARGETS = ('w', 'h', 'ids', 'dep', 'tP', 'tG', 'tN', 'tC', 'amb', 'v', 'D', 'acc', 'surf', 'tK')
    def small(s, on):
        """The study's targets in the key views' size, or its own again."""
        S = s.S
        if DIV == 1: return
        if on:
            s.full = {k: getattr(S, k) for k in s.TARGETS}
            if not hasattr(s, 'less'): S.w, S.h = s.size; S.targets(); s.less = {k: getattr(S, k) for k in s.TARGETS}
            S.__dict__.update(s.less)
        else: S.__dict__.update(s.full)
    def make(s, t):
        """The key views about time t, made if they are not there. Before the frame itself is drawn: they use its targets."""
        S = s.S; f = t * 60; i = max(np.searchsorted(s.times, f + 1e-6, 'right') - 1, 0); s.pair = s.times[i], s.times[min(i + 1, len(s.times) - 1)]; s.w = (f - s.pair[0]) / max(s.pair[1] - s.pair[0], 1); s.key_ = Way('key', 'skyfast', n=s.n, keen=s.W.k.get('keen', 1.)); s.key_.pat = s.pat
        for k in [k for k in s.kept if k not in s.pair]: s.free.append(s.kept.pop(k))
        for k in s.pair:
            if k in s.kept: continue
            s.small(True); r = s.free.pop() if s.free else dict(K=S.tex(FM.rg32_uint, 4), A=S.tex(getattr(FM, os.environ.get('KEYFMT', 'rgb10a2_unorm')), 4)); S.frame(k / 60); S.vm = 0; S.f = room = {**s.work, 'K': r['K'], 'V': r['A']}; e = S.d.create_command_encoder(); S.view(e, 0, True); S.pack(e); S.rays(e, parted=True); S.submit(e); e = S.d.create_command_encoder(); s.light(e, room); s.more(e, room, r, k)
            S.submit(e); S.d.wait_for_idle(); c = S.camnow; ty = math.tan(c[4] / 2); v4 = lambda v, q=0.: [*map(float, v), float(q)]; r['cam'] = v4(c[0]) + v4(c[1], ty * S.w / S.h) + v4(c[2], ty) + v4(c[3]); s.kept[k] = r; s.made += 1; s.small(False)
        s.keys = S.d.create_buffer(usage=U.shader_resource, struct_size=64, data=np.array(s.kept[s.pair[0]]['cam'] + s.kept[s.pair[1]]['cam'], np.float32))
    def rest(s, e, room, D, tl):
        """The rays of the marked surfaces in the listed tiles, those that stand alone, and the filter."""
        S = s.S; f = room; tn = ((S.w + 7) // 8, (S.h + 7) // 8); cap = tn[0] * tn[1]; mo = dict(moment=S.vm); K = lambda n, **x: S.kernel('fast', n, **D, **x); T = lambda o: (f['args'], o); keys = dict(tK=f['K'], tS=f['S'], **({'boxes': s.boxes} if D.get('MOVE') else {}))
        S.go(e, K('csChosen', TILED=1), T(0), {**mo, 'n': 0}, pat=s.pat4, outV=f['V'], outW=f['W'], tiles=f['list'], **tl, **keys)
        S.go(e, K('csZero'), (1,), args=f['args']); S.go(e, K('csEdges'), tn, mo, inW=f['W'], args=f['args'], list=f['list']); S.go(e, K('csAlone', TILED=1), T(0), {**mo, 'n': 0}, inV=f['V'], inW=f['W'], tiles=f['list'], args=f['args'], own=f['own'], **keys); S.go(e, K('csOwnArgs'), (1,), args=f['args']); S.go(e, K('csOwn'), T(48), mo, pat=s.pat4, args=f['args'], owns=f['own'], outV=f['V'], **tl, **keys)
        S.go(e, K('csGather', TILED=1), T(16), {**mo, 'pass': 0, 'n': cap}, inV=f['V'], inW=f['W'], outV=f['V2'], tiles=f['list'], **keys); S.go(e, K('csGather', TILED=1), T(0), {**mo, 'pass': 1, 'n': 0}, inV=f['V2'], inW=f['W'], outV=f['V'], tiles=f['list'], **keys)
    F = [float(x) for x in os.environ.get('FADE', '.1,.3').split(',')]; D = dict(FG=8, SAMPLES=4, SKY=1, KEEN=1., LAMPS=2, LEAST=.8, OWN=16, CHOSEN=1, FADE0=F[0], FADE1=F[1], QUICK=int(os.environ.get('QUICK', 1)), KEYS=int(os.environ.get('KEYS', 1)))
    def movers(s, e):
        S = s.S; m = s.mov; D = {**s.D, 'MOVE': 1}; S.go(e, S.kernel('fast', 'csZero'), (1,), args=m['args']); S.go(e, S.kernel('fast', 'csNear', **D), (S.w, S.h), dict(moment=S.vm), tK=m['K'], tS=m['S'], boxes=s.boxes, outV=m['V'], outW=m['W'], args=m['args'], list=m['list']); s.count(e, 'moving', m); s.rest(e, m, D, dict(tlas=S.tlasM, tlasB=S.tlasA, tlasC=S.tlasS))
    def take(s, e):
        S = s.S; f = s.live; a, b = (s.kept[k] for k in s.pair); x = dict(moved=s.mov['V']) if s.mov else {}; S.go(e, S.kernel('fast', 'csZero'), (1,), args=f['args']); S.go(e, S.kernel('fast', 'csFromKeys', MOVED=int(bool(s.mov)), **{**s.D, **s.E}), (S.w, S.h), dict(moment=S.vm, a=[s.w, 0., 0., 0.], b=[*map(float, s.size), 0., 0.]), tK=f['K'], tS=f['S'], pointS=S.pt, linS=S.lin, keyK=[a['K'], b['K']], keyA=[a['A'], b['A']], keys=s.keys, outV=f['V'], outW=f['W'], args=f['args'], list=f['list'], **x, **s.also(a, b)); s.count(e, 'fresh', f)
    def fresh(s, e): s.rest(e, s.live, s.D, dict(tlas=s.S.tlasA))
    tiles = None; E = {}
    def also(s, a, b): return {}
    def count(s, e, name, room):
        if s.tiles is not None: e.copy_buffer(s.tiles[name], 0, room['args'], 0, 16)
    def parts(s): return {**({'what moves': s.movers} if s.mov else {}), 'from the key views': s.take, 'what they do not show': s.fresh}
    def frame(s, e):
        """The light of the frame whose surfaces are in the study's targets, in live['V']."""
        old = s.S.f if hasattr(s.S, 'f') else None; s.S.f = s.live; s.S.pack(e); [p(e) for p in s.parts().values()]; s.S.f = old


if __name__ == '__main__':
    from timing import clock
    a = sys.argv; W = WAYS[a[3]]
    for w, h in ((1920, 1080), (3840, 2160)):
        S = Study(a[1], w, h); Q = KeySky(S, W); Q.tiles = {k: S.d.create_buffer(size=16, struct_size=4, usage=U.copy_destination | U.shader_resource) for k in ('moving', 'fresh')}
        for t in map(float, a[2].split(',')):
            Q.make(t); S.frame(t); room = {**Q.work, 'K': Q.kept[Q.pair[1]]['K']}
            S.f = room; key = {'draw': lambda e: (S.view(e, 0, True), S.go(e, S.kernel('fast', 'csPack'), (S.w, S.h), dict(moment=0), outK=room['K'], outS=room['S'], **S.surf)), 'light': lambda e: Q.light(e, room)}
            S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e, parted=True); S.submit(e); e = S.d.create_command_encoder(); Q.frame(e); S.submit(e); S.d.wait_for_idle(); n = {k: int(v.to_numpy().view(np.uint32)[0]) / (w * h / 64) * 100 for k, v in Q.tiles.items()}; own = [int(x['args'].to_numpy().view(np.uint32)[9]) for x in (Q.mov, Q.live) if x]
            print(a[1], h, f't {t:g} keys at {Q.pair}, w {Q.w:.2f} | tiles near what moves {n["moving"] if Q.mov else 0:.1f} %, tiles with fresh light {n["fresh"]:.1f} %, own rays', own, flush=True)
            if len(a) > 4:
                Q.tiles, keep = None, Q.tiles; r = clock(S, Q.parts(), 40); S.d.wait_for_idle(); Q.small(True); S.frame(Q.pair[1] / 60); S.vm = 0; e = S.d.create_command_encoder(); S.f = room; S.view(e, 0, True); S.rays(e, parted=True); S.pack(e); S.submit(e); k = clock(S, key, 40); Q.small(False); Q.tiles = keep; print('   ms', '  '.join(f'{x} {v[0]:.3f}/{v[1]:.3f}' for x, v in r.items()), f'| together {sum(v[0] for v in r.values()):.2f}/{sum(v[1] for v in r.values()):.2f} | a key view:', '  '.join(f'{x} {v[0]:.2f}/{v[1]:.2f}' for x, v in k.items()), f'| its share of a frame, one in {Q.pair[1] - Q.pair[0]}: {sum(v[1] for v in k.values()) / (Q.pair[1] - Q.pair[0]):.2f} | a frame drawn alone: {sum(v[1] for v in r.values()) + 2 * sum(v[1] for v in k.values()):.1f}', flush=True)
        del S, Q
