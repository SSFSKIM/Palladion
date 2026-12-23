"""sky.py SCENE TIME WAYS [1 to time]: the light of the sky and the fill, by rays, by maps of many directions, or from the picture's depth, beside 4,096 rays. Pictures and errors; the lamps' shadows are exact in all."""
from study import *

if __name__ == '__main__':
    a = sys.argv; t = float(a[2]); S = Study(a[1]); S.frame(t); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e); S.submit(e); S.d.wait_for_idle(); S.exact(1024, out=S.v[0]); vis = S.tex(FM.rgba16_float, 4); amb = S.tex(FM.rgba16_float, 4); acc, fin = S.tex(FM.rgba32_float), S.tex(FM.rgba16_float)
    cp = lambda e, d, s_: [e.copy_texture(d, q, 0, [0, 0, 0], s_, q, 0, [0, 0, 0]) for q in range(4)]
    def shot(name, src, only=None):
        """only: 0 takes the sky's part alone from the way, 1 the fill's alone, the other part exact"""
        e = S.d.create_command_encoder(); cp(e, S.amb, src); S.submit(e); S.clear(acc); e = S.d.create_command_encoder(); S.shade(e, vis, acc); S.go(e, S.kernel('picture', 'csEncode'), (S.w, S.h), tA=acc, outA=fin); S.submit(e); S.d.wait_for_idle(); x = fin.to_numpy()[..., :3].astype(np.float32); save(f'{ROOT}/try/{a[1][:2]}-{t:g}-{name}.png', x); return x, S.amb.to_numpy(layer=0)[..., :2].astype(np.float32)
    e = S.d.create_command_encoder(); cp(e, vis, S.v[0]); S.submit(e); S.ambient(4096); e = S.d.create_command_encoder(); cp(e, amb, S.amb); S.submit(e); R, RA = shot('sky-exact', amb); m = S.tC.to_numpy() > 0; print(a[1], t, 'sky seen, mean', RA[..., 0][m].mean().round(3), 'fill', RA[..., 1][m].mean().round(3)); save(f'{ROOT}/try/{a[1][:2]}-{t:g}-sky-exact-part.png', np.dstack([RA[..., 0]] * 3))
    for n in a[3].split(','):
        W = WAYS[n]; parts, out = S.sky(W); 
        for p in parts.values(): e = S.d.create_command_encoder(); p(e); S.submit(e); S.d.wait_for_idle()
        x, A = shot('sky-' + n, out); d = np.abs(x - R); g = np.abs(A - RA)[m]; save(f'{ROOT}/try/{a[1][:2]}-{t:g}-sky-{n}-part.png', np.dstack([A[..., 0]] * 3)); line = f'  {n:8} picture {d.mean() * 255:.3f} codes, 99% {np.quantile(d.max(2), .99) * 255:.1f}, 99.9% {np.quantile(d.max(2), .999) * 255:.1f} | sky {g[:, 0].mean() * 100:.2f} % 99% {np.quantile(g[:, 0], .99) * 100:.1f} | fill {g[:, 1].mean() * 100:.2f} % 99% {np.quantile(g[:, 1], .99) * 100:.1f}'
        if len(a) > 4:
            from timing import clock
            line += ' | ms ' + '  '.join(f'{k} {v[0]:.2f}/{v[1]:.2f}' for k, v in clock(S, parts, 32).items())
        print(line, flush=True)
