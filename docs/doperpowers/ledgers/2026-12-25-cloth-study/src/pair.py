"""One pair of edges, small step by small step, through the frame in which it slips."""
import sys, numpy as np, mesh; sys.stdout.reconfigure(line_buffering=True)
sys.argv = ['x', 'l4/sleeve', 'sleeve', '.0055', '1.80', '0']; exec(open('from_saved.py').read())
c = R.c; go = c.go; inv = {b: a for a, b in R.k.items()}; e = np.array([3069, 3070, 2941, 2942]); n = np.empty(R.n, int); n[R.numbers] = np.arange(R.n); q = n[e]; print('solver numbers', q, 'tiles', q // 64, 'gap mm', R.gap * 1e3); near = R.b['near'].get(); print('neighbours', [bool((near[a] == b).any()) for a, b in ((q[0] // 64, q[2] // 64), (q[2] // 64, q[0] // 64))]); row = [0]
def closest(a, b, c_, d):
    u, v, r = b - a, d - c_, a - c_; A, E, f, g, B = u @ u, v @ v, v @ r, u @ r, u @ v; s = np.clip((B * f - g * E) / max(A * E - B * B, 1e-20), 0, 1); t = (B * s + f) / E
    if t < 0: t = 0; s = np.clip(-g / A, 0, 1)
    elif t > 1: t = 1; s = np.clip((B - g) / A, 0, 1)
    return s, t
def slow():
    todo = c.list; c.list = []; flip = R.flip; seen = None
    for z in todo:
        c.list = [z]; go(); k = inv[int(z['pipe'][0])]; f = int(z['push'][0, 8]) & 1
        if k == 'boxes': bx = R.b['boxes'].get(); 
        if k == 'pairs': m = R.b['pairs'].get(int(R.b['count'].get()[0])); a, b = sorted((q[0] // 64, q[2] // 64)); tiles = bool(((m[:, 0] == a) & (m[:, 1] == b)).any()); cone = (bx[a, 15], bx[b, 15], bx[a, 12:15] @ bx[b, 12:15])
        if k == 'find': h = R.b['hits'].get(int(R.b['count'].get()[7])) & 0x7fffffff; Q = set(q.tolist()); got = [tuple(x) for x in h if set(x.tolist()) <= Q]; pf = int(sum(1 for x in h if len(set(x.tolist()) & Q) >= 3))
        if k == 'touch' and int(z['push'][0, 12]) % 12 == 0:
            S = R.b['S1' if f else 'S0'].get(R.n); X = R.b['X'].get(R.n); x = (X[q].astype(float) + S[q, :3]); s, t = closest(*x); d = x[0] * (1 - s) + x[1] * s - x[2] * (1 - t) - x[3] * t; nn = np.cross(x[1] - x[0], x[3] - x[2]); sin = np.linalg.norm(nn) / np.linalg.norm(x[1] - x[0]) / np.linalg.norm(x[3] - x[2]); F_ = R.b['F'].get(R.n)[q]
            print(f'{row[0]:3d} tiles met {tiles} cones {cone[0]:.2f} {cone[1]:.2f} axes {cone[2]:.2f} pair listed {bool(got)} faces {pf}; apart {d @ nn / np.linalg.norm(nn) * 1e3:6.3f} mm at {s:.2f} {t:.2f}, sine {sin:.2f}, push/gap {np.abs(F_[:, :3]).max(1) * 2e-8} pairs {F_[:, 3]}'); row[0] += 1
            if row[0] > 40: sys.stdout.flush(); import os; os._exit(0)
    return 0.
c.go = slow; R.step()
