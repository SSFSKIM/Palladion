"""Shot 4, the Earth turns under the sun, written for Palladion. One script for two engines: what an engine lacks is asked for once, below.

    tools/env python3 shot4_engine.py --at 1.5 --size 960x540 --out out/x

1 unit = the Earth's radius; the numbers and motions are shot4_plan.py's, given to the scene as tables read at the time."""
import dataclasses, math, os, sys
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group, Light                                       # CORE: no name in P
import shot4_plan as S
E = os.environ.get
PICTURES = hasattr(P, "Copies") and E("PICTURES", "1") == "1"                    # images on surfaces
COPIES = hasattr(P, "Copies") and E("COPIES", "1") == "1"
AIR = hasattr(P, "ShaderEffect") and E("AIR", "1") == "1"
THREADS = int(E("THREADS", "10500"))
T_END = S.N / S.FPS; t = X.time(); times = np.arange(0, S.N * 2 + 1) / (S.FPS * 2)
GOLD, IVORY, PALE = (1., .50, .085), (1., .90, .74), (.62, .80, 1.)

def follow(fn, per=2):
    "a function of the seconds, as a value: a table read at the time"
    v = np.array([np.atleast_1d(np.asarray(fn(x), float)) for x in np.arange(0, S.N * per + 1) / (S.FPS * per)]); tb = X.SampledTable(0, T_END, v); r = [held(X.sampled(tb, t, i)) for i in range(v.shape[1])]; return r[0] if len(r) == 1 else r
def held(value):
    "a table's value by way of a tracker: only so may a surface's formula use it (EXPR_SAMPLED_IN_KERNEL else, though it hangs on the time alone)"
    k = P.ValueTracker(0); k.set_value(value); return k.value
def srgb(c): c = np.clip(np.asarray(c, float), 0, 1); return tuple(np.where(c <= .0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - .055))
def quat(R):
    m = np.asarray(R); w = [1 + m[0, 0] - m[1, 1] - m[2, 2], 1 - m[0, 0] + m[1, 1] - m[2, 2], 1 - m[0, 0] - m[1, 1] + m[2, 2], 1 + m[0, 0] + m[1, 1] + m[2, 2]]; i = int(np.argmax(w)); s = 2 * math.sqrt(w[i])
    if i == 3: return np.array([m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], s * s / 4]) / s
    j, k = (i + 1) % 3, (i + 2) % 3; q = np.zeros(4); q[i] = s / 4; q[j] = (m[i, j] + m[j, i]) / s; q[k] = (m[i, k] + m[k, i]) / s; q[3] = (m[k, j] - m[j, k]) / s; return q
def turns(fn, per=2):
    v = [quat(fn(x)) for x in np.arange(0, S.N * per + 1) / (S.FPS * per)]
    for i in range(1, len(v)): v[i] = v[i] if v[i] @ v[i - 1] > 0 else -v[i]
    tb = X.SampledTable(0, T_END, np.array(v)); return tuple(X.sampled(tb, t, i) for i in range(4))
def lit(mob, light): mob.node.emission = tuple(light); mob.node.base_color = (0, 0, 0) if hasattr(mob.node, "base_color") else None; return mob
def glow(mob, color, power, opacity=None):
    "a thing of light alone"                                                      # CORE: no emission= in P
    mob.node.emission = tuple(c * power for c in color)
    if opacity is not None: mob.node.opacity = opacity
    return mob
def ball(lon, lat, r=1.): a, b = lon * (math.pi / 180), lat * (math.pi / 180); c = X.cos(b); return (r * c * X.cos(a), r * c * X.sin(a), r * X.sin(b))
def dist(t_): return max(1e-3, np.linalg.norm(S.camera(t_)[0]) - .3)
px = follow(lambda s: 36 / S.camera(s)[3] / 1920 * (np.linalg.norm(S.camera(s)[0]) - .75))      # about a pixel's width on the near side

