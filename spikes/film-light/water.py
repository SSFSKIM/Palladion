"""water.py OUT: a stage (stage.md) of clear solids: a tumbler of water with a metal rod in it, three drops, on a checked cloth before coloured boxes; a window to the left and a small warm lamp. Centimetres.
Where two clear things touch, the face between them is one surface with their indices' ratio (water in glass: 1.333 / 1.5), its normals out of the inner one."""
import os, sys
import numpy as np
F, M = 16, 8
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
pi = np.pi
# the cloth
g = np.linspace(-30, 30, 901); x, y = np.meshgrid(g, g, indexing="ij"); far = np.clip((np.hypot(x, y)-7)/8, 0, 1); z = far*(.25*np.sin(x*.55+.8*np.sin(y*.21))*np.sin(y*.33+1.1)+.08*np.sin(1.7*x+y))
z -= .02; dx, dy = np.gradient(z, g, g); j = np.arange(x.size).reshape(x.shape)
band = lambda u: np.where(np.floor(u/1.2).astype(int) % 2 == 0, 1., 0.); w = (band(x)+band(y))[..., None]/2; thread = .93+.07*np.sin(x*2*pi/.2)[..., None]*np.sin(y*2*pi/.2)[..., None]
colour = ((1-w)*np.array([.86, .84, .78])+w*np.array([.05, .13, .36]))*thread
body("cloth", np.stack([x, y, z], -1).reshape(-1, 3), np.stack([-dx, -dy, np.ones_like(z)], -1).reshape(-1, 3), np.stack([j[:-1, :-1], j[1:, :-1], j[1:, 1:], j[:-1, :-1], j[1:, 1:], j[:-1, 1:]], -1), colour.reshape(-1, 3), rough=.9)
body("table", *box((-90, -60, -4), (90, 60, -.6)), base=(.24, .13, .07), rough=.45)
body("wall", *box((-120, 60, -10), (120, 62, 90)), base=(.52, .47, .4), rough=1)
for k, (c, h) in enumerate(zip([(.55, .06, .05), (.7, .42, .08), (.08, .25, .16), (.75, .7, .6), (.07, .1, .3)], [17, 14.5, 18.5, 15.5, 16.5])): body(f"book{k}", *box((-9+3.7*k, 17, -.02), (-9+3.7*k+3.4, 28, h)), base=c, rough=.55)
# the tumbler: outside, over the rim, down to the water; then the face between glass and water; then the water's top
R = lambda h: 3.0+.6*h/11; wall, level, floor = .25, 7.6, 1.1; inner = lambda h: R(h)-wall
rim = arc((R(11)-wall/2, 11), wall/2, 0, pi)
glass = dict(clear=1, ior=1.5, rough=.02)
body("glass", *lathe([line((0, .02), (R(0)-.3, .02)), arc((R(0)-.3, .32), .3, -pi/2, 0), line((R(.32), .32), (R(11), 11)), rim, line((inner(11), 11), (inner(level), level))]), **glass)
body("glass-water", *lathe([line((0, floor), (inner(floor)-.4, floor)), arc((inner(floor)-.4, floor+.4), .4, -pi/2, 0), line((inner(floor+.4), floor+.4), (inner(level), level))]), clear=1, ior=1.333/1.5, rough=.02, absorbs=(.012, .004, .002))
body("water", *lathe([[(inner(level), level), (inner(level)-.02, level-.05), (inner(level)-.08, level-.1), (inner(level)-.2, level-.13), (inner(level)-.5, level-.14), (1.5, level-.14), (0, level-.14)]]), clear=1, ior=1.333, rough=.02, absorbs=(.012, .004, .002))
# a rod that leans in it
a, b = np.array([-2.0, .4, 1.5]), np.array([3.0, .4, 11.]); d = (b-a)/np.linalg.norm(b-a); L = 15.
u = np.cross(d, [0, 1, 0]); u /= np.linalg.norm(u); v = np.cross(d, u)
p, n, i = lathe([line((0, 0), (.18, 0), 4), line((.18, 0), (.18, L), 40), line((.18, L), (0, L), 4)], 64); turn = np.stack([u, v, d], 1); body("rod", p@turn.T+a, n@turn.T, i, base=(.95, .72, .5), metal=1, rough=.22)
for k, (cx, cy, r, h) in enumerate([(-5.6, -4.2, 1.1, .42), (-4.0, -6.2, .55, .3), (5.9, -3.4, .8, .36)]):
    S = (r*r+h*h)/(2*h); t = np.arcsin(r/S); p, n, i = lathe([np.stack([S*np.sin(np.linspace(t, 0, 40)), S*np.cos(np.linspace(t, 0, 40))-S+h+.02], 1), line((0, .02), (r, .02), 8)], 128); body(f"drop{k}", p+[cx, cy, 0], n, i, clear=1, ior=1.333, rough=.02)

