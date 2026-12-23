from study import *
S = Study('s1_classroom', mapsize=8192); W = [Way('hi32', 'points', n=32, plane=1, BIAS=.3, mips=1)]
for f in (1, 0):
    r = S.picture(0, W, spp=256, amb=64, flags=f); os.makedirs(f'{ROOT}/try', exist_ok=True)
    for n, x in r.items(): save(f'{ROOT}/try/pr{f}-{n}.png', x); print(n, np.abs(x - r['exact']).mean() * 255, np.abs(x - r['exact'])[470:600, 780:950].mean())
