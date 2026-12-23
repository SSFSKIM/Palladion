"""closeup.py SCENE TIME x,y,w,h,k WAYS: a cut, enlarged k times, of every way, exact first, three to a row, named."""
from study import *
from PIL import Image
from beside import bar

if __name__ == '__main__':
    a = sys.argv; S = Study(a[1]); x, y, w, h, k = map(int, a[3].split(',')); ws = [WAYS[n] for n in a[4].split(',')]; r = S.picture(float(a[2]), ws); P = []
    for n in ['exact'] + [W.name for W in ws]:
        d = r[n] - r['exact']; c = lambda q: np.abs(q).mean() * 255; P.append(np.concatenate([bar(w * k, n, f'{c(d):.3f} whole, {c(d[y:y + h, x:x + w]):.2f} here', 48), np.clip(r[n][y:y + h, x:x + w] * 255 + .5, 0, 255).astype(np.uint8).repeat(k, 0).repeat(k, 1)]))
    while len(P) % 3: P.append(np.zeros_like(P[0]))
    Image.fromarray(np.concatenate([np.concatenate(P[i:i + 3], 1) for i in range(0, len(P), 3)])).save(f'{ROOT}/try/close-{a[1][:2]}.png')