out = sys.argv[1]; os.makedirs(out, exist_ok=True); put = lambda n, a: np.asarray(a).tofile(f"{out}/{n}.bin"); N = len(bodies)
put("vertices", np.concatenate([b[1] for b in bodies])), put("indices", np.concatenate([b[2].ravel() for b in bodies]))
fv = np.cumsum([0]+[len(b[1]) for b in bodies]); fi = np.cumsum([0]+[b[2].size for b in bodies])
put("shapes", np.array([(fv[k], len(bodies[k][1]), fi[k], len(bodies[k][2])) for k in range(N)], np.uint32)), put("bodies", np.array([(k, k, 3, 0) for k in range(N)], np.uint32))
put("wears", np.tile(np.arange(N, dtype=np.uint32), F*M)), put("poses", np.tile(np.eye(4, dtype=np.float32)[:3].ravel(), F*M*N)), put("materials", np.tile(np.stack([b[3] for b in bodies]), (F, 1)))
def lamp(at, to, wide, high, radiance):
    at = np.array(at, float); w = np.array(to, float)-at; w /= np.linalg.norm(w); x = np.cross(w, [0, 0, 1]); x /= np.linalg.norm(x); y = np.cross(x, w)
    return np.array([*at, 1, *(x*wide/2), wide*high, *(y*high/2), 2, *radiance, 0, *w, 0], np.float32)
put("lamps", np.tile(np.stack([lamp((-52, -12, 34), (0, 0, 6), 44, 52, (4.2, 4.6, 5.2)), lamp((34, 6, 46), (0, 0, 4), 5, 5, (120, 82, 46))]), (F*M, 1)))
sky = np.array([.16, .19, .24, 0, .16, .17, .19, 0, .05, .045, .04, 0, .1, .1, .1, 1, 0, 0, 0, 0, 0, 0, 0, 0], np.float32); put("skies", np.tile(sky, F*M))
cams = []
for f in range(F):
    for m in range(M):
        t = f+.5*(2*m+1)/(2*M); a = -.12+.011*t; e = np.array([33*np.sin(a), -33*np.cos(a), 15.5+.05*t]); w = np.array([0, 0, 5.2])-e; w /= np.linalg.norm(w); x = np.cross(w, [0, 0, 1]); x /= np.linalg.norm(x); dn = -np.cross(x, w); tall = .5
        cams.append([*e, 1, *w, .1, *(x*tall*16/9), 1., *(dn*tall), .7, 31.5, 0, 0, 0])
put("cameras", np.array(cams, np.float32))
with open(f"{out}/meta.txt", "w") as h:
    h.write(f"stage 1\nfirst 0\nframes {F}\nmoments {M}\nangle 180\nfps 24\nbodies {N}\nmaterials {N}\nlamps 2\nlook raw\naspect 1.77778\n"); [h.write(f"body {k} {b[0]}/{b[0]}\n") for k, b in enumerate(bodies)]
print(N, "bodies", fi[-1]//3, "triangles")
