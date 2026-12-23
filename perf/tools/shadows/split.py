"""split.py SCENE TIMES [WAYS]: where the error left by shared rays sits: with every neighbour there, with some missing, and where the pixel asked for itself."""
import os
os.environ['TELL'] = '1'
from study import *

if __name__ == '__main__':
    a = sys.argv; S = Study(a[1]); ts = [float(x) for x in a[2].split(',')]; names = a[3].split(',') if len(a) > 3 else ['M4']; cmp_ = S.tex(FM.rgba32_float); z = [0., 0., 0., 0.]
    for n in names:
        D, C = [], []
        for t in ts:
            r = S.picture(t, [WAYS[n]]); [save(f'{ROOT}/try/{a[1][:2]}-{t:g}-{k}.png', x) for k, x in r.items()]; e = S.d.create_command_encoder(); S.go(e, S.kernel('picture', 'csCompare'), (S.w, S.h), curC=S.fin[n], curR=S.fin['exact'], prevC=S.fin[n], prevR=S.fin['exact'], prevP=S.tP, lin=S.lin, was=z, wrx=z, wry=z, wrz=z, outA=cmp_, tP=S.tP, tC=S.tC); S.submit(e); S.d.wait_for_idle()
            D.append(cmp_.to_numpy()[..., 0] * 100); v = np.stack([(S.f['V'] if WAYS[n].k.get('fast') else S.v[1]).to_numpy(layer=k) for k in range(4)]); v = v[..., 3] if v.ndim == 4 else (np.ascontiguousarray(v).view(np.uint32).reshape(4, S.h, S.w) >> 30 > 0) * 2.; c = S.tC.to_numpy(); C.append(np.where(c == 0, 9, np.where((v > 1.5).any(0), 2, np.where(v[0] > .95, 9, v[0] / .9))))
            save(f'{ROOT}/try/{a[1][:2]}-{t:g}-{n}-err.png', np.repeat((D[-1] / 20)[..., None], 3, 2)); save(f'{ROOT}/try/{a[1][:2]}-{t:g}-{n}-class.png', np.stack([C[-1] == 2, (C[-1] < .99), (C[-1] >= .99) & (C[-1] <= 1.01)], 2) * 1.)
        D, C = np.stack(D), np.stack(C); tot = D.sum(); print(a[1], n, f'error over the picture: mean {D.mean():.3f}; asked by time', [round(float((c == 2).mean() * 100), 2) for c in C])
        for nm, m in (('no edge near', C == 9), ('all neighbours', (C >= .99) & (C <= 1.01)), ('.75 to .99', (C >= .75) & (C < .99)), ('.5 to .75', C < .75), ('asked itself', C == 2)):
            if m.any(): d = D[m]; print(f'  {nm:15} {m.mean() * 100:6.2f} % of pixels  mean {d.mean():.3f}  90% {np.quantile(d, .9):.2f}  99% {np.quantile(d, .99):.2f}  99.9% {np.quantile(d, .999):.2f}  share of the error {d.sum() / tot * 100:.0f} %', flush=True)
