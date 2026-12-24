"""codes.py EXACT.png PICTURE.png ...: how far pictures are from the exact one in 8-bit codes, where it is dark (4 to 30) and where it is bright: blotches (what is left of the difference after a 5 x 5 mean), as RMS and in the worst 64 x 64 pixels, and pixels off by more than 10."""
import sys, numpy as np
from PIL import Image
rd = lambda n: np.asarray(Image.open(n).convert('RGB')).astype(np.float64)
def box(a, r): c = np.pad(a, ((r + 1, r), (r + 1, r), (0, 0)), 'edge').cumsum(0).cumsum(1); k = 2 * r + 1; return (c[k:, k:] - c[:-k, k:] - c[k:, :-k] + c[:-k, :-k]) / k**2
x = rd(sys.argv[1]); y = x @ [.2126, .7152, .0722]
for n in sys.argv[2:]:
    d = rd(n) - x; b = (box(d, 2)**2).mean(2); out = []
    for name, M in (('dark', (y >= 4) & (y < 30)), ('bright', y >= 30)):
        h, w = (q // 64 * 64 for q in y.shape); T = lambda a: a[:h, :w].reshape(h // 64, 64, w // 64, 64).sum((1, 3)); c = T(M.astype(float)); worst = np.sqrt(np.where(c > 400, T(b * M) / np.maximum(c, 1), 0)); out.append(f'{name} ({M.mean():.2f}) blotches {np.sqrt(b[M].mean()):.2f}, 99th of the tiles {np.quantile(worst[c > 400], .99):.2f}, worst {worst.max():.2f}')
    print(n.split('/')[-1], ' | '.join(out), '| off by more than 10:', int((np.abs(d).max(2) > 10).sum()))
