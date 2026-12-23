"""timing.py SCENE WAYS [TIME]: the GPU's own times of every part of a way, at 1080p and 4K. Best and middle of many, the parts apart."""
import json, subprocess
from study import *


def clock(S, parts, n=48, held=64):
    """Each part n times, timed by itself, submitted without waiting so that the clocks stay up."""
    out = {}; q = S.d.create_query_pool(spy.QueryType.timestamp, 2 * n)
    for name, f in parts.items():
        for i in range(n): e = S.d.create_command_encoder(); e.write_timestamp(q, 2 * i); f(e); e.write_timestamp(q, 2 * i + 1); S.submit(e); S.framekeep_ = getattr(S, 'framekeep_', [])[-held:] + [getattr(S, 'framekeep', None)]; S.d.wait_for_idle() if held < 8 else 0
        S.d.wait_for_idle(); t = np.array(q.get_timestamp_results(0, 2 * n)); t = np.sort((t[1::2] - t[0::2]) * 1e3); out[name] = (float(t[0]), float(np.median(t)))
    return out


if __name__ == '__main__':
    a = sys.argv; rows = []; t = float(a[3]) if len(a) > 3 else 1.; names = (open(f'{HERE}/ways.txt').read().strip() if os.path.exists(f'{HERE}/ways.txt') else a[2]).split(','); tok = open('/proc/sys/kernel/random/boot_id').read().strip()
    for w, h in ((1920, 1080), (3840, 2160)):
        S = Study(a[1], w, h); S.frame(t); S.vm = 0; e = S.d.create_command_encoder(); S.view(e); S.rays(e); S.submit(e); S.d.wait_for_idle(); base = dict(S.fr); c = S.tC.to_numpy(); 
        if h == 1080: print(a[1], 'surfaces a pixel', c.mean().round(3), 'pixels with more than one', (c > 1).mean().round(3), 'still structure MiB', round(S.stillAS / 2**20, 1), 'load', os.getloadavg()[0], flush=True)
        common = {'surfaces only': lambda e: S.go(e, S.kernel('shadow', 'csNothing'), (w, h), outV=S.v[0], **S.surf)}
        common['keys'] = lambda e: S.go(e, S.kernel('shadow', 'csKeys'), (w, h), dict(moment=0), outK=S.tK, tP=S.tP, tG=S.tG, tC=S.tC)
        if S.S.n[2]: common['structure of what moves, 1 moment'] = lambda e: S.rays(e, True, 1); common['8 moments'] = lambda e: S.rays(e, True, 8)
        if S.ndeform: common['8 moments, what bends at 2'] = lambda e: S.rays(e, True, 8, 2); e = S.d.create_command_encoder(); S.rays(e, True, 8, 2, True); S.submit(e); S.d.wait_for_idle(); common['the same, refitted'] = lambda e: S.rays(e, True, 8, 2, True); common['one moment, refitted'] = lambda e: S.rays(e, True, 1, 1, True)
        r = clock(S, common); [rows.append(dict(scene=a[1], size=h, way='-', part=k, best=v[0], mid=v[1])) for k, v in r.items()]; print(h, '  '.join(f'{k} {v[0]:.3f}/{v[1]:.3f}' for k, v in r.items()), flush=True)
        e = S.d.create_command_encoder(); S.rays(e); S.submit(e); S.d.wait_for_idle()
        for n in names:
            W = WAYS[n]; S.prepare(W); parts = dict(W.parts) if h == 1080 else {}
            if W.kind == 'points': S.setmoments(W.own)
            e = S.d.create_command_encoder(); [p(e) for p in W.parts.values()]; S.submit(e); S.d.wait_for_idle(); own = S.v[1] if W.k.get('share') else S.v[0]; parts['pixels'] = lambda e: S.ask(e, W, own); r = clock(S, parts); S.fr = dict(base)
            for k, v in r.items(): rows.append(dict(scene=a[1], size=h, way=n, part=k, best=v[0], mid=v[1]))
            if W.k.get('more'): v = [S.v[1].to_numpy(layer=q)[..., 3] > 1.5 for q in range(4)]; print('   pixels that ask for themselves', round(float(np.any(v, 0).mean()) * 100, 2), '%, surfaces', round(float(np.sum(v) / np.size(v[0])) * 100, 2), '% of pixels')
            print(h, f'{n:8}', '  '.join(f'{k} {v[0]:.3f}/{v[1]:.3f}' for k, v in r.items()), flush=True)
        del S
    p = f'{ROOT}/times.jsonl'; f = open(p, 'a'); [f.write(json.dumps({**r, 'token': tok, 'load': os.getloadavg()[0], 'tag': os.environ.get('TAG', '')}) + '\n') for r in rows]
