# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "scipy", "pillow"]
# ///
"""solids.py NAME OUT [MOMENTS]: a stage (../film-light/stage.md) of clear solids: tumbler, whisky, gems, optics, specimen, pond. Centimetres (pond: metres).

A clear body is a closed surface with an index and what it absorbs; bodies overlap a little where they touch, and the smaller one counts inside both
(clear.cpp ranks them by the size of their box; material place 30 overrides it)."""
import os, sys
import numpy as np
from scipy.spatial import HalfspaceIntersection
F = 12; pi = np.pi
VERTEX = np.dtype([("p", "<f4", 3), ("normal", "<u4"), ("color", "<u4"), ("uv", "<f4", 2), ("pad", "<f4")])

def unit(v): v = np.asarray(v, float); return v/np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-30)
def octahedral(n):
    n = unit(n); n = np.where(np.abs(n).sum(1, keepdims=True) > .5, n, [[0, 0, 1.]]); n = n/np.abs(n).sum(1, keepdims=True); x, y, below = n[:, 0], n[:, 1], n[:, 2] < 0
    x, y = np.where(below, (1-np.abs(y))*np.where(x >= 0, 1, -1), x), np.where(below, (1-np.abs(x))*np.where(y >= 0, 1, -1), y)
    q = lambda v: np.rint(np.clip(v, -1, 1)*32767).astype(np.int32).astype(np.uint32) & 0xffff
    return q(x) | q(y) << 16
def packed(c): c = np.rint(1023*np.sqrt(np.clip(c, 0, 1))).astype(np.uint32); return c[:, 0] | c[:, 1] << 10 | c[:, 2] << 20

