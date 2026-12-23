"""keysplit.py SCENE TIME WAY: the passes of a frame's sky from key views, each by itself (GPU's times, best/middle), at 1080p and 4K."""
from keyviews import *

if __name__ == '__main__':
    a = sys.argv; W = WAYS[a[3]]; t = float(a[2]); n = 32
    for w, h in ((1920, 1080), (3840, 2160)):
        S = Study(a[1], w, h); Q = KeySky(S, W); Q.make(t); S.frame(t); S.vm = 0; S.f = Q.live; e = S.d.create_command_encoder(); S.view(e); S.rays(e, parted=True); S.pack(e); S.submit(e); S.d.wait_for_idle(); q = S.d.create_query_pool(spy.QueryType.timestamp, 64); go = S.go; names = []; mark = [0]
        def timed(e, pipe, size, P={}, **v):
            if mark[0] == 0: e.write_timestamp(q, 0)
            go(e, pipe, size, P, **v); mark[0] += 1; e.write_timestamp(q, mark[0])
        T = []
        for i in range(n):
            mark[0] = 0; e = S.d.create_command_encoder(); S.go = timed; k = S.kernel; names.clear(); S.kernel = lambda f, m, **D: (names.append(m), k(f, m, **D))[1]; [p(e) for p in Q.parts().values()]; S.kernel = k; S.go = go; S.submit(e); S.d.wait_for_idle(); T.append(np.diff(q.get_timestamp_results(0, mark[0] + 1)) * 1e3)
        T = np.sort(np.array(T), 0); print(a[1], h, '  '.join(f'{x[2:]} {u:.3f}/{v:.3f}' for x, u, v in zip(names, T[0], T[n // 2])), f'| {T[0].sum():.2f}/{T[n // 2].sum():.2f}', flush=True); del S, Q