scene = P.Scene(fps=S.FPS, background="#000000", camera=P.Camera(near=.02, far=400.))
cam = scene.camera
# -- the camera: where it stood and how it was turned, roll and all -------------------------------
cam.set(look_at=(0, 0, 0), distance=8, azimuth=0, elevation=math.pi / 2 - .01, fov=.5)
cam.node.translation = tuple(follow(lambda s: S.camera(s)[0])); cam.node.rotation = turns(lambda s: S.axes(s)[1]); cam.node.vertical_fov = follow(lambda s: 2 * math.atan(18 / S.camera(s)[3] * 9 / 16))      # CORE: roll and a free place
cam.node.exposure = -math.log2(1.2) - float(E("STOPS", "0"))                     # CORE
# -- the sun ------------------------------------------------------------------------------------
def aim(s): z = S.unit(S.sun(s)); x = S.unit(np.cross((0, 0, 1), z)); return np.stack([x, np.cross(z, x), z], 1)
sun = Light(kind="directional", color=(1, .97, .92), key="sun", **({"casts_shadows": False} if PICTURES else {})); sun.illuminance = 3.7; sun.rotation = turns(aim); amb = Light(kind="environment", color=(.45, .65, 1.), key="around"); amb.illuminance = follow(lambda s: float(E("AROUND", ".012")) + (.02 if PICTURES else .07) * S.smooth(4., 5.6, s)); scene.add(P.Mobject(sun)); E("AMB", "1") == "1" and scene.add(P.Mobject(amb))

# -- the ball -----------------------------------------------------------------------------------
photo = follow(S.veil)
def zone(k, n): return k * 90 / n, (k + 1) * 90 / n
if PICTURES:
    paint = lambda f, **k: P.ImagePaint(f"s4/{f}", **k)
    scene.add(P.Sphere(radius=1, color=paint("earth.jpg"), roughness=paint("rough.png")).rotate(P.PI))                      # its picture begins at x, not at -x: half a turn
    cl = P.Sphere(radius=1.004, color=paint("clouds.png"), normal=paint("cloud_normal.png"), roughness=1., casts_shadows=False).rotate(P.PI); cl.node.opacity = photo; scene.add(cl)
    # the drawing comes over it, from the Pole outwards: rings, each with its own moment. CORE: a picture as light (maps, kind emission)
    pic = np.load("s4/drawing.npy"); n = 12; row = pic.shape[0] // 24          # an image covers a formula surface's own range, so each ring gets its own strip
    for k in range(n):
        c0, c1 = 180 * k / 24, 180 * (k + 1) / 24; f = lambda u, v: ball(u * 360 - 180, v * 180 - 90, 1.0012)
        ring = P.ParametricSurface(f, u_range=(0, 1), v_range=(1 - c1 / 180, 1 - c0 / 180), resolution=(192, 8), color=P.ImagePaint(pic[k * row:(k + 1) * row]), roughness=1., casts_shadows=False, double_sided=False); ring.node.maps += tuple(dataclasses.replace(m, kind="emission") for m in ring.node.maps if m.kind == "color"); ring.node.emission = (.55,) * 3; ring.node.opacity = follow(lambda s, c=(c0 + c1) / 2: (1 - S.KEPT) * S.drawn(s, c)); scene.add(ring)
else:
    def classes(name, r):
        "the picture in a few colours: a mesh for each, of the cells that have it"
        z = np.load(f"s4/classes_{name}.npz"); lab, rgb = z["lab"], z["rgb"]; h, w = lab.shape; lo, la = np.meshgrid(np.linspace(-180, 180, w + 1), np.linspace(90, -90, h + 1)); V = S.geo(lo, la, r).reshape(-1, 3); i = np.arange((h + 1) * (w + 1)).reshape(h + 1, w + 1); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1); out = []
        for k in range(len(rgb)):
            f = q[lab == k]
            if len(f): use, g = np.unique(f, return_inverse=True); g = g.reshape(-1, 4); out.append(P.Mesh(V[use], np.concatenate([g[:, [0, 1, 2]], g[:, [0, 2, 3]]]), normals=V[use] / r, color=tuple(rgb[k]), roughness=.9, casts_shadows=False, key=f"{name}{k}"))
        return out
    for m in classes("photo", 1.): scene.add(m)
    for m in classes("draw", 1.0015): m.node.emission = tuple(.55 * c for c in m.node.base_color); m.node.opacity = follow(lambda s: (1 - S.KEPT) * S.smooth(4.0, 5.6, s)); scene.add(m)

# -- the air --------------------------------------------------------------------------------------
if not AIR:                                                                      # thin shells, one in another: the edge is seen through more of them
    for k, (h, o) in enumerate([(.004, .05), (.008, .04), (.012, .035), (.016, .03), (.021, .02)]): shell = P.Sphere(radius=1 + h, color="#5b9dff", roughness=1., casts_shadows=False); shell.node.opacity = o; scene.add(shell)