class Stage:
    def __init__(s, moments=8, fps=24): s.bodies, s.moments, s.fps, s.lamps_, s.shapes = [], moments, fps, [], []
    def times(s): return [f+.5*(2*m+1)/(2*s.moments) for f in range(F) for m in range(s.moments)]
    def shape(s, p, n, i, colour=None):
        p, n, i = np.asarray(p, float), np.asarray(n, float), np.asarray(i).reshape(-1, 3)
        g = np.cross(p[i[:, 1]]-p[i[:, 0]], p[i[:, 2]]-p[i[:, 0]]); keep = np.linalg.norm(g, axis=1) > 1e-14; i, g = i[keep], g[keep]
        turn = (g*n[i].sum(1)).sum(1) < 0; i[turn] = i[turn][:, ::-1]
        v = np.zeros(len(p), VERTEX); v["p"], v["normal"], v["color"] = p, octahedral(n), 0xffffffff if colour is None else packed(np.asarray(colour))
        s.shapes.append((v, i.astype(np.uint32))); return len(s.shapes)-1
    def body(s, name, mesh, colour=None, pose=None, **m):
        """mesh: (p, n, i), or a function of the time in frames that gives one. pose: a function of the time that gives [R | t]."""
        r = np.zeros(32, np.float32); r[0:3], r[3], r[7], r[11], r[13], r[16:21] = m.get("base", (1, 1, 1)), m.get("metal", 0), m.get("rough", 1), 1, m.get("ior", 1.5), -1
        r[4:7], r[8:11], r[12], r[30], r[31] = m.get("emits", (0, 0, 0)), m.get("absorbs", (0, 0, 0)), m.get("clear", 0), m.get("rank", 0), m.get("spread", 0); r[14:15].view(np.uint32)[0] = m.get("thin", 0)
        wears = [s.shape(*mesh(t)) for t in s.times()] if callable(mesh) else [s.shape(*mesh, colour)]*(F*s.moments)
        s.bodies.append((name, wears, r, pose or (lambda t: np.eye(4)[:3])))
    def lamp(s, at, to, wide, high, radiance, both=False):
        at = np.array(at, float); w = unit(np.array(to, float)-at); x = np.cross(w, [0, 0, 1]); x = unit(x) if np.linalg.norm(x) > 1e-6 else np.array([1., 0, 0]); y = np.cross(x, w)
        s.lamps_.append(np.array([*at, 1, *(x*wide/2), wide*high, *(y*high/2), 2+both, *radiance, 0, *w, 0], np.float32))
    def sun(s, towards, degrees, irradiance): s.lamps_.append(np.array([*unit(towards), 0, 0, 0, 0, np.radians(degrees), 0, 0, 0, 2, *irradiance, 0, 0, 0, 0, 0], np.float32))
    def write(s, out, camera, sky, look="film"):
        """camera: t -> (eye, to, tall, aperture, focus or None for the distance to `to`, exposure). sky: overhead, horizon, ground, background."""
        os.makedirs(out, exist_ok=True); put = lambda n, a: np.ascontiguousarray(a).tofile(f"{out}/{n}.bin"); N = len(s.bodies); T = s.times()
        put("vertices", np.concatenate([v for v, i in s.shapes])), put("indices", np.concatenate([i.ravel() for v, i in s.shapes]))
        fv = np.cumsum([0]+[len(v) for v, i in s.shapes]); fi = np.cumsum([0]+[i.size for v, i in s.shapes])
        put("shapes", np.array([(fv[k], len(v), fi[k], len(i)) for k, (v, i) in enumerate(s.shapes)], np.uint32)), put("bodies", np.array([(k, k, 3, 0) for k in range(N)], np.uint32))
        put("wears", np.array([[b[1][k] for b in s.bodies] for k in range(len(T))], np.uint32)); put("poses", np.array([[np.asarray(b[3](t), np.float32)[:3] for b in s.bodies] for t in T], np.float32)); put("materials", np.tile(np.stack([b[2] for b in s.bodies]), (F, 1)))
        put("lamps", np.tile(np.stack(s.lamps_), (len(T), 1))); put("skies", np.tile(np.array([*sky[0], 0, *sky[1], 0, *sky[2], 0, *sky[3], 1, 0, 0, 0, 0, 0, 0, 0, 0], np.float32), len(T)))
        cams = []
        for t in T:
            e, to, tall, aperture, focus, exposure = camera(t); e, to = np.array(e, float), np.array(to, float); w = unit(to-e); x = unit(np.cross(w, [0, 0, 1])); dn = -np.cross(x, w)
            cams.append([*e, 1, *w, .01, *(x*tall*16/9), exposure, *(dn*tall), aperture, focus or np.linalg.norm(to-e), 0, 0, 0])
        put("cameras", np.array(cams, np.float32))
        with open(f"{out}/meta.txt", "w") as h:
            h.write(f"stage 1\nfirst 0\nframes {F}\nmoments {s.moments}\nangle 180\nfps {s.fps}\nbodies {N}\nmaterials {N}\nlamps {len(s.lamps_)}\nlook {look}\naspect 1.77778\n"); [h.write(f"body {k} {b[0]}/{b[0]}\n") for k, b in enumerate(s.bodies)]
        print(out, N, "bodies", fi[-1]//3, "triangles")

# ---- meshes: (points, normals, triangles) ------------------------------------------------------------------------------------------------------------------------
line = lambda a, b, n=24: np.linspace(a, b, n)
arc = lambda c, r, a, b, n=16: np.stack([c[0]+r*np.cos(np.linspace(a, b, n)), c[1]+r*np.sin(np.linspace(a, b, n))], 1)
def joined(*m):
    o = np.cumsum([0]+[len(x[0]) for x in m]); return np.concatenate([x[0] for x in m]), np.concatenate([x[1] for x in m]), np.concatenate([np.asarray(x[2]).reshape(-1, 3)+k for x, k in zip(m, o)])
def moved(m, R=np.eye(3), t=(0, 0, 0), k=1.): return m[0]*k@np.asarray(R).T+np.asarray(t), m[1]@np.asarray(R).T, m[2]
def lathe(parts, k=256, waves=None):
    """parts: runs of (radius, height), each smooth in itself; the outer side lies to the right of the way. waves(angle, height): a factor of the radius."""
    out = []; a = np.arange(k+1)/k*2*pi
    for run in parts:
        run = np.asarray(run, float); f = 1. if waves is None else waves(a[None], run[:, 1:2]); r = run[:, None, 0]*f*np.ones(k+1)
        P = np.stack([r*np.cos(a), r*np.sin(a), np.broadcast_to(run[:, None, 1], r.shape)], -1); t = np.gradient(run, axis=0); n = unit(np.stack([t[:, 1], -t[:, 0]], 1))
        N = np.stack([n[:, None, 0]*np.cos(a), n[:, None, 0]*np.sin(a), np.broadcast_to(n[:, None, 1], r.shape)], -1)
        if waves is not None:
            Q = np.concatenate([P[:, -2:-1], P, P[:, 1:2]], 1); du = (Q[:, 2:]-Q[:, :-2]); dv = np.gradient(P, axis=0); M = np.cross(du, dv); ok = np.linalg.norm(M, axis=-1, keepdims=True) > 1e-12; M = np.where(ok, unit(M), N); N = M*np.where((M*N).sum(-1, keepdims=True) < 0, -1, 1)
        j = np.arange(len(run)*(k+1)).reshape(len(run), k+1); out.append((P.reshape(-1, 3), N.reshape(-1, 3), np.stack([j[:-1, :-1], j[1:, :-1], j[1:, 1:], j[:-1, :-1], j[1:, 1:], j[:-1, 1:]], -1).reshape(-1, 3)))
    return joined(*out)
def box(lo, hi):
    P, N, I = [], [], []
    for a in range(3):
        for s in (0, 1):
            c = np.array([[u, v] for u in (0, 1) for v in (0, 1)], float); q = np.empty((4, 3)); q[:, a] = s; q[:, (a+1) % 3], q[:, (a+2) % 3] = c[:, 0], c[:, 1]
            n = np.zeros(3); n[a] = 2*s-1; I += [[len(P)+0, len(P)+1, len(P)+3], [len(P)+0, len(P)+3, len(P)+2]]; P += list(np.asarray(lo)+q*(np.asarray(hi)-np.asarray(lo))); N += [n]*4
    return np.array(P), np.array(N), np.array(I)
def sheet(x, y, z, flip=False):
    """A surface over a grid (three arrays of the same two sides), smooth."""
    P = np.stack([x, y, z], -1); N = unit(np.cross(np.gradient(P, axis=0), np.gradient(P, axis=1)))*(-1 if flip else 1); j = np.arange(x.size).reshape(x.shape)
    return P.reshape(-1, 3), N.reshape(-1, 3), np.stack([j[:-1, :-1], j[1:, :-1], j[1:, 1:], j[:-1, :-1], j[1:, 1:], j[:-1, 1:]], -1).reshape(-1, 3)
def ball(r, at=(0, 0, 0), k=96, squash=(1, 1, 1), bumps=None):
    a, b = np.meshgrid(np.linspace(0, pi, k+1), np.linspace(0, 2*pi, 2*k+1), indexing="ij"); d = np.stack([np.sin(a)*np.cos(b), np.sin(a)*np.sin(b), np.cos(a)], -1).reshape(-1, 3); j = np.arange(a.size).reshape(a.shape)
    i = np.stack([j[:-1, :-1], j[1:, :-1], j[1:, 1:], j[:-1, :-1], j[1:, 1:], j[:-1, 1:]], -1).reshape(-1, 3); f = lambda d: d*np.array(squash)*r*(1 if bumps is None else (1+bumps(d))[:, None]); return f(d)+np.array(at), normals_of(f, d), i
def normals_of(f, d, e=1e-4):
    """Of a closed surface given by a function of the direction."""
    u = unit(np.cross(d, np.where(np.abs(d[:, 2:3]) < .9, [[0, 0, 1.]], [[1., 0, 0]]))); v = np.cross(d, u); n = unit(np.cross(f(unit(d+e*u))-f(unit(d-e*u)), f(unit(d+e*v))-f(unit(d-e*v)))); return n*np.where((n*d).sum(1, keepdims=True) < 0, -1, 1)
def lump(half, power=8., k=48, bumps=None):
    """A box with round edges: the ball of the `power`-norm."""
    P, I = [], []; g = np.linspace(-1, 1, k+1); u, v = np.meshgrid(np.tan(g*pi/4), np.tan(g*pi/4), indexing="ij"); j = np.arange(u.size).reshape(u.shape); t = np.stack([j[:-1, :-1], j[1:, :-1], j[1:, 1:], j[:-1, :-1], j[1:, 1:], j[:-1, 1:]], -1).reshape(-1, 3)
    for a in range(3):
        for s in (-1, 1): q = np.empty((u.size, 3)); q[:, a], q[:, (a+1) % 3], q[:, (a+2) % 3] = s, u.ravel(), v.ravel(); I.append(t+len(P)*u.size); P.append(q)
    d = unit(np.concatenate(P)); f = lambda d: d/((np.abs(d)**power).sum(1, keepdims=True))**(1/power)*np.array(half)*(1 if bumps is None else (1+bumps(d))[:, None]); return f(d), normals_of(f, d), np.concatenate(I)
def cut(planes):
    """A convex body with flat faces: planes (normal, distance from the middle)."""
    n = unit([p[0] for p in planes]); d = np.array([p[1] for p in planes]); v = HalfspaceIntersection(np.concatenate([n, -d[:, None]], 1), np.zeros(3)).intersections; v = v[np.isfinite(v).all(1)]; P, N, I = [], [], []
    for m, e in zip(n, d):
        on = v[np.abs(v@m-e) < 1e-7]
        if len(on) < 3: continue
        on = np.unique(np.round(on, 9), axis=0)
        if len(on) < 3: continue
        c = on.mean(0); x = unit(on[0]-c); y = np.cross(m, x); on = on[np.argsort(np.arctan2((on-c)@y, (on-c)@x))]; I += [[len(P), len(P)+k, len(P)+k+1] for k in range(1, len(on)-1)]; P += list(on); N += [m]*len(on)
    return np.array(P), np.array(N), np.array(I)
def brilliant(table=.57, crown=34.5, pavilion=40.75, girdle=.02):
    s, c = lambda a: np.sin(np.radians(a)), lambda a: np.cos(np.radians(a)); top = girdle+(1-table)*np.tan(np.radians(crown)); P = [((0, 0, 1), top)]
    def ring(k0, n, angle, r, z, down=1):
        for k in range(n): a = k0+360/n*k; P.append(((s(angle)*c(a), s(angle)*s(a), down*c(angle)), s(angle)*r+down*c(angle)*z))
    ring(0, 8, crown, 1, girdle), ring(22.5, 8, 22, table*c(22.5), top), ring(11.25, 16, 41.5, c(11.25), girdle), ring(2.8125, 64, 90, c(2.8125), 0), ring(0, 8, pavilion, 1, -girdle, -1), ring(11.25, 16, 42.1, c(11.25), -girdle, -1); return cut(P)
def stepped(long=1.4, wide=1.):
    s, c = lambda a: np.sin(np.radians(a)), lambda a: np.cos(np.radians(a)); P = [((0, 0, 1), .33), ((0, 0, -1), .72)]
    for (a, r) in [(0, long), (90, wide), (180, long), (270, wide)]+[(45+90*k, (long+wide)*.7071-.28) for k in range(4)]:
        P.append(((c(a), s(a), 0), r))
        for t, z, down in [(48, .05, 1), (38, .13, 1), (28, .19, 1), (56, .05, -1), (47, .16, -1), (39, .26, -1)]: P.append(((s(t)*c(a), s(t)*s(a), down*c(t)), s(t)*r+c(t)*z))
    return cut(P)
def turn(axis, a):
    k = unit(axis); K = np.array([[0, -k[2], k[1]], [k[2], 0, -k[0]], [-k[1], k[0], 0]]); return np.eye(3)+np.sin(a)*K+(1-np.cos(a))*K@K
def rounds(seed, scale, n=12, power=1.):
    """Smooth bumps of a direction."""
    r = np.random.default_rng(seed); k = r.normal(size=(n, 3))*scale; ph = r.uniform(0, 2*pi, n); a = r.normal(size=n)/np.sqrt(n); return lambda d: power*(np.sin(d@k.T+ph)*a).sum(1)
def letters(text, height, dots=40, font="DejaVuSerif.ttf"):
    from PIL import Image, ImageDraw, ImageFont
    try: f = ImageFont.truetype(font, dots)
    except OSError: f = ImageFont.load_default(dots)
    lines = text.split("\n"); w = int(max(f.getlength(x) for x in lines))+4; im = Image.new("L", (w, int(dots*1.35)*len(lines)+4), 255); d = ImageDraw.Draw(im); [d.text((2, int(dots*1.35)*k), x, font=f, fill=0) for k, x in enumerate(lines)]
    return np.asarray(im, float)/255, height/dots  # ink by row and column, and a dot's size

# ---- the scenes ----------------------------------------------------------------------------------------------------------------------------------------------------
def cloth(s, half=30, n=901, check=1.2):
    g = np.linspace(-half, half, n); x, y = np.meshgrid(g, g, indexing="ij"); far = np.clip((np.hypot(x, y)-7)/8, 0, 1); z = far*(.25*np.sin(x*.55+.8*np.sin(y*.21))*np.sin(y*.33+1.1)+.08*np.sin(1.7*x+y))-.02
    band = lambda u: np.where(np.floor(u/check).astype(int) % 2 == 0, 1., 0.); w = (band(x)+band(y))[..., None]/2; thread = .93+.07*np.sin(x*2*pi/.2)[..., None]*np.sin(y*2*pi/.2)[..., None]
    s.body("cloth", sheet(x, y, z), (((1-w)*np.array([.86, .84, .78])+w*np.array([.05, .13, .36]))*thread).reshape(-1, 3), rough=.9)
def tumbler(s):
    """film-light's glass of water (../film-light/water.py), as two closed bodies that overlap."""
    cloth(s); s.body("table", box((-90, -60, -4), (90, 60, -.6)), base=(.24, .13, .07), rough=.45); s.body("wall", box((-120, 60, -10), (120, 62, 90)), base=(.52, .47, .4))
    for k, (c, h) in enumerate(zip([(.55, .06, .05), (.7, .42, .08), (.08, .25, .16), (.75, .7, .6), (.07, .1, .3)], [17, 14.5, 18.5, 15.5, 16.5])): s.body(f"book{k}", box((-9+3.7*k, 17, -.02), (-9+3.7*k+3.4, 28, h)), base=c, rough=.55)
    R = lambda h: 3.0+.6*h/11; wall, level, floor = .25, 7.6, 1.1; inner = lambda h: R(h)-wall
    s.body("glass", lathe([line((0, .02), (R(0)-.3, .02)), arc((R(0)-.3, .32), .3, -pi/2, 0), line((R(.32), .32), (R(11), 11)), arc((R(11)-wall/2, 11), wall/2, 0, pi), line((inner(11), 11), (inner(floor+.4), floor+.4)), arc((inner(floor)-.4, floor+.4), .4, 0, -pi/2), line((inner(floor)-.4, floor), (0, floor))]), clear=1, ior=1.5, rough=.02)
    e = .01; w = lambda h: inner(h)+e
    s.body("water", lathe([line((0, floor-e), (w(floor)-.4, floor-e)), arc((w(floor)-.4, floor+.4-e), .4, -pi/2, 0), line((w(floor+.4-e), floor+.4-e), (w(level), level)), [(w(level), level), (inner(level)-.02, level-.05), (inner(level)-.08, level-.1), (inner(level)-.2, level-.13), (inner(level)-.5, level-.14), (1.5, level-.14), (0, level-.14)]]), clear=1, ior=1.333, rough=.02, absorbs=(.012, .004, .002))
    a, b = np.array([-2.0, .4, 1.5]), np.array([3.0, .4, 11.]); d = unit(b-a); u = unit(np.cross(d, [0, 1, 0])); v = np.cross(d, u); L = 15.
    s.body("rod", moved(lathe([line((0, 0), (.18, 0), 4), line((.18, 0), (.18, L), 40), line((.18, L), (0, L), 4)], 64), np.stack([u, v, d], 1), a), base=(.95, .72, .5), metal=1, rough=.22)
    for k, (cx, cy, r, h) in enumerate([(-5.6, -4.2, 1.1, .42), (-4.0, -6.2, .55, .3), (5.9, -3.4, .8, .36)]):
        S = (r*r+h*h)/(2*h); t = np.arcsin(r/S); s.body(f"drop{k}", moved(lathe([np.stack([S*np.sin(np.linspace(t, 0, 40)), S*np.cos(np.linspace(t, 0, 40))-S+h+.02], 1), line((0, .02), (r, .02), 8)], 128), t=(cx, cy, 0)), clear=1, ior=1.333, rough=.02)
    s.lamp((-52, -12, 34), (0, 0, 6), 44, 52, (4.2, 4.6, 5.2)), s.lamp((34, 6, 46), (0, 0, 4), 5, 5, (120, 82, 46))
    def camera(t): a = -.12+.011*t; return (33*np.sin(a), -33*np.cos(a), 15.5+.05*t), (0, 0, 5.2), .5, .7, 31.5, 1
    return camera, ((.16, .19, .24), (.16, .17, .19), (.05, .045, .04), (.1, .1, .1))
def turning(s):
    """The glass of water while the camera turns past a window that is thirty times as bright as the room, until it has left the picture."""
    tumbler(s); s.body("window", box((-23, 16, 1), (-10.5, 16.4, 21)), base=(.5, .5, .5), emits=(16, 15, 13))
    def camera(t): x = -8.+1.6*t; return (.1*x, -34, 15.5), (x, 0, 5.2), .5, .5, 32., 1
    return camera, ((.16, .19, .24), (.16, .17, .19), (.05, .045, .04), (.1, .1, .1))
def whisky(s):
    """A cut glass with a thick floor, a coloured drink, two pieces of ice in it, one of them dull, and bubbles: four clear things in one another."""
    g = np.linspace(-45, 45, 901); x, y = np.meshgrid(g, g, indexing="ij"); grain = .5+.5*np.sin(1.1*(y+1.5*np.sin(x*.11)+.35*np.sin(x*.43+y*.2))*3.1); fine = .5+.5*np.sin(y*23+3*np.sin(x*.3)); c = (.62+.28*grain+.1*fine)[..., None]*np.array([.42, .2, .085]); c = np.where((np.abs((y+4) % 11-.05) < .05)[..., None], .02, c)
    s.body("table", sheet(x, y, 0*x), c.reshape(-1, 3), rough=.35); s.body("wall", box((-90, 34, -5), (90, 36, 60)), base=(.09, .12, .16), rough=.8); s.body("band", box((-90, 33.6, 9), (90, 34, 12)), base=(.75, .5, .16), rough=.6)
    flutes = lambda a, h: 1-.035*np.clip((h-.9)/.6, 0, 1)*np.clip((6.2-h)/.8, 0, 1)*np.abs(np.sin(6*a))**.7
    R, H = 3.9, 8.6; s.body("glass", joined(lathe([line((0, .01), (R-.35, .01)), arc((R-.35, .36), .35, -pi/2, 0)], 384), lathe([line((R, .36), (R, H), 160)], 720, flutes), lathe([arc((R-.12, H), .12, 0, pi), line((R-.24, H), (R-.42, 2.2)), arc((R-1.02, 2.2), .6, 0, -pi/2), line((R-1.02, 1.6), (0, 1.6))], 384)), clear=1, ior=1.52, rough=.02)
    e = .01; level = 5.4; w = lambda h: R-.42+.18*(h-2.2)/(H-2.2)+e
    s.body("whisky", lathe([line((0, 1.6-e), (R-1.02, 1.6-e)), arc((R-1.02, 2.2), .6+e, -pi/2, 0), line((w(2.2), 2.2), (w(level), level)), [(w(level), level), (w(level)-.03, level-.05), (w(level)-.1, level-.1), (w(level)-.25, level-.13), (w(level)-.6, level-.14), (1.5, level-.14), (0, level-.14)]], 384), clear=1, ior=1.36, rough=.02, absorbs=(.05, .22, .75))
    bob = lambda k: lambda t: np.concatenate([turn((.3, 1, .2), .35+.02*np.sin(.21*t+k))@turn((0, 0, 1), .6*k+.012*t), np.array([[-1.25+2.55*k], [.25-.5*k], [4.55+.05*k+.03*np.sin(.3*t+2*k)]])], 1)
    s.body("ice0", lump((1.15, 1.15, 1.1), 7, bumps=rounds(3, 2.2, power=.035)), pose=bob(0), clear=1, ior=1.31, rough=.02); s.body("ice1", lump((1.1, 1.05, 1.15), 6, bumps=rounds(5, 2.5, power=.04)), pose=bob(1), clear=1, ior=1.31, rough=.45)
    r = np.random.default_rng(8)
    for k in range(14): q = unit(r.normal(size=3))*r.uniform(.1, .7)*np.array([1, 1, 1]); at = np.array([-1.25, .25, 4.55])+q; s.body(f"bubble{k}", ball(r.uniform(.03, .09), at, 24), clear=1, ior=1.0, rough=.02)
    s.lamp((-34, 26, 30), (0, 0, 4), 26, 34, (7, 6.6, 6.0)), s.lamp((30, 14, 22), (0, 0, 4), 6, 14, (32, 24, 15)), s.lamp((6, -30, 40), (0, 0, 3), 20, 20, (1.6, 1.8, 2.2))
    def camera(t): a = .18-.012*t; return (24*np.sin(a), -24*np.cos(a), 10.5), (0, 0, 3.7), .5, .5, 22.5, 1
    return camera, ((.05, .06, .08), (.05, .05, .06), (.02, .02, .02), (.02, .02, .03))
def gems(s):
    """A diamond, a sapphire, an emerald and a ruby, cut; they turn between small lamps and soft ones."""
    g = np.linspace(-12, 12, 401); x, y = np.meshgrid(g, g, indexing="ij"); z = .05*np.sin(1.3*x+.4*np.sin(y))*np.sin(.9*y+1); s.body("cloth", sheet(x, y, z-.05), (np.array([.035, .04, .055])*(1+.35*np.sin(40*x)*np.sin(40*y))[..., None]).reshape(-1, 3), rough=.95)
    s.body("card", box((-12, 9, -.1), (12, 9.2, 10)), base=(.32, .3, .3), rough=.9); s.body("strip", box((-3.4, 6, -.1), (3.4, 6.1, .9)), base=(.75, .32, .1), rough=.6)
    wood = lathe([line((0, 0), (.34, 0), 4), line((.34, 0), (.3, .55), 20), arc((.26, .55), .04, 0, pi/2, 8), line((.26, .59), (0, .3), 12)], 96)
    for k, (name, mesh, size, at, lean, ior, absorbs, spin) in enumerate([("diamond", brilliant(), .95, (-1.55, .0, 1.42), .42, 2.42, (0, 0, 0), 2.4), ("sapphire", brilliant(.55, 36, 42), .8, (.65, -.7, 1.24), .5, 1.77, (3.4, 1.5, .18), -2.0), ("emerald", stepped(), .55, (2.55, .3, 1.18), .55, 1.58, (3.2, .35, 1.9), 1.4), ("ruby", brilliant(.6, 35, 41.5), .52, (-.3, -1.75, .98), .38, 1.77, (.11, 3.4, 2.6), 1.8)]):
        def pose(t, size=size, at=at, lean=lean, spin=spin, k=k): return np.concatenate([turn((1, .2, 0), lean)@turn((0, 0, 1), np.radians(spin*t)+k)*size, np.array(at)[:, None]], 1)
        s.body(name, mesh, pose=pose, clear=1, ior=ior, absorbs=absorbs, rough=.01); s.body(f"foot{k}", moved(wood, t=(at[0], at[1]+.12, at[2]-.62*size-.6)), base=(.95, .75, .42), metal=1, rough=.3)
    s.lamp((-9, -4, 12), (0, 0, 1), 7, 7, (5, 5.2, 5.6)), s.lamp((10, 2, 8), (0, 0, 1), 2, 8, (9, 7.6, 6))
    for at, w, l in [((4, -9, 11), .5, 260), ((-3.5, 5, 13), .4, 380), ((1, -3, 15), .5, 260), ((-11, 3, 6), .4, 300)]: s.lamp(at, (0, 0, 1), w, w, (l, .93*l, .82*l))
    def camera(t): a = .1+.006*t; return (11.5*np.sin(a), -11.5*np.cos(a), 6.4+.02*t), (.35, -.35, 1.05), .42, .28, None, 1.2
    return camera, ((.06, .06, .07), (.05, .05, .06), (.02, .02, .02), (.02, .02, .03))
TEXT = "The angle of incidence and the angle\nof refraction lie in one plane with the\nnormal; their sines stand in a fixed ratio\nfor any two media. Snell found it in 1621\nand Descartes printed it in 1637, in the\nbook that also explained the rainbow by\ndrops of water: light enters, is thrown\nback once at the far side, and leaves near\n42 degrees from the way that it came.\nA lens is a prism whose angle grows with\nthe distance from its middle, so that all\nrays of a far lamp meet in one point, and\nwhat lies nearer than that point is seen\nenlarged, upright and farther away.\n"
def optics(s):
    """A bench: a printed page under a magnifier, a ball, a thick block beside a thin pane, a prism, and a hollow ball."""
    ink, dot = letters(TEXT, .62); ny, nx = ink.shape; W, H = 25., 23.; k = .05; x, y = np.meshgrid(np.arange(-W/2, W/2+k/2, k), np.arange(-H/2, H/2+k/2, k), indexing="ij"); u, v = (x+W/2-1.4)/dot, (H/2-1.3-y)/dot
    q = np.where((u >= 0) & (u < nx-1) & (v >= 0) & (v < ny-1), ink[np.clip(v.astype(int), 0, ny-1), np.clip(u.astype(int), 0, nx-1)], 1.); c = q[..., None]*np.array([.83, .8, .72])+(1-q[..., None])*np.array([.03, .03, .05]); rule = (np.abs(y+H/2-1.) < .06)[..., None]; c = np.where(rule, [.6, .08, .05], c)
    s.body("page", sheet(x, y, 0*x+.012*np.sin(.3*x)+.02), c.reshape(-1, 3), rough=.8); s.body("desk", box((-50, -40, -3), (50, 40, -.02)), base=(.1, .14, .13), rough=.5); s.body("wall", box((-60, 40, -5), (60, 41, 50)), base=(.45, .42, .38))
    for j in range(7): s.body(f"peg{j}", lathe([line((0, 0), (.45, 0), 4), line((.45, 0), (.45, 3.4), 12), arc((.0, 3.4), .45, 0, pi/2, 12)], 48), pose=lambda t, j=j: np.concatenate([np.eye(3), [[-10.5+3.5*j], [13.5], [0]]], 1), base=[(.7, .08, .05), (.8, .5, .06), (.1, .4, .12), (.08, .3, .55), (.35, .1, .4), (.75, .72, .66), (.06, .06, .07)][j], rough=.4)
    S, r = 7.5, 3.2; h = S-np.sqrt(S*S-r*r); t = np.arcsin(r/S); face = lambda n=60: np.stack([S*np.sin(np.linspace(t, 0, n)), S*np.cos(np.linspace(t, 0, n))-S+h+.15], 1)
    lens = lathe([face(), np.array([[1, -1]])*face()[::-1], line((r, -.15), (r, .15), 6)], 256); ring = lathe([[(r-.05, -.28), (r+.3, -.28)], line((r+.3, -.28), (r+.3, .28), 6), [(r+.3, .28), (r-.05, .28)], line((r-.05, .28), (r-.05, -.28), 6)], 256); hand = moved(lathe([line((0, 0), (.32, 0), 4), line((.32, 0), (.42, 6), 24), arc((0, 6), .42, 0, pi/2, 10)], 48), turn((0, 1, 0), pi/2), (r+.25, 0, 0))
    def glide(t): return np.concatenate([turn((1, .4, 0), .1)@turn((0, 0, 1), -.75), [[-4.6+.10*t], [1.2-.04*t], [2.9]]], 1)
    s.body("lens", lens, pose=glide, clear=1, ior=1.52, rough=.02, absorbs=(.01, .004, .008)); s.body("ring", joined(ring, hand), pose=glide, base=(.78, .76, .72), metal=1, rough=.25)
    s.body("ball", ball(1.7, k=128), pose=lambda t: np.concatenate([np.eye(3), [[2.4], [-5.2], [1.73]]], 1), clear=1, ior=1.5, rough=.02); s.body("hollow", ball(1.2, k=96), pose=lambda t: np.concatenate([np.eye(3), [[-2.3], [-7.4], [1.23]]], 1), clear=1, ior=1.5, rough=.02, thin=1)
    s.body("block", box((-1.6, -.9, 0), (1.6, .9, 4.4)), pose=lambda t: np.concatenate([turn((0, 0, 1), .5), [[8.4], [-1.6], [.03]]], 1), clear=1, ior=1.52, rough=.02, absorbs=(.06, .015, .04)); s.body("pane", box((-1.6, -.05, 0), (1.6, .05, 5.0)), pose=lambda t: np.concatenate([turn((0, 0, 1), .15), [[5.4], [2.6], [.03]]], 1), clear=1, ior=1.52, rough=.02, absorbs=(.06, .015, .04))
    q = 1.5; tri = [(q*np.cos(a), q*np.sin(a)) for a in (pi/2, pi/2+2*pi/3, pi/2+4*pi/3)]; prism = cut([((0, np.cos(a), np.sin(a)), q/2) for a in (-pi/2, pi/6, 5*pi/6)]+[((1, 0, 0), 2.4), ((-1, 0, 0), 2.4)])
    s.body("prism", prism, pose=lambda t: np.concatenate([turn((0, 0, 1), .35), [[-9.2], [-4.6], [q/2+.03]]], 1), clear=1, ior=1.62, rough=.02)
    s.lamp((-30, 10, 38), (0, 0, 0), 24, 30, (5.4, 5.8, 6.4)), s.lamp((26, -14, 34), (0, 0, 0), 4, 4, (110, 84, 56))
    def camera(t): a = -.1+.01*t; return (25*np.sin(a), -25*np.cos(a), 19), (.2, -.6, .8), .52, .45, None, 1
    return camera, ((.13, .15, .19), (.13, .14, .16), (.04, .04, .04), (.1, .1, .1))
def frost(s):
    """Frosted glass: an upright screen with pegs close behind it and far, a rough stopper, pebbles of sea glass, an etched thin pane over print, and a ball that is only a little dull."""
    ink, dot = letters(TEXT, .62); ny, nx = ink.shape; W, H = 25., 23.; k = .06; x, y = np.meshgrid(np.arange(-W/2, W/2+k/2, k), np.arange(-H/2, H/2+k/2, k), indexing="ij"); u, v = (x+W/2-1.4)/dot, (H/2-1.3-y)/dot
    q = np.where((u >= 0) & (u < nx-1) & (v >= 0) & (v < ny-1), ink[np.clip(v.astype(int), 0, ny-1), np.clip(u.astype(int), 0, nx-1)], 1.); c = q[..., None]*np.array([.83, .8, .72])+(1-q[..., None])*np.array([.03, .03, .05])
    s.body("page", sheet(x, y, 0*x+.02), c.reshape(-1, 3), rough=.8); s.body("desk", box((-50, -40, -3), (50, 40, -.02)), base=(.1, .14, .13), rough=.5); s.body("wall", box((-60, 40, -5), (60, 41, 50)), base=(.45, .42, .38))
    for j, (px, py) in enumerate([(-6.6, 3.0), (-5.1, 3.5), (-3.4, 4.6), (-1.6, 6.4), (.4, 9.0), (6.4, 5.0), (8.4, 8.0)]): s.body(f"peg{j}", lathe([line((0, 0), (.45, 0), 4), line((.45, 0), (.45, 4.4), 12), arc((.0, 4.4), .45, 0, pi/2, 12)], 48), pose=lambda t, px=px, py=py: np.concatenate([np.eye(3), [[px], [py], [0]]], 1), base=[(.7, .08, .05), (.8, .5, .06), (.1, .4, .12), (.08, .3, .55), (.35, .1, .4), (.75, .72, .66), (.6, .2, .06)][j], rough=.4)
    s.body("screen", box((-4.4, -.14, 0), (4.4, .14, 5.6)), pose=lambda t: np.concatenate([turn((0, 0, 1), .04+.004*t), [[-3.2], [1.9], [.03]]], 1), clear=1, ior=1.5, rough=.38, absorbs=(.05, .02, .03))
    prof = [line((0, 0), (1.25, 0), 8), line((1.25, 0), (1.05, 1.6), 12), line((1.05, 1.6), (.5, 2.0), 8), line((.5, 2.0), (.5, 2.5), 6), arc((0, 3.2), .86, -.95, pi/2, 40)]
    s.body("stopper", lathe(prof, 160), pose=lambda t: np.concatenate([turn((0, 0, 1), .02*t), [[4.4], [-1.4], [.03]]], 1), clear=1, ior=1.5, rough=.3, absorbs=(.45, .06, .28))
    r = np.random.default_rng(9)
    for j, (px, py, R, a) in enumerate([(-5.2, -4.6, 1.0, (.9, .12, .2)), (-3.0, -5.4, .8, (.1, .3, 1.2)), (-1.4, -4.2, .7, (.05, .05, .06)), (-4.0, -7.2, .75, (1.0, .5, .08))]): s.body(f"sea{j}", moved(ball(R, k=72, squash=(1.2, .9, .5), bumps=rounds(40+j, 1.6, power=.12)), turn((0, 0, 1), 1.3*j), (px, py, .5*R+.02)), clear=1, ior=1.5, rough=.5, absorbs=a)
    s.body("etched", box((-2.2, -.04, 0), (2.2, .04, 3.4)), pose=lambda t: np.concatenate([turn((0, 0, 1), -.4)@turn((1, 0, 0), -.95), [[8.0], [-6.6], [.35]]], 1), clear=1, ior=1.5, rough=.25)
    s.body("ball", ball(1.3, k=128), pose=lambda t: np.concatenate([np.eye(3), [[1.4], [-6.8], [1.33]]], 1), clear=1, ior=1.5, rough=.14)
    s.lamp((-30, 10, 38), (0, 0, 0), 24, 30, (5.4, 5.8, 6.4)), s.lamp((26, -14, 34), (0, 0, 0), 4, 4, (110, 84, 56))
    def camera(t): a = -.06+.01*t; return (24*np.sin(a), -24*np.cos(a), 12.5), (.4, -.4, 1.3), .5, .35, None, 1
    return camera, ((.13, .15, .19), (.13, .14, .16), (.04, .04, .04), (.1, .1, .1))
PRESETS = dict(glass=(1.5, (.96, .985, .97), .0), water=(1.333, (.93, .975, .985), 0), ice=(1.31, (.88, .95, .97), .22), frosted=(1.5, (.93, .97, .95), .42), diamond=(2.42, (.99, .99, .98), 0),
               ruby=(1.77, (.5, .008, .03), 0), sapphire=(1.77, (.015, .06, .45), 0), emerald=(1.58, (.02, .38, .12), 0), amber=(1.54, (.72, .26, .02), 0), whisky=(1.36, (.8, .4, .07), 0))  # index, what white light becomes over the body's own mean thickness (linear Rec. 709), roughness
def thickness(m):
    p, i = np.asarray(m[0], float), np.asarray(m[2]).reshape(-1, 3); a, b, c = p[i[:, 0]], p[i[:, 1]], p[i[:, 2]]; return 4*abs((a*np.cross(b, c)).sum()/6)/(np.linalg.norm(np.cross(b-a, c-a), axis=1).sum()/2)
def presets(s):
    """Ten clear things by their presets alone, each large and at two fifths of the size."""
    g = np.linspace(-14, 14, 561); x, y = np.meshgrid(g, g, indexing="ij"); q = ((np.floor(x/1.1)+np.floor(y/1.1)) % 2)[..., None]; s.body("table", sheet(x, y, 0*x), (q*np.array([.62, .58, .52])+(1-q)*np.array([.3, .27, .25])).reshape(-1, 3), rough=.7); s.body("wall", box((-40, 12, -4), (40, 13, 40)), base=(.4, .37, .34))
    stones = dict(diamond=brilliant(), ruby=brilliant(.6, 35, 41.5), sapphire=brilliant(.55, 36, 42), emerald=stepped())
    for j, (name, (ior, colour, rough)) in enumerate(PRESETS.items()):
        for k, size in enumerate((1.05, .42)):
            m = stones[name] if name in stones else lump((.82, .82, .82)) if name in ("ice", "frosted") else ball(1., k=96); m = moved(m, np.eye(3)*1.); low = np.asarray(m[0])[:, 2].min(); at = (-9.2+2.05*j, .6-2.6*k, 0)
            m = (np.asarray(m[0])*size+np.array([at[0], at[1], -low*size+.01]), m[1], m[2]); s.body(f"{name}{k}", m, clear=1, ior=ior, rough=rough, absorbs=tuple(-np.log(np.array(colour))/thickness(m)))
    s.lamp((-30, -12, 34), (0, 0, 0), 26, 26, (5.2, 5.5, 6.)), s.lamp((22, 8, 26), (0, 0, 0), 5, 5, (70, 56, 40)), s.lamp((4, -30, 20), (0, 0, 0), 3, 14, (14, 14, 15))
    def camera(t): return (-1.2+.2*t, -21, 11.5), (0, -.6, .7), .5, .3, None, 1.1
    return camera, ((.13, .15, .19), (.13, .14, .16), (.04, .04, .04), (.1, .1, .1))
def specimen(s):
    """A model of an eye, its front chamber filled, and an insect in amber."""
    g = np.linspace(-16, 16, 641); x, y = np.meshgrid(g, g, indexing="ij"); n = .5+.25*np.sin(2.1*x+1.7*np.sin(1.3*y))+.25*np.sin(3.7*y+1.1*np.sin(2.9*x)); s.body("slate", sheet(x, y, .02*n-.03), (np.array([.13, .14, .16])*(.6+.8*n)[..., None]).reshape(-1, 3), rough=.55); s.body("wall", box((-40, 18, -4), (40, 19, 40)), base=(.3, .22, .16))
    for j in range(5): s.body(f"block{j}", box((-7+3.*j, 6.5, -.02), (-4.4+3.*j, 9, 2.2+.7*(j % 3))), base=[(.6, .14, .06), (.12, .3, .38), (.75, .62, .35), (.2, .34, .12), (.5, .5, .52)][j], rough=.6)
    # the eye: looks along +x of its own; the white with a hole, the iris a ring behind the chamber
    lim, Rs = .47, 2.4; ang = np.linspace(lim, pi, 90); white = lathe([np.stack([Rs*np.sin(ang), Rs*np.cos(ang)], 1)[::-1]], 256); p = white[0]; az = np.arctan2(p[:, 1], p[:, 0]); po = np.arccos(np.clip(p[:, 2]/Rs, -1, 1)); vein = np.clip(1-np.abs(np.sin(az*7+3*np.sin(po*5)+np.sin(az*3)*2))*14, 0, 1)*np.clip((po-.55)*2, 0, 1); colour = np.array([.8, .74, .68])*(1-.0*az[:, None])*(1-vein[:, None]*np.array([.1, .55, .55]))
    zi = Rs*np.cos(lim)-.12; ri = np.linspace(.42, Rs*np.sin(lim)+.03, 160); a = np.linspace(0, 2*pi, 1025); rr, aa = np.meshgrid(ri, a, indexing="ij"); u = (rr-ri[0])/(ri[-1]-ri[0]); fibre = .5+.5*np.sin(aa*90+5*np.sin(aa*13)+3*u); fib2 = .5+.5*np.sin(aa*37+4*np.sin(aa*5)-6*u); lum = (.35+.8*fibre*fib2)*(1-.75*np.clip((u-.8)*5, 0, 1)); ic = lum[..., None]*(np.array([.12, .3, .42])*u[..., None]+np.array([.5, .3, .08])*(1-u[..., None])**2.2)
    iris = sheet(rr*np.cos(aa), rr*np.sin(aa), zi-.05*np.cos(u*pi)+.012*fibre*np.sin(u*pi)); iris = (iris[0], iris[1]*np.sign(iris[1][:, 2:3]), iris[2])
    Rc = 1.62; rl = Rs*np.sin(lim)+.012; zl = Rs*np.cos(lim); tc = np.arcsin(rl/Rc); zc = zl-Rc*np.cos(tc); front = np.stack([Rc*np.sin(np.linspace(tc, 0, 80)), zc+Rc*np.cos(np.linspace(tc, 0, 80))], 1); front = np.stack([Rc*np.sin(np.linspace(tc, 0, 80)), zc+Rc*np.cos(np.linspace(tc, 0, 80))], 1)
    horn = lathe([line((0, zi-.35), (rl-.05, zi-.35)), line((rl-.05, zi-.35), (rl, zl), 10), front], 256)
    def look(t): b = -2.1+.012*t+.0*t; w = unit([np.cos(b)*.96, np.sin(b)*.96, .27]); xx = unit(np.cross([0, 0, 1], w)); return np.concatenate([np.stack([xx, np.cross(w, xx), w], 1), [[2.35], [.4], [2.42]]], 1)
    s.body("white", white, colour, pose=look, rough=.3); s.body("iris", iris, ic.reshape(-1, 3), pose=look, rough=.7); s.body("pupil", lathe([line((0, zi-.3), (.6, zi-.3), 6)], 64), pose=look, base=(.004, .004, .005)); s.body("cornea", horn, pose=look, clear=1, ior=1.336, rough=.02); s.body("ring", lathe([[(1.3, 0), (1.55, 0)], line((1.55, 0), (1.55, .35), 5), [(1.55, .35), (1.3, .35)], line((1.3, .35), (1.3, 0), 5)], 128), pose=lambda t: np.concatenate([np.eye(3), [[2.35], [.4], [.0]]], 1), base=(.8, .62, .35), metal=1, rough=.3)
    lumpy = rounds(11, 1.6, power=.13); amber = ball(1., k=160, squash=(2.5, 1.7, 1.15), bumps=lumpy); at = np.array([-2.7, -1.6, 1.02]); s.body("amber", moved(amber, turn((0, 0, 1), .35), at), clear=1, ior=1.54, rough=.02, absorbs=(.10, .32, 1.15))
    parts = [ball(.34, (0, 0, 0), 32, (1.5, .9, .85)), ball(.2, (.62, 0, .05), 24, (1.2, .9, .9)), ball(.2, (.98, 0, .08), 24), ball(.05, (1.08, .13, .16), 12), ball(.05, (1.08, -.13, .16), 12)]
    def leg(p, q, r=.022): d = np.array(q)-np.array(p); L = np.linalg.norm(d); w = d/L; x = unit(np.cross(w, [0.1, .2, 1])); return moved(lathe([line((r, 0), (r*.7, L), 8)], 12), np.stack([x, np.cross(w, x), w], 1), p)
    for k in range(3):
        for sd in (-1, 1): knee = (.5+.18*k+.12*(k-1), sd*.5, .3); parts += [leg((.5+.12*k, sd*.1, .02), knee), leg(knee, (.45+.42*(k-1)+.2, sd*.85, -.3))]
    parts += [leg((1.1, .06, .2), (1.45, .3, .5), .014), leg((1.1, -.06, .2), (1.5, -.2, .55), .014)]; s.body("insect", moved(joined(*parts), turn((0, 0, 1), .8)@turn((0, 1, 0), .15), at+np.array([-.55, -.1, .02])), base=(.035, .018, .01), rough=.35)
    r = np.random.default_rng(4)
    for k in range(9): s.body(f"bubble{k}", ball(r.uniform(.03, .08), at+turn((0, 0, 1), .35)@(unit(r.normal(size=3))*np.array([1.7, 1.1, .7])*r.uniform(.4, .95)), 24), clear=1, ior=1.0, rough=.02)
    s.lamp((-16, -9, 17), (0, 0, 1), 10, 13, (7, 7.6, 8.4)), s.lamp((13, 7, 12), (0, 0, 1), 2, 2, (130, 98, 62)), s.lamp((-8, 14, 9), (-2, -1, 1), 4, 4, (18, 14, 9))
    def camera(t): a = -.05+.011*t; return (15*np.sin(a), -15*np.cos(a), 7.2+.03*t), (-.1, -.2, 1.45), .44, .35, None, 1
    return camera, ((.09, .1, .13), (.09, .09, .1), (.03, .03, .03), (.05, .05, .06))
def pond(s):
    """Metres: stones under moving water, one that stands out, a leaf that floats; the sun and the sky."""
    r = np.random.default_rng(2); n = 361; g = np.linspace(-1.7, 1.7, n); x, y = np.meshgrid(g, g, indexing="ij"); z = -.30-.16*np.exp(-((x-.2)**2+(y+.1)**2)/.5)+.02*np.sin(5*x+1)*np.sin(4*y)+.10*np.clip(y-.7, 0, 9)**1.2; c = (np.array([.33, .27, .17])*(.75+.5*r.random(x.shape))[..., None]*(1+.25*np.sin(37*x+5*np.sin(23*y))[..., None]))
    s.body("bed", sheet(x, y, z), c.reshape(-1, 3), rough=1.); ground = lambda px, py: -.30-.16*np.exp(-((px-.2)**2+(py+.1)**2)/.5)+.10*max(py-.7, 0)**1.2
    P = []; kinds = [(.32, .3, .28), (.4, .24, .16), (.17, .19, .21), (.5, .46, .38), (.24, .28, .2)]
    for k in range(5):
        ms = []
        for j in range(26):
            px, py = r.uniform(-1.5, 1.5, 2); R = r.uniform(.03, .11)*(1.5 if j < 3 else 1); q = np.array([1, r.uniform(.6, 1), r.uniform(.35, .7)]); ms.append(moved(ball(R, k=24, squash=q, bumps=rounds(100*k+j, 1.8, power=.14)), turn((0, 0, 1), r.uniform(0, 6)), (px, py, ground(px, py)+R*q[2]*.45)))
        s.body(f"stones{k}", joined(*ms), base=kinds[k], rough=.75)
    s.body("rock", moved(ball(.34, k=80, squash=(1.2, .9, .95), bumps=rounds(77, 2.6, power=.16)), t=(.75, .55, -.16)), base=(.27, .25, .22), rough=.85)
    w = []
    for k in range(26): a = r.normal(.6, .9); l = r.uniform(.09, .55); w.append((2*pi/l*np.cos(a), 2*pi/l*np.sin(a), np.sqrt(9.81*2*pi/l), r.uniform(0, 6.3), .0085*l**1.15))
    X, Y = np.meshgrid(np.linspace(-1.68, 1.68, 421), np.linspace(-1.68, 1.68, 421), indexing="ij")
    def high(x, y, t): return sum(A*np.sin(kx*x+ky*y-o*t/s.fps+ph) for kx, ky, o, ph, A in w)
    def water(t):
        top = sheet(X, Y, high(X, Y, t)); low = box((-1.68, -1.68, -.9), (1.68, 1.68, -.2)); keep = low[1][:, 2] < .5; i = np.asarray(low[2]); i = i[keep[i].all(1)]; p = low[0].copy(); p[p[:, 2] > -.5, 2] = -.0; return joined(top, (p, low[1], i))
    s.body("water", water, clear=1, ior=1.333, rough=.01, absorbs=(.9, .22, .16))
    lu, lv = np.meshgrid(np.linspace(0, 1, 41), np.linspace(-1, 1, 25), indexing="ij"); half = .055*np.sin(pi*lu**.8)*(1+.1*np.cos(12*lu)); leaf = sheet((lu-.5)*.26, lv*half, .02*lv**2+.012*np.sin(3*lu)+.004)
    lc = np.where((np.abs(lv) < .06)[..., None], [.5, .4, .12], np.array([.42, .2, .04])*(1+.3*np.sin(40*lu+8*np.abs(lv)))[..., None])
    s.body("leaf", leaf, lc.reshape(-1, 3), pose=lambda t: np.concatenate([turn((0, 0, 1), 2.2+.01*t), [[-.42], [-.38], [high(-.42, -.38, t)+.004]]], 1), rough=.6)
    s.sun((-.55, .35, .95), .53, (3.4, 3.2, 2.8))
    def camera(t): return (-.25+.012*t, -1.75, 1.18), (.08, -.02, -.1), .62, .012, None, 1.0
    return camera, ((.28, .42, .75), (.62, .68, .74), (.12, .1, .07), (.6, .68, .76))
SCENES = dict(tumbler=tumbler, whisky=whisky, gems=gems, optics=optics, specimen=specimen, pond=pond, frost=frost, turning=turning, presets=presets)
if __name__ == "__main__":
    name, out = sys.argv[1:3]; s = Stage(int(sys.argv[3]) if len(sys.argv) > 3 else 1 if name == "pond" else 8); camera, sky = SCENES[name](s); s.write(out, camera, sky)
