"""manypair.py SCENE TIMES WAYS [ms]: a blurred frame of two views a quarter of a frame apart, by the ways of many.py: each view with its own light, or (+) the second taking the first one's."""
from many import *
from pair import setcam, at, MOM

if __name__ == '__main__':
    a = sys.argv; ways = [way(x) for x in a[3].split(',')]; ms = 'ms' in a[4:]; tag = a[1].replace('@', '-')
    for w, h in ((1920, 1080), (3840, 2160)) if ms else ((1920, 1080),):
        S = Many(a[1], w, h); rooms = [S.room(), S.room()]
        for t in map(float, a[2].split(',')):
            S.frame(t, 1 / 120); e = S.d.create_command_encoder(); S.rays(e); S.submit(e); cams = [S.S.cam(at(t, m)) for m in MOM]; names = ['exact', 'again'] + [k['name'] + q for k in ways for q in ('', '+')]; tex = {n: S.tex(FM.rgba32_float) for n in names}; S.clear(*tex.values())
            def go(v): setcam(S, at(t, MOM[v])); S.vm = MOM[v]; S.f = rooms[v]
            for v in (0, 1):
                go(v); e = S.d.create_command_encoder(); S.view(e, MOM[v]); S.pack(e); S.submit(e)
                if ms: continue
                S.ambient(256); S.draw(dict(exact=0), tex['exact'], 2048); S.draw(dict(exact=5000), tex['again'], 2048)
                for k in ways:
                    if v: S.draw(k, tex[k['name']]); go(0); e = S.d.create_command_encoder(); S.many(e, k); S.submit(e); go(1); e = S.d.create_command_encoder(); S.many(e, k, (rooms[0], cams[0], MOM[0])); S.shadem(e, tex[k['name'] + '+'], S.f['V']); S.submit(e); S.d.wait_for_idle(); k['said'] = f"the second view asks for {S.f['args'].to_numpy().view(np.uint32)[9] / (w * h) * 100:.2f} % of a pixel's surfaces"
                    else: [S.draw(k, tex[k['name'] + q]) for q in ('', '+')]
            if ms:
                tmp = S.tex(FM.rgba32_float)
                for k in ways:
                    def first(e): go(0); S.many(e, k)
                    def second(e): go(1); S.many(e, k, (rooms[0], cams[0], MOM[0]))
                    def shade(e): go(0); S.shadem(e, tmp, S.f['V'])
                    r = clock(S, {'first view': first, 'second from it': second, 'shading, a view': shade}, 40); print(f'{a[1]} {h} t {t:g} {k["name"]:20}', '  '.join(f'{q} {x[0]:.3f}/{x[1]:.3f}' for q, x in r.items()), f'| both views {r["first view"][0] + r["second from it"][0]:.2f}', flush=True)
                continue
            fin = {n: S.tex(FM.rgba16_float) for n in names}; e = S.d.create_command_encoder(); [S.go(e, S.kernel('picture', 'csEncode'), (w, h), tA=tex[n], outA=fin[n]) for n in names]; S.submit(e); S.d.wait_for_idle(); cmp_ = S.tex(FM.rgba32_float); print(a[1], 'two views at', t, flush=True)
            for n in names:
                save(f'{ROOT}/try/{tag}-{t:g}-pair-{n.replace(":", "_")}.png', fin[n].to_numpy()[..., :3])
                if n != 'exact': d = compare(S, fin[n], fin['exact'], out=cmp_)[..., 0] * 100; print(f'  {n:24} error {d.mean():.3f}  99th {np.quantile(d, .99):.2f}  99.9th {np.quantile(d, .999):.2f}', *[k['said'] for k in ways if k['name'] + '+' == n], flush=True)
