"""lampsplit.py SCENE TIME [WAY]: the passes of the lamps' light, each by itself (GPU's times, middle of 32), at 1080p and 4K, with the structure of what moves and how many surfaces ask for themselves."""
from study import *

if __name__ == '__main__':
    a = sys.argv; t = float(a[2]); W = WAYS[a[3] if len(a) > 3 else 'Z2']; n = 32
    for w, h in ((1920, 1080), (3840, 2160)):
        S = Study(a[1], w, h, glass=.8 if 'glass' in a[1] else 0.); S.frame(t); S.vm = 0; S.prepare(W); e = S.d.create_command_encoder(); S.view(e); S.rays(e); S.pack(e); S.submit(e); S.d.wait_for_idle(); q = S.d.create_query_pool(spy.QueryType.timestamp, 64); go = S.go; names = []; mark = [0]
        def timed(e, pipe, size, P={}, **v):
            if mark[0] == 0: e.write_timestamp(q, 0)
            go(e, pipe, size, P, **v); mark[0] += 1; e.write_timestamp(q, mark[0])
        T, B = [], []
        for i in range(n):
            mark[0] = 0; names.clear(); k = S.kernel; e = S.d.create_command_encoder(); S.go = timed; S.kernel = lambda f, m, **D: (names.append(m), k(f, m, **D))[1]; S.fast(e, W); S.kernel = k; S.go = go; S.submit(e); S.d.wait_for_idle(); T.append(np.diff(q.get_timestamp_results(0, mark[0] + 1)) * 1e3)
            if S.S.n[2]: e = S.d.create_command_encoder(); e.write_timestamp(q, 0); S.rays(e); e.write_timestamp(q, 1); S.submit(e); S.d.wait_for_idle(); B.append(np.diff(q.get_timestamp_results(0, 2))[0] * 1e3)
        T = np.median(T, 0); g = dict(first=0., rest=0., alone=0., own=0., filter=0., lists=0.); to = dict(csFirst='first', csRest='rest', csAlone='alone', csOwn='own', csGather='filter'); own = int(S.f['args'].to_numpy().view(np.uint32)[9]); c = S.tC.to_numpy()
        for m, x in zip(names, T): g[to.get(m, 'lists')] += x
        print(a[1], h, '  '.join(f'{k} {v:.2f}' for k, v in g.items()), f'| {T.sum():.2f} | structure {np.median(B) if B else 0:.2f} | own rays {own / (w * h) * 100:.2f} % of pixels, more than one surface {(c > 1).mean() * 100:.1f} %', flush=True); del S
