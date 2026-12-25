"""A stage (stage.md) written from Python: bodies as triangles of our own, lamps, a camera; for water.py and bench.py. Centimetres, metres, whatever the scene says."""
import os
import numpy as np
F, M = 16, 8  # frames; moments of the shutter
pi = np.pi
VERTEX = np.dtype([("p", "<f4", 3), ("normal", "<u4"), ("color", "<u4"), ("uv", "<f4", 2), ("pad", "<f4")])
def octahedral(n):
    n = n/np.linalg.norm(n, axis=1, keepdims=True); n = n/np.abs(n).sum(1, keepdims=True); x, y, below = n[:, 0], n[:, 1], n[:, 2] < 0
    x, y = np.where(below, (1-np.abs(y))*np.where(x >= 0, 1, -1), x), np.where(below, (1-np.abs(x))*np.where(y >= 0, 1, -1), y)
    q = lambda v: np.rint(np.clip(v, -1, 1)*32767).astype(np.int32).astype(np.uint32) & 0xffff
    return q(x) | q(y) << 16
bodies = []
def body(name, p, n, i, colour=None, **m):
    p, n, i = np.asarray(p, float), np.asarray(n, float), np.asarray(i).reshape(-1, 3)
    g = np.cross(p[i[:, 1]]-p[i[:, 0]], p[i[:, 2]]-p[i[:, 0]]); keep = np.linalg.norm(g, axis=1) > 1e-12; i, g = i[keep], g[keep]
    turn = (g*n[i].sum(1)).sum(1) < 0; i[turn] = i[turn][:, ::-1]
    v = np.zeros(len(p), VERTEX); v["p"], v["normal"], v["color"] = p, octahedral(n), 0xffffffff
    if colour is not None: c = np.rint(1023*np.sqrt(np.clip(colour, 0, 1))).astype(np.uint32); v["color"] = c[:, 0] | c[:, 1] << 10 | c[:, 2] << 20
    r = np.zeros(32, np.float32); r[0:3], r[3], r[7], r[11], r[13], r[16:21] = m.get("base", (1, 1, 1)), m.get("metal", 0), m.get("rough", 1), 1, m.get("ior", 1.5), -1
    r[8:11], r[12] = m.get("absorbs", (0, 0, 0)), m.get("clear", 0)
    bodies.append((name, v, i.astype(np.uint32), r))
def lathe(parts, k=256):
    """parts: runs of (radius, height) smooth in themselves; the outer side lies to the right of the way."""
    P, N, I, o = [], [], [], 0
    a = np.arange(k+1)/k*2*np.pi
    for run in parts:
        run = np.asarray(run, float); t = np.gradient(run, axis=0); n = np.stack([t[:, 1], -t[:, 0]], 1); n /= np.linalg.norm(n, axis=1, keepdims=True)
        P.append(np.stack([run[:, None, 0]*np.cos(a), run[:, None, 0]*np.sin(a), np.broadcast_to(run[:, None, 1], (len(run), k+1))], -1).reshape(-1, 3))
        N.append(np.stack([n[:, None, 0]*np.cos(a), n[:, None, 0]*np.sin(a), np.broadcast_to(n[:, None, 1], (len(run), k+1))], -1).reshape(-1, 3))
        j = np.arange(len(run)*(k+1)).reshape(len(run), k+1)+o; I.append(np.stack([j[:-1, :-1], j[1:, :-1], j[1:, 1:], j[:-1, :-1], j[1:, 1:], j[:-1, 1:]], -1).reshape(-1, 3)); o += len(run)*(k+1)
    return np.concatenate(P), np.concatenate(N), np.concatenate(I)
def box(lo, hi):
    P, N, I = [], [], []
    for a in range(3):
        for s in (0, 1):
            c = np.array([[u, v] for u in (0, 1) for v in (0, 1)], float); q = np.empty((4, 3)); q[:, a] = s; q[:, (a+1) % 3], q[:, (a+2) % 3] = c[:, 0], c[:, 1]
            n = np.zeros(3); n[a] = 2*s-1; I += [[len(P)+0, len(P)+1, len(P)+3], [len(P)+0, len(P)+3, len(P)+2]]; P += list(np.asarray(lo)+q*(np.asarray(hi)-np.asarray(lo))); N += [n]*4
    return np.array(P), np.array(N), np.array(I)
line = lambda a, b, n=24: np.linspace(a, b, n)
arc = lambda c, r, a, b, n=16: np.stack([c[0]+r*np.cos(np.linspace(a, b, n)), c[1]+r*np.sin(np.linspace(a, b, n))], 1)
def lamp(at, to, wide, high, radiance):
    at = np.array(at, float); w = np.array(to, float)-at; w /= np.linalg.norm(w); x = np.cross(w, [0, 0, 1]); x /= np.linalg.norm(x); y = np.cross(x, w)
    return np.array([*at, 1, *(x*wide/2), wide*high, *(y*high/2), 2, *radiance, 0, *w, 0], np.float32)
def write(out, lamps, sky, camera, poses=None):
    """camera(t): eye, what it looks at, the picture's height at a distance of one, the lens's diameter, what is sharp, exposure; t in frames. poses(name, t): 3x4 of a body that moves, or None."""
    os.makedirs(out, exist_ok=True); put = lambda n, a: np.asarray(a).tofile(f"{out}/{n}.bin"); N = len(bodies); times = [f+.5*(2*m+1)/(2*M) for f in range(F) for m in range(M)]
    put("vertices", np.concatenate([b[1] for b in bodies])), put("indices", np.concatenate([b[2].ravel() for b in bodies]))
    fv = np.cumsum([0]+[len(b[1]) for b in bodies]); fi = np.cumsum([0]+[b[2].size for b in bodies])
    put("shapes", np.array([(fv[k], len(bodies[k][1]), fi[k], len(bodies[k][2])) for k in range(N)], np.uint32)), put("bodies", np.array([(k, k, 3, 0) for k in range(N)], np.uint32))
    still = np.eye(4, dtype=np.float32)[:3]; own = lambda b, t: still if poses is None or (q := poses(b[0], t)) is None else np.asarray(q, np.float32)
    put("wears", np.tile(np.arange(N, dtype=np.uint32), F*M)), put("poses", np.array([[own(b, t).ravel() for b in bodies] for t in times], np.float32)), put("materials", np.tile(np.stack([b[3] for b in bodies]), (F, 1)))
    put("lamps", np.tile(np.stack(lamps), (F*M, 1))), put("skies", np.tile(np.array(sky, np.float32), F*M)); cams = []
    for t in times:
        e, to, tall, lens, sharp, exposure = camera(t); e = np.array(e, float); w = np.array(to, float)-e; w /= np.linalg.norm(w); x = np.cross(w, [0, 0, 1]); x /= np.linalg.norm(x); dn = -np.cross(x, w)
        cams.append([*e, 1, *w, .1, *(x*tall*16/9), exposure, *(dn*tall), lens, sharp, 0, 0, 0])
    put("cameras", np.array(cams, np.float32))
    with open(f"{out}/meta.txt", "w") as h:
        h.write(f"stage 1\nfirst 0\nframes {F}\nmoments {M}\nangle 180\nfps 24\nbodies {N}\nmaterials {N}\nlamps {len(lamps)}\nlook raw\naspect 1.77778\n"); [h.write(f"body {k} {b[0]}\n") for k, b in enumerate(bodies)]
    print(N, "bodies", fi[-1]//3, "triangles")
