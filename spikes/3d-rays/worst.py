"""worst.py FRAME W H NAME,NAME [N] [--png X,Y,W,H,ZOOM]: the tiles that need both views where the first picture is farthest
from the truth, how much of the error lies in the worst tenth, and pictures side by side (truth last)."""
import sys, numpy as np
from PIL import Image
from look import load, kinds, rms, crop, ROOT
a = sys.argv[1:]
box = a.pop(a.index('--png') + 1) if '--png' in a else ''
a = [x for x in a if x != '--png']
f, w, h, names = a[0], int(a[1]), int(a[2]), a[3].split(',')
t, k = load(f, 'truth', w, h), kinds(f, w, h)
pics = {n: load(f, n, w, h) for n in names}
H, W = h // 16, w // 16
both = (k == 2)[8::16, 8::16][:H, :W]
per = {n: ((p - t) ** 2).mean(-1)[:H * 16].reshape(H, 16, W, 16).mean((1, 3)) for n, p in pics.items()}
if both.any() and len(a) > 4:
    e = np.where(both, per[names[0]], 0)
    order = np.argsort(-e.ravel())[:int(a[4])]
    s = np.sort(e[both])[::-1]
    print(f, names[0], 'share of the squared error in the worst tenth of the tiles', round(float(s[:max(1, len(s) // 10)].sum() / s.sum()), 2))
    for i in order: print('  tile px', i % W * 16, i // W * 16, *(f'{n} {per[n].ravel()[i] ** .5:.1f}' for n in names))
if box:
    c = list(map(int, box.split(',')))
    gap = np.full((c[3] * c[4], 6, 3), 255, np.uint8)
    row = []
    for p in list(pics.values()) + [t]: row += [crop(p, c), gap]
    Image.fromarray(np.concatenate(row[:-1], 1)).save(f'{ROOT}/out/side.png')
