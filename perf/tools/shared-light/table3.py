"""The table's last column: the ordinary records' paths over a base of 64 real looks of a run of its own (looks/told/looks/NAME-s3-128, where samples come in twos of one look)"""
from wide import *
out, frames = sys.argv[1], sys.argv[2:]
os.makedirs(out, exist_ok=True)


def whole(b, t):
    P, v = parts(t), chance(t)
    W = np.maximum(b.width, 1e-2)
    return picture(b, share(b, *P[0][:2], v[0], 1, k=2., npow=32), share(b, *P[1][:2], v[1], 0, k=2., npow=8, ptol=8.), share(b, *P[2][:2], v[2], 0, k=2., rough=2., npow=np.clip(.4 / W ** 2, 4, 1000), ptol=3.))


for f in frames:
    refs = [there(f, 'ref-4096'), there(f, 's10-4096')]
    pics = [raw(r) for r in refs]
    truth, noise = (pics[0] + pics[1]) / 2, tiles((pics[0] - pics[1]) ** 2) / 4
    np.save(f'{out}/{f}-noise.npy', noise.astype(np.float32)), np.save(f'{out}/{f}-ref.pic.npy', truth.astype(np.float16))
    looks, M = Base(Told(f'../looks/told/looks/{f}-s3-128.told')), {}
    print(f'{f}   noise of the reference {np.sqrt(noise.mean()):.2f}')
    for n in (16, 32, 64):
        t = there(f, f's1-{n}')
        p = {'looks': whole(looks, t)}
        for k, a in p.items():
            M.setdefault(k, {})[n] = tiles((a - truth) ** 2).astype(np.float32)
            np.save(f'{out}/{f}-s1-{n}-{k}.npy', M[k][n]), np.save(f'{out}/{f}-s1-{n}-{k}.pic.npy', a.astype(np.float16))
    for k, a in M.items():
        w = []
        for n in a:
            b = np.sqrt(np.maximum(a[n] - noise, 0))
            w.append(f'{n}: {np.quantile(b, .999):5.2f} {np.quantile(b, .99):5.2f} {np.quantile(b, .9):5.2f} {np.sqrt((b * b).mean()):5.2f}')
        q = need(a, noise)
        print(f'  {k:6s} codes (1 in 1000, 1 in 100, 1 in 10, whole) at ' + ' | '.join(w) + f' | paths for 3 codes {q.mean():6.1f} (half of the blocks {np.median(q):5.1f}, 1 in 10 {np.quantile(q, .9):6.1f})', flush=True)
