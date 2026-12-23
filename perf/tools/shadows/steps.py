"""steps.py SCENE WAYS [TIME]: the GPU's time of every dispatch of a way, by kernel, in order."""
from study import *

if __name__ == '__main__':
    a = sys.argv; t = float(a[3]) if len(a) > 3 else 1.
    for w, h in ((1920, 1080), (3840, 2160)):
        S = Study(a[1], w, h); S.frame(t); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e); S.submit(e); S.d.wait_for_idle(); q = S.d.create_query_pool(spy.QueryType.timestamp, 64); go, ker, last = S.go, S.kernel, ['']
        def kernel(f, n, **D): last[0] = n + str(D.get('SPLIT', '')); return ker(f, n, **D)
        S.kernel = kernel
        for n in a[2].split(','):
            W = WAYS[n]; from timing import clock; S.f = getattr(S, 'f', None) or S.fastroom(); print(h, 'keys from the triangles seen: %.3f/%.3f' % clock(S, {'k': lambda e: go(e, ker('fast', 'csKeys'), (w, h), dict(moment=0), ids=S.ids, outK=S.f['K'], outS=S.f['S'])})['k']) if n == a[2].split(',')[0] else 0; S.prepare(W) if W.kind != 'skyfast' else S.sky(W); T = []
            if W.k.get('fast') or W.kind == 'skyfast': e = S.d.create_command_encoder(); S.pack(e); S.submit(e)
            def tgo(e, *x, **v): e.write_timestamp(q, len(names)); names.append(last[0]); go(e, *x, **v)
            S.go = tgo
            for i in range(40):
                names = []; e = S.d.create_command_encoder(); S.fast(e, W, sky=W.kind == 'skyfast') if W.k.get('fast') or W.kind == 'skyfast' else S.ask(e, W, S.v[1] if W.k.get('share') else S.v[0]); e.write_timestamp(q, len(names)); S.submit(e); S.d.wait_for_idle(); T.append(np.diff(np.array(q.get_timestamp_results(0, len(names) + 1))) * 1e3)
            S.go = go; T = np.sort(np.stack(T), 0); g = (S.f['args'] if W.k.get('fast') or W.kind == 'skyfast' else S.targs).to_numpy().view(np.uint32); print(h, n, f'sum {T[4].sum():.3f} |', '  '.join(f'{k} {x:.3f}' for k, x in zip(names, T[4])), *([f'| own {g[9]}'] if len(g) > 9 else []), '| tiles', g[0], 'of', (w + 7) // 8 * ((h + 7) // 8), flush=True)