# -- the wind ------------------------------------------------------------------------------------
Z = np.load("s4/paths.npz"); n, m = Z["p"].shape[:2]; pick = np.sort(np.random.default_rng(3).permutation(n)[:THREADS]); born, life, luck = (Z[k][pick] for k in ("born", "life", "luck")); H = 1.0012 + (Z["top"][pick].astype(float) * 5 + 2) / 6371; Q = Z["p"][pick] * H[..., None]; TAIL, PARTS = 1.35, int(E("PARTS", "8"))
going = follow(S.wind)
if COPIES and THREADS:
    paths = P.Rows(place=Q.reshape(-1, 3))                                        # every place of every thread, in one table
    k = np.repeat(np.arange(len(pick)), PARTS); j = np.tile(np.arange(PARTS), len(pick)); speed = Z["v"][pick].mean(1)[k]
    def where(r, back):
        x = X.minimum(X.maximum((t - r.born - TAIL * back), 0) * 12, m - 1.01); i = X.floor(x); f = x - i; a, b = paths[r.first + i].place, paths[r.first + i + 1].place; return [a[q] * (1 - f) + b[q] * f for q in range(3)]
    def place(r): a, b = where(r, 1 - r.part / PARTS), where(r, 1 - (r.part + 1) / PARTS); return tuple((a[q] + b[q]) / 2 for q in range(3))
    def turn(r):
        a, b = where(r, 1 - r.part / PARTS), where(r, 1 - (r.part + 1) / PARTS); d = [b[q] - a[q] for q in range(3)]; l = X.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + 1e-14); d = [c / l for c in d]; w = X.sqrt(X.maximum(2 + 2 * d[2], 1e-9)); return (-d[1] / w, d[0] / w, 0 * w, w / 2)          # from z to d
    def size(r):
        a, b = where(r, 1 - r.part / PARTS), where(r, 1 - (r.part + 1) / PARTS); l = X.sqrt(sum((b[q] - a[q]) ** 2 for q in range(3)) + 1e-14); age = t - r.born; on = X.minimum(X.maximum(X.minimum(age / .6, (r.life - age) / .7), 0), 1) * X.where(r.luck < going, 1, 0); wide = px * (.5 + .9 * (r.part + 1) / PARTS) * r.bold * on; return (wide, wide, l * 1.04)
    rows = P.Rows(first=(k * m).astype(float), part=j.astype(float), born=born[k], life=life[k], luck=luck[k], bold=np.where(luck[k] < .2, 1.6, 1.0), power=(.05 + .95 * ((j + 1) / PARTS) ** 2.2) * np.clip((speed - 2.5) / 11, .05, 2.) ** 1.5 * np.where(luck[k] < .13, 1.9, .62) * 1.6, warm=np.clip((speed - 5) / 12, 0, 1), place=place, turn=turn, size=size)
    def one(r): c = P.Cylinder(radius=.5, height=1, color="#000000", roughness=1.); c.node.emission = tuple((a * (1 - r.warm) + b * r.warm) * r.power for a, b in zip((.70, .82, 1.), (1., .86, .62))); return c
    scene.add(P.Copies(one, rows))
elif THREADS:
    # no copies here, nothing from data can bend and no formula reads a table: a book of meshes, one for each second frame, each shown in its turn
    BOOK = int(E("BOOK", "2")); PTS = 8
    for f0 in range(0, int(5.4 * S.FPS), BOOK):
        s0 = f0 / S.FPS; age = s0 - born; on = np.clip(np.minimum(age / .6, (life - age) / .7), 0, 1) * (luck < S.wind(s0)); k = np.flatnonzero(on > .02)
        if not len(k): continue
        s = np.linspace(0, 1, PTS)[None]; x = np.clip((age[k][:, None] - TAIL * (1 - s)) * 12, 0, m - 1.01); i = x.astype(int); f = (x - i)[..., None]; p = Q[k[:, None], i] * (1 - f) + Q[k[:, None], i + 1] * f; d = np.gradient(p, axis=1) + 1e-9; eye, R, foc = S.axes(s0); side = np.cross(d, p - eye); side /= np.linalg.norm(side, axis=2, keepdims=True); w = np.linalg.norm(p - eye, axis=2) * 36 / foc / 1920 * .85 * s * on[k][:, None] * np.where(luck[k] < .2, 1.6, 1.)[:, None]
        V = np.stack([p + side * w[..., None], p - side * w[..., None]], 2).reshape(-1, 3); a = np.arange(len(k))[:, None] * PTS * 2 + np.arange(PTS - 1)[None] * 2; F = np.stack([a, a + 1, a + 3, a, a + 3, a + 2], -1).reshape(-1, 3); show = follow(lambda q, f0=f0: float(f0 <= round(q * S.FPS * 2) / 2 < f0 + BOOK))
        scene.add(glow(P.Mesh(V, F, color="#000000", roughness=1., double_sided=True, casts_shadows=False, key=f"wind{f0}"), PALE, .7, show))

