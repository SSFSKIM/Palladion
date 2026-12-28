"""The deciding table: decide.py OUT FRAME… ; the records from $TOLD, a real base of 64 looks from a third run in $LOOKS (NAME-s3-128: samples come in twos of one look)"""
from wide import *
out, frames = sys.argv[1], sys.argv[2:]
os.makedirs(out, exist_ok=True)
OPT = dict(k=float(os.environ.get('K', 2)), k1=float(os.environ.get('K1', 1)), k2=float(os.environ.get('K2', 2)))


def whole(b, t, h, both=None, mode=''):
    P, v = parts(t), chance(t)
    V, E = share(b, *P[0][:2], v[0], 1, k=OPT['k'], npow=32), share(b, *P[1][:2], v[1], 0, k=OPT['k'], npow=8, ptol=8.)
    W = np.maximum(b.width, 1e-2)
    if both is None and mode == 'first':
        return picture(b, V, E, share(b, *P[2][:2], v[2], 0, k=2., rough=2., npow=np.clip(.4 / W ** 2, 4, 1000), ptol=3.))
    g2 = Second(t, b)
    S2 = second(t, g2, OPT['k2'])
    if both is not None:                                         # what is behind known as well, by free looks that go on through the mirror
        return picture(b, V, E, None, mirrored_by(both, S2))
    return picture(b, V, E, mirrored_ratio(t, h, b, g2, k1=OPT['k1'], S2=S2)[0])


for f in frames:
    s0 = time.time()
    refs = [there(f, k) for k in ('r9-4096', 'r10-4096') if os.path.exists(f'{ROOT}{f}-{k}.told')]
    pics = [raw(r) for r in refs]
    truth = np.mean(pics, 0)
    noise = tiles((pics[0] - pics[1]) ** 2) / 4 if len(pics) == 2 else np.zeros_like(tiles(truth))
    np.save(f'{out}/{f}-noise.npy', noise.astype(np.float32)), np.save(f'{out}/{f}-ref.pic.npy', truth.astype(np.float16))
    both = Mean(*refs)
    known, M = Base(both), {}
    seeds = [s for s in ('s1', 's2') if os.path.exists(f'{ROOT}{f}-{s}-64.told')]
    ns = [n for n in (16, 32, 64) if os.path.exists(f'{ROOT}{f}-s1-{n}.told') and (os.path.exists(f'{ROOT}{f}-s1-{n // 2}.told') or n > 16)]
    L = f"{os.environ.get('LOOKS', '')}/{f}-s3-128.told"
    looks = Base(Told(L)) if os.path.exists(L) else None
    runs = [(s, n) for s in seeds for n in ns] + ([('s12', 128)] if len(seeds) == 2 else [])   # both seeds' 64 as one of 128: what 64 paths leave beyond chance shows there
    ns += [128] if len(seeds) == 2 else []
    for s, n in runs:
        if True:
            t = there(f, f'{s}-{n}') if n < 128 else Mean(there(f, 's1-64'), there(f, 's2-64'))
            h = there(f, 's1-64') if n == 128 else there(f, f'{s}-{n // 2}') if os.path.exists(f'{ROOT}{f}-{s}-{n // 2}.told') else None
            p = {'raw': raw(t), 'own': whole(Base(t), t, h), 'first': whole(known, t, h, mode='first'), 'known': whole(known, t, h), 'known2': whole(known, t, h, both)}
            if looks is not None:
                p['looks'] = whole(looks, t, h)
            for k, a in p.items():
                m = tiles((a - truth) ** 2).astype(np.float32)
                np.save(f'{out}/{f}-{s}-{n}-{k}.npy', m), np.save(f'{out}/{f}-{s}-{n}-{k}.pic.npy', a.astype(np.float16))
                M.setdefault(k, {}).setdefault(n, []).append(m)
            np.save(f'{out}/{f}-{s}-{n}-between.npy', tiles((p['own'] - p['known']) ** 2).astype(np.float32))
    print(f"{f}   noise of the reference {np.sqrt(noise.mean()):.2f}   ({time.time() - s0:.0f} s)")
    for k, a in M.items():
        a = {n: np.mean(m, 0) for n, m in a.items()}
        words = []
        for n in a:
            b = np.sqrt(np.maximum(a[n] - noise, 0))
            words.append(f'{n}: {np.quantile(b, .999):5.2f} {np.quantile(b, .99):5.2f} {np.quantile(b, .9):5.2f} {np.sqrt((b * b).mean()):5.2f}')
        q = need(a, noise)
        print(f'  {k:7s} codes (1 in 1000, 1 in 100, 1 in 10, whole) at ' + ' | '.join(words) + f' | paths for 3 codes {q.mean():6.1f} (half of the blocks {np.median(q):5.1f}, 1 in 10 {np.quantile(q, .9):6.1f})', flush=True)
