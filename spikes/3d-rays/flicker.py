"""flicker.py FRAME NEXT NAME...: how much an arm's error changes from one frame to the next, against the exact pictures of
both: what the eye sees flicker where the motion does not explain it. OKLab x 100, mean / worst hundredth / share over 1.2;
and the largest change of the mean of a tile of 90, which is seen from about 0.4 on (perf/c11/stretch.py's step)."""
import sys, numpy as np
from look import load, kinds, oklab, worst
a, b, names = sys.argv[1], sys.argv[2], sys.argv[3:]
W, H = 1920, 1080
truth = [oklab(load(f, 'truth', W, H)) for f in (a, b)]
both = (kinds(a, W, H) == 2) | (kinds(b, W, H) == 2)
print(f'{a} to {b}: tiles that need both views in either {100 * both.mean():.1f}%')
print('               in them:   mean  worst 1%   over 1.2      whole frame:  mean  worst 1%  over 1.2   a tile (at)')
for n in names:
    try: e = [oklab(load(f, n, W, H)) - t for f, t in zip((a, b), truth)]
    except FileNotFoundError: continue
    d = np.sqrt(((e[1] - e[0]) ** 2).sum(-1))
    tiles = [(float(np.sqrt(((e[1] - e[0])[y - 45:y + 45, x - 45:x + 45].mean((0, 1)) ** 2).sum())), (int(x), int(y))) for y in range(45, H - 44, 45) for x in range(45, W - 44, 45)]
    x = d[both]
    print(f'  {n:14s} {x.mean():10.3f} {worst(x):8.2f} {100 * (x > 1.2).mean():9.2f}% {d.mean():22.3f} {worst(d):8.2f} {100 * (d > 1.2).mean():9.2f}% {max(tiles)[0]:8.2f} {max(tiles)[1]}')