# -- lines ----------------------------------------------------------------------------------------
draw = follow(lambda s: S.flat(s)); no = follow(lambda s: S.noon(s), 4)
def rises(lon):
    k = ((-lon) % 360) / 15; k = k - 24 if k > 17 else k; start = 2.15 + .062 * abs(k)
    def st(u): x = X.minimum(X.maximum((t - start - .30 * u) / .75, 0), 1); return 1 - (1 - x) ** 3 + .20 * X.sin(math.pi * x) * (1 - x)
    return st, follow(lambda s: S.smooth(0, .4, s - start))
for k in range(24):
    lon = -15. * k; st, cm = rises(lon); top = 88 - (11 if k % 6 else 6) * draw; line = P.Curve3D(lambda u, lon=lon, st=st: ball(lon, u * top, 1 + .046 * st(u)), t_range=(0, 1), thickness=px * .7, color="#000000", roughness=1., casts_shadows=False, samples=64)
    past = follow(lambda s, lon=lon: S.flat(s) * S.smooth(0, 4, lon - S.noon(s)) * (S.KINGSTON < lon <= 0)); near = follow(lambda s, lon=lon: math.exp(-(((lon - S.noon(s) + 180) % 360 - 180) / 3.2) ** 2)); b = .75 - .57 * draw; scene.add(glow(line, [(p * b * (1 - past) + g * .62 * past) for p, g in zip(PALE, GOLD)], 1., cm * (1 - near) * (1 - (.72 if -260 < lon < -100 else 0) * follow(S.rush))))
st, cm = rises(0.)
def hand(lon, thick, color, power, on, rim=1.10): return glow(P.Curve3D(lambda u: ball(lon, 90 - u * 89.99, 1 + .05 * st(1 - u) + (rim - 1) * draw * X.maximum(u - .8, 0) / .2), t_range=(0, 1), thickness=px * thick, color="#000000", roughness=1., casts_shadows=False, samples=96), color, power, on)
scene.add(hand(no, 1.6 + .6 * draw, GOLD, 2.6, cm, S.RIM - .05)); left = follow(lambda s: S.smooth(S.LEAVE - .05, S.LEAVE + .3, s)); scene.add(hand(0., 1.3, IVORY, 1.15, left, 1.035))
far = follow(S.sailed); poly = np.polynomial.chebyshev.Chebyshev.fit(np.linspace(-1, 1, 400), np.zeros(400), 1) and np.polynomial.chebyshev.chebfit(np.linspace(-1, 1, 400), S.track(np.linspace(0, 1, 400)), 15).T
def on_track(u, w=1.0):
    "the voyage as a polynomial, since a surface's formula reads no table"
    x = 2 * u - 1; out = []
    for c in poly:
        a, b = 0., 0.
        for k in c[:0:-1]: a, b = float(k) + 2 * x * a - b, a
        out.append((float(c[0]) + x * a - b) * w)
    return tuple(out)
scene.add(glow(P.Curve3D(lambda u: on_track(u * far, 1.003 + .036 * draw), t_range=(0, 1), thickness=px * 1.5, color="#000000", roughness=1., casts_shadows=False, samples=200), GOLD, 3.2 - 2.2 * draw))
ship = P.Sphere(radius=1, color="#000000", roughness=1., casts_shadows=False); ship.node.translation = on_track(far, 1.0035 + .036 * draw); ship.node.scale = (px * 4,) * 3; scene.add(glow(ship, (1., .86, .62), 9 - 5 * draw))
rim = follow(lambda s: S.smooth(S.LEAVE, S.LEAVE + .25, s)); low = X.minimum(no, -.01); scene.add(glow(P.Curve3D(lambda u: ball(low * u, 0., S.RIM), t_range=(0, 1), thickness=px * .75, color="#000000", roughness=1., casts_shadows=False, samples=96), IVORY, .75, rim))
star = P.Sphere(radius=1, color="#000000", roughness=1., casts_shadows=False); star.node.translation = ball(no, 0., S.RIM); star.node.scale = (px * 8 * follow(lambda s: S.smooth(5.4, 6., s)) + 1e-6,) * 3; scene.add(glow(star, (1., .66, .22), 7))
sl = P.ParametricSurface(lambda u, v: ball(low * u, v * 86, 1.047), u_range=(0, 1), v_range=(0, 1), resolution=(64, 24), color="#000000", roughness=1., casts_shadows=False); scene.add(glow(sl, GOLD, .42, .15 * rim))

