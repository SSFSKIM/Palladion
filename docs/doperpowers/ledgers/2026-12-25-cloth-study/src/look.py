"""look.py scene spacing seconds [every] [key=value ...]: runs it, keeps the points, a sheet and a film."""
import sys, time, numpy as np
from sim import Run
from scenes import scene
from view import View, sheet, film
from through import count
name, s, T = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]); every = int(sys.argv[4]) if len(sys.argv) > 4 else 6; o = {k: eval(v) for k, v in (a.split('=') for a in sys.argv[5:])}; tag = o.pop('tag', name); size = o.pop('size', (640, 360)); clip = o.pop('clip', False); lead = o.pop('lead', 0.); shown = o.pop('shown', 0.); budget = o.pop('budget', 1e9); thru = o.pop('through', False)
P, F, X, r, v = scene(name, s, **o); r.setdefault('t0', -lead); lead = -r['t0']; R = Run(P, F, X, **r); B = r.get('bodies', []); V = View(R.c, F, P if len(P) == len(X) else P[r['pattern_of']], [(b[0], b[1]) for b in B], size=size, **v); pics = []; keep = []; fast = []; at = []; card = 0.; t0 = time.time(); n = round((T + lead) * R.fps)
for i in range(n):
    if time.time() - t0 > budget: print(f'stopped at {R.t:.2f} s of film by the clock', flush=True); break
    g = R.step(); card += g
    if R.t < shown - 1e-6: continue
    if clip or (i + 1) % every == 0:
        x, w = R.read(); q = V.frame(x, [b[2](R.t) for b in B]); pics.append(q); keep.append(x); fast.append(w); at.append(R.t)
        if (i + 1) % every == 0:
            e = R.T.E; L = np.linalg.norm(x[R.numbers[e[:, 0]]] - x[R.numbers[e[:, 1]]], axis=1) / R.rest; print(f't {R.t:.2f} card {g * 1e3:.0f} ms, speed {np.linalg.norm(w, axis=1).max():.2f} rms {(w**2).sum(1).mean()**.5:.3f}, stretch {np.percentile(L, 1):.3f} {np.percentile(L, 99):.3f} {L.max():.3f}, pairs {R.lastcount[1]} hits {R.lastcount[7]} most {R.lastcount[2]} of {R.maxHits}, frames done again {R.again}, shortest period {R.shortest * 1e3:.2f} ms' + (f', crossings {count(x.astype(float), F, [(b[2](R.t), b[1]) for b in B])}' if thru else ''), flush=True)
if R.c.longest:
    from card import held; print(held(R.c), flush=True)
print(f'{i + 1} frames: card {card:.1f} s, clock {time.time() - t0:.1f} s', flush=True)
k = max(1, len(pics) // 12); pics and sheet(f'../out/{tag}.jpg', pics[::k][:12] if clip else pics[-12:])
if clip: film(f'../out/{tag}.mp4', pics, R.fps)
np.savez(f'../out/{tag}.npz', x=np.array(keep, np.float32), v=np.array(fast, np.float32), F=F, P=P if len(P) == len(X) else P[r['pattern_of']], t=np.array(at))
