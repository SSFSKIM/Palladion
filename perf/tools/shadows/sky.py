"""sky.py SCENE TIME WAYS [1 to time]: the light of the sky and the fill, by rays, by maps of many directions, or from the picture's depth, beside 4,096 rays. Pictures and errors; the lamps' shadows are exact in all."""
from study import *

if __name__ == '__main__':
    a = sys.argv; t = float(a[2]); big = bool(os.environ.get('BIG')); S = Study(a[1], *((3840, 2160) if big else (1920, 1080))); S.frame(t); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e); S.submit(e); S.d.wait_for_idle(); S.exact(1024, out=S.v[0]); vis = S.tex(FM.rgba16_float, 4); amb = S.tex(FM.rgba16_float, 4); acc, fin = S.tex(FM.rgba32_float), S.tex(FM.rgba16_float)
    cp = lambda e, d, s_: [e.copy_texture(d, q, 0, [0, 0, 0], s_, q, 0, [0, 0, 0]) for q in range(4)]
    def ten(x):
        x = x.to_numpy(layer=0); q = np.ascontiguousarray(x).view(np.uint32).reshape(S.h, S.w) if x.dtype == np.uint8 else None; return x[..., :2].astype(np.float32) if q is None else np.stack([q & 1023, q >> 10 & 1023], 2) / 1023.
    def shot(name, src, only=None):
        """only: 0 takes the sky's part alone from the way, 1 the fill's alone, the other part exact"""
        S.clear(acc); e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csShade'), (S.w, S.h), dict(moment=0), tVis=vis, tAmb=src, outA=acc, tP=S.tP, tG=S.tG, tN=S.tN, tC=S.tC); S.go(e, S.kernel('picture', 'csEncode'), (S.w, S.h), tA=acc, outA=fin); S.submit(e); S.d.wait_for_idle(); x = fin.to_numpy()[..., :3].astype(np.float32); save(f'{ROOT}/try/{a[1][:2]}{'-4k' if big else ''}-{t:g}-{name}.png', x); return x, ten(src)
    e = S.d.create_command_encoder(); cp(e, vis, S.v[0]); S.submit(e); S.ambient(4096); e = S.d.create_command_encoder(); cp(e, amb, S.amb); S.submit(e); R, RA = shot('sky-exact', amb); m = S.tC.to_numpy() > 0; print(a[1], t, 'sky seen, mean', RA[..., 0][m].mean().round(3), 'fill', RA[..., 1][m].mean().round(3)); save(f'{ROOT}/try/{a[1][:2]}{'-4k' if big else ''}-{t:g}-sky-exact-part.png', np.dstack([RA[..., 0]] * 3))
    def lab(x):
        c = np.where(x <= .04045, x / 12.92, ((x + .055) / 1.055)**2.4); l = np.cbrt(np.maximum(c @ np.array([[.4122214708, .2119034982, .0883024619], [.5363325363, .6806995451, .2817188376], [.0514459929, .1073969566, .6299787005]]), 0)); return l @ np.array([[.2104542553, 1.9779984951, .0259040371], [.7936177850, -2.4285922050, .7827717662], [-.0040720468, .4505937099, -.8086757660]])
    R0 = lab(R); part = S.tex(FM.rgba32_float, 4); amb0 = np.stack([amb.to_numpy(layer=q) for q in range(4)]).astype(np.float32)
    for n in a[3].split(','):
        W = WAYS[n]; parts, out = S.sky(W); 
        for p in parts.values(): e = S.d.create_command_encoder(); p(e); S.submit(e); S.d.wait_for_idle()
        x, A = shot('sky-' + n, out)
        if W.kind not in ('skyfast', 'skycoarse'):  # each part of the light by itself, the other exact
            full = np.stack([out.to_numpy(layer=q) for q in range(4)]).astype(np.float32); two = []
            for c in (0, 1):
                m2 = amb0.copy(); m2[..., c] = full[..., c]; [part.copy_from_numpy(m2[q], layer=q) for q in range(4)]; two.append(shot(f'sky-{n}-{"sky" if c == 0 else "fill"}', part)[0])
        else: two = []
        L = lambda y: (lambda q: f'{q.mean():.3f} {np.quantile(q[::2], .99):.2f} {np.quantile(q[::2], .999):.2f}')(np.sqrt(((lab(y) - R0)**2).sum(2)) * 100); two = ' OKLab x 100 mean 99th 99.9th: ' + L(x) + (f' the sky alone {L(two[0])} the fill alone {L(two[1])}' if two else ''); d = np.abs(x - R); g = np.abs(A - RA)[m]; save(f'{ROOT}/try/{a[1][:2]}{'-4k' if big else ''}-{t:g}-sky-{n}-part.png', np.dstack([A[..., 0]] * 3)); line = f'  {n:8} picture {d.mean() * 255:.3f} codes, 99% {np.quantile(d.max(2), .99) * 255:.1f}, 99.9% {np.quantile(d.max(2), .999) * 255:.1f} | sky {g[:, 0].mean() * 100:.2f} % 99% {np.quantile(g[:, 0], .99) * 100:.1f} | fill {g[:, 1].mean() * 100:.2f} % 99% {np.quantile(g[:, 1], .99) * 100:.1f}' + two
        if W.kind == 'skycoarse': line += ' | alone: coarse %.1f %%, fine %.1f %%' % tuple(int(x['args'].to_numpy().view(np.uint32)[9]) / (S.w * S.h) * c for x, c in zip(W.rooms, (100 * W.k['coarse']**2, 100)))
        if len(a) > 4:
            from timing import clock
            line += ' | ms ' + '  '.join(f'{k} {v[0]:.2f}/{v[1]:.2f}' for k, v in clock(S, parts, 32).items())
        print(line, flush=True)
