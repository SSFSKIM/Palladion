"""stack.py SCENE FRAMES WAYS x,y,length [down]: one line of pixels of every frame, the lines stacked with time going down, exact first: a thing that stands still on the floor draws a clean slant, a thing that crawls breaks it."""
from study import *
from PIL import Image
from beside import bar

if __name__ == '__main__':
    a = sys.argv; S = Study(a[1]); n = int(a[2]); ws = [WAYS[k] for k in a[3].split(',')]; x, y, l = map(int, a[4].split(',')); down = 'down' in a; z = 5; rows = {k: [] for k in ['exact'] + [W.name for W in ws]}; name = dict(exact='Exact', Z4='4 shared rays', Z2='2 shared rays')
    for f in range(n):
        for k, v in S.picture(f / 60, ws, spp=512, amb=64).items(): rows[k].append(v[y:y + l, x] if down else v[y, x:x + l])
    P = [np.concatenate([bar(l * z, name.get(k, k), f'{n} frames, time down', 48), np.clip(np.stack(v) * 255 + .5, 0, 255).astype(np.uint8).repeat(z, 0).repeat(z, 1)]) for k, v in rows.items()]; g = np.zeros((P[0].shape[0], 8, 3), np.uint8); Image.fromarray(np.concatenate([q for p in P for q in (p, g)][:-1], 1)).save(f'{ROOT}/try/stack-{a[1][:2]}{"-down" if down else ""}.png')
    E = np.stack(rows['exact'])
    for k in list(rows)[1:]: print(a[1], k, 'along the line: error mean', round(float(np.abs(np.stack(rows[k]) - E).mean() * 255), 2), 'codes; its change from frame to frame', round(float(np.abs(np.diff(np.stack(rows[k]) - E, axis=0)).mean() * 255), 2))
