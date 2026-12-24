"""lampfilm.py SCENE WAYS FIRST FRAMES [box=x,y,w,h ...]: a scene of many lamps moving, every way beside the picture by many rays. Error, and how much the error itself moves from a frame to the next, along still surfaces.
Films: every way whole, and cuts (exact and the ways side by side, enlarged)."""
import time
from many import *
from sequence import Film, label

if __name__ == '__main__':
    a = sys.argv; name = a[1]; ways = [way(x) for x in a[2].split(',')]; t0, n = float(a[3]), int(a[4]); boxes = [tuple(map(int, x[4:].split(','))) for x in a[5:] if x.startswith('box=')]; spp = int(os.environ.get('SPP', 1024)); tag = name.replace('@', '-') + os.environ.get('TAG', ''); os.makedirs(f'{ROOT}/film', exist_ok=True)
    S = Many(name); names = ['exact'] + (['again'] if os.environ.get('AGAIN') else []) + [k['name'] for k in ways]; F = {}; V = {}; rows = {q: [] for q in names[1:]}; tex = {q: S.tex(FM.rgba32_float) for q in names}; cur, old = ({q: S.tex(FM.rgba16_float) for q in names} for _ in range(2)); oldP = S.tex(FM.rgba32_float); cmp_ = S.tex(FM.rgba32_float); was = None; start = time.time()
    films = {q: Film(f'{ROOT}/film/{tag}-{q.replace(":", "_")}.mp4', 1920, 1080) for q in names if q != 'again'}; cuts = []
    for x, y, w, h in boxes: z = min(1920 // len(films) // w, 1040 // h); W = (w * z * len(films) + 1) // 2 * 2; H = h * z + 30; H += H % 2; cuts.append((x, y, w, h, z, W, H, Film(f'{ROOT}/film/{tag}-cut{len(cuts) + 1}.mp4', W, H)))
    tiles = {}
    for f in range(n):
        t = t0 + f / 60; S.open(t); S.ambient(128); S.clear(*tex.values()); S.draw(dict(exact=0), tex['exact'], spp)
        if 'again' in names: S.draw(dict(exact=9000), tex['again'], spp)
        for k in ways: S.draw(k, tex[k['name']])
        e = S.d.create_command_encoder(); [S.go(e, S.kernel('picture', 'csEncode'), (S.w, S.h), tA=tex[q], outA=cur[q]) for q in names]; S.submit(e); S.d.wait_for_idle()
        codes = {q: np.clip(np.nan_to_num(cur[q].to_numpy()[..., :3].astype(np.float32)), 0, 1) * 255 for q in names}
        for q in names[1:]:
            d = compare(S, cur[q], cur['exact'], old[q], old['exact'], was, oldP, cmp_); r = [d[..., 0].mean() * 100, np.quantile(d[::2, ::2, 0], .99) * 100]
            if was is not None: m = d[..., 1][d[..., 2] > 0]; r += [m.mean() * 100, np.quantile(m[::4], .999) * 100, (m > .02).mean() * 100]
            e_ = codes[q] - codes['exact']; T = e_[:1072].reshape(67, 16, 120, 16, 3).mean((1, 3)); off = (np.abs(e_).max(-1) > 10).sum()
            if was is not None: b = np.abs(T - tiles[q]).max(-1); r += [b.max(), np.quantile(b, .99), off, int(b.argmax())]
            tiles[q] = T; rows[q].append(r)
        pics = {q: cur[q].to_numpy()[..., :3].astype(np.float32) for q in films}; [films[q].add(pics[q]) for q in films]
        for x, y, w, h, z, W, H, c in cuts: G = np.zeros((H, W, 3), np.float32); [G.__setitem__((slice(0, 30), slice(i * w * z, (i + 1) * w * z)), label(q, w * z)) or G.__setitem__((slice(30, 30 + h * z), slice(i * w * z, (i + 1) * w * z)), pics[q][y:y + h, x:x + w].repeat(z, 0).repeat(z, 1)) for i, q in enumerate(films)]; c.add(G)
        e = S.d.create_command_encoder(); e.copy_texture(oldP, 0, 0, [0, 0, 0], S.tP, 0, 0, [0, 0, 0]); S.submit(e); S.d.wait_for_idle(); cur, old = old, cur; was = S.camnow
        if f % 20 == 0: print(f, f'{time.time() - start:.0f} s', flush=True)
    [x.end() for x in films.values()]; [c[-1].end() for c in cuts]; json.dump(rows, default=float, fp=open(f'{ROOT}/film/{tag}.json', 'w')); print(f'{name} {n} frames from {t0:g}: error mean, 99th | how far it moves from frame to frame: mean, 99.9th, % of pixels by more than 2, worst frame of the 99.9th | the error of the mean of 16 x 16 pixels from frame to frame, codes: 99th, the largest of a frame, the largest of all | pixels off by more than 10 codes')
    for q in names[1:]: A = np.array(rows[q][1:]).mean(0); print(f'  {q:22} {A[0]:.3f} {A[1]:.2f} | {A[2]:.3f} {A[3]:.2f} {A[4]:.3f} {max(r[3] for r in rows[q][1:]):.1f} | {A[6]:.2f} {A[5]:.2f} {max(r[5] for r in rows[q][1:]):.2f} (tile {rows[q][1 + int(np.argmax([r[5] for r in rows[q][1:]]))][8]}) | {A[7]:.0f}', flush=True)