# -- stars: tiny balls far away, all in one mesh --------------------------------------------------
if E("STARS", "1") == "1":
    z = np.load("s4/stars.npz"); d, mag = z["d"], z["mag"]; k = mag < 4.2; d, mag = d[k], mag[k]; a = P.Sphere(radius=1).node.mesh if False else None; oct_ = np.array([(1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)], float); face = np.array([(0, 2, 4), (2, 1, 4), (1, 3, 4), (3, 0, 4), (2, 0, 5), (1, 2, 5), (3, 1, 5), (0, 3, 5)]); r = 300 * 36 / 40 / 1920 * np.clip(.7 + .5 * np.minimum(10 ** (-.4 * (mag - 1)), 4) ** .4, .7, 1.6)
    V = (d[:, None] * 300 + oct_[None] * r[:, None, None]).reshape(-1, 3); F = (face[None] + 6 * np.arange(len(d))[:, None, None]).reshape(-1, 3); g = glow(P.Mesh(V, F, color="#000000", roughness=1., casts_shadows=False, key="stars"), (.9, .95, 1.), .9); w = Group(g.node, key="sky"); a = follow(lambda s: -math.radians(15 * (S.GST0 + (S.gmt(s) - 12) * 1.0027)) / 2); w.rotation = (0., 0., X.sin(a), X.cos(a)); scene.add(P.Mobject(w))

# -- words, lying in the plane of the equator, up towards London -------------------------------------
if E("TYPE", "1") == "1":
    first = float(S.LEAVE)
    def words(s, x, y, size, face, color, on, side=None):
        w = P.Text(s, font=f"s4/{face}.ttf" if hasattr(P, "Font") else "Noto Serif", font_size=48, color=srgb(color)); k = size / w.height if side is None else side; w.scale(k); w.move_to((0, 0, 0)); half, tall = w.width / 2, w.height; card = P.InWorld(w); card.node.rotation = (0., 0., -math.sin(math.pi / 4), math.cos(math.pi / 4)); cx = x if s == "London" else x + half; card.node.translation = (y + tall / 2, -cx, 0.); w.set_opacity(on); scene.add(card); return k
    text, disp = "LibreCaslonText-Regular", "LibreCaslonDisplay-Regular"; ease = lambda a: follow(lambda s: S.smooth(a, a + .3, s)); L1 = S.REACH
    words("London", *S.LONDON[:2], .066, text, IVORY, ease(S.when(-14.))); words("Kingston, Jamaica", *S.SHIP[:2], .079, text, IVORY, ease(L1 - .12))
    nn = P.Text("noon", font="Noto Serif", slant=P.ITALIC, font_size=48, color=srgb((1., .72, .38))); nn.scale(.05 / nn.height); nn.move_to((0, 0, 0)); half, tall = nn.width / 2, nn.height; nn.set_opacity(follow(lambda s: .9 * S.smooth(5.75, 6.05, s) * (1 - S.smooth(S.when(-28.), S.when(-42.), s))))
    def rides(s): a = math.radians(float(S.noon(s))); r = S.RIM + .072; return (r * math.cos(a) - .030 + tall / 2, r * math.sin(a) - .10 * S.smooth(0, .9, -a), 0.)
    card = P.InWorld(nn); card.node.rotation = (0., 0., -math.sin(math.pi / 4), math.cos(math.pi / 4)); card.node.translation = tuple(follow(rides)); scene.add(card)
    # hours step, degrees run with the hand: a card for each reading, shown while it is true (`S.reading`)
    seen = [S.reading(f / S.FPS) for f in range(S.N)]
    for n_, (spot, size, face, color) in enumerate(((S.COUNT, .19, disp, (1., .72, .38)), (S.DEGREES, .086, text, IVORY))):
        for s in dict.fromkeys(r[n_] for r in seen): s and words(s, *spot[:2], size, face, color, follow(lambda q, s=s, n_=n_: float(seen[min(int(q * S.FPS + 1e-6), S.N - 1)][n_] == s), 8))

if AIR: scene.camera.add_effects(P.ShaderEffect("shot4_air.slang", "Air", **{k: v for k, v in dict(eye=tuple(follow(lambda s: S.camera(s)[0])), right=tuple(follow(lambda s: S.axes(s)[1][:, 0])), up=tuple(follow(lambda s: S.axes(s)[1][:, 1])), back=tuple(follow(lambda s: S.axes(s)[1][:, 2])), sun=tuple(follow(lambda s: S.sun(s))), lens=follow(lambda s: 18 / S.camera(s)[3] / (P.config.frame_width / 2)), amount=follow(S.air)).items()}))
scene.wait(T_END)
if __name__ == "__main__": P.run(scene)
