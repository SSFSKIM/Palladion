"""The bay of shot 5: headlands, forest, village, boats, the plants in front, all from numbers, all simplified on purpose. Metres, Z up, the camera near the
origin looks along +Y. Nothing here has a colour: every material writes what it IS (a kind, its own coordinates, a flow, the group's light) and the
painter (shot5_paint) decides what that looks like. The `photo` material set is at the end."""
import bpy, math, os
import numpy as np
import kit
from kit import lathe, tube, empty, link
from shot1_sea import sstep, fnoise, vnoise
F = np.float32; A = np.asarray
KIND = dict(ground=1, bush=2, frond=3, trunk=4, wall=5, roof=6, window=7, wood=8, hull=9, spar=10, sail=11, pennant=12, boat=13, leaf=14, bark=15, flower=16, rock=17, far=18, crew=19)
SUN = A((75., 300., 140.))                                        # the painter's sun: inside the bay, not at infinity, so that both shores are lit from between them

# -- the land --------------------------------------------------------------------------------------
LEFT = A([(-66, 20), (-64, 70), (-65, 110), (-60, 135), (-46, 160), (-33, 185), (-25, 212), (-24, 240), (-17, 268), (-3, 292), (5, 309), (-3, 338), (-30, 420), (-60, 540), (-480, 540), (-480, 20)], float)
RIGHT = A([(47, 196), (50, 180), (61, 167), (74, 158), (84, 140), (93, 118), (420, 100), (420, 380), (110, 330), (62, 240)], float) + A([9., 0])
def inside(poly, x, y):
    "signed distance to a closed outline, positive inside"
    d = np.full(x.shape, 1e18); s = np.zeros(x.shape, bool)
    for a, b in zip(poly, np.roll(poly, -1, 0)):
        e = b - a; w = np.stack([x - a[0], y - a[1]], -1); t = np.clip((w @ e) / (e @ e), 0, 1); q = w - t[..., None] * e; d = np.minimum(d, (q * q).sum(-1))
        c1 = (y >= a[1]) != (y >= b[1]); xi = a[0] + (y - a[1]) * e[0] / (e[1] if abs(e[1]) > 1e-9 else 1e-9); s ^= c1 & (x < xi)
    return np.sqrt(d) * np.where(s, 1, -1)

def hill(x, y, c, r, h, steep=.0, turn=0., ribs=.05, seed=0, k=7.):
    "a designed hill: steep=0 a round swell, 1 a table with cliffs whose face stands in buttresses"
    dx, dy = x - c[0], y - c[1]; ca, sa = math.cos(turn), math.sin(turn); u, v = (ca * dx + sa * dy) / r[0], (-sa * dx + ca * dy) / r[1]; q = np.hypot(u, v)
    an = np.arctan2(v, u); rib = np.abs(fnoise(an * k + 31, an * 0 + seed + .5, 7 + seed, 2)) - .3; q = q + ribs * rib * sstep(.3, .9, q); inn = .82 * steep
    return h * (1 - sstep(inn, 1., q)) * (1 - .22 * np.clip(q, 0, 1) ** 2)

def height(x, y):
    "the ground above the water; below -1 under it"
    x, y = A(x, float), A(y, float); n = fnoise(x / 46., y / 46., 3, 4); m = fnoise(x / 13., y / 13., 4, 3); d = inside(LEFT, x, y) + 2.2 * m
    body = np.maximum.reduce([hill(x, y, (-215, 350), (170, 190), 128, .15, 0, .03, 1), hill(x, y, (-128, 338), (70, 84), 96, .80, .1, .12, 2, 6.), hill(x, y, (-92, 285), (62, 58), 52, .35, 0, .10, 5, 6.),
                              hill(x, y, (-40, 303), (40, 33), 45, .84, .25, .14, 3, 5.), hill(x, y, (-14, 303), (17, 14), 17, .8, 0, .2, 4, 4.), hill(x, y, (-150, 200), (100, 110), 58, .1, 0, .03, 6), hill(x, y, (-120, 80), (60, 90), 22, .1, 0, .03, 9)])
    cliffy = sstep(238, 268, y); base = np.where(d > 0, 1.5 + 3.4 * sstep(0, 5, d) * (.35 + .65 * cliffy) + .055 * np.clip(d, 0, 200), -3 + np.clip(d, -6, 0) * .5)
    left = np.where(d > -8, base + body * sstep(-1 + 2 * (1 - cliffy) * 6, 6 + (1 - cliffy) * 62, d) * (1 + .13 * n) + 1.6 * m * sstep(20, 60, d), -9)
    d = inside(RIGHT, x, y) + 1.8 * m; body = np.maximum.reduce([hill(x, y, (159, 215), (92, 74), 44, .55, 0, .12, 11), hill(x, y, (91, 193), (27, 25), 17, .72, .3, .2, 12, 5.), hill(x, y, (69, 192), (13, 13), 8, .7, 0, .25, 13, 4.), hill(x, y, (113, 142), (24, 22), 17, .7, 0, .22, 14, 5.)])
    right = np.where(d > -8, np.where(d > 0, .8 + 2. * sstep(0, 4, d), -3 + np.clip(d, -6, 0) * .5) + body * sstep(-1, 7, d) * (1 + .15 * n) + .8 * m * sstep(8, 30, d), -9); return np.maximum(left, right)

FAR = [dict(y=(560, 830), x=(-420, 330), step=6., hills=[((-150, 700), (230, 110), 108, .3), ((10, 720), (120, 90), 58, .5), ((110, 760), (110, 60), 34, .4), ((-300, 700), (200, 110), 150, .2)]),
       dict(y=(900, 1240), x=(-260, 760), step=9., hills=[((330, 1070), (240, 120), 128, .45), ((150, 1090), (170, 110), 84, .4), ((560, 1070), (220, 120), 96, .4), ((-60, 1100), (170, 110), 60, .4)]),
       dict(y=(1500, 2100), x=(-700, 1300), step=16., hills=[((90, 1800), (330, 200), 176, .3), ((480, 1830), (300, 190), 216, .4), ((820, 1800), (330, 200), 170, .3), ((-250, 1800), (330, 200), 210, .3)])]
def far_height(k, x, y):
    q = FAR[k]; n = fnoise(x / 90. + k * 9, y / 90., 21 + k, 4); return np.maximum.reduce([hill(x, y, c, r, h, st, 0, .06, 30 + i + 5 * k) for i, (c, r, h, st) in enumerate(q["hills"])]) * (1 + .22 * n) - 2

def sun_at(P): L = SUN - P; return L / np.linalg.norm(L, axis=-1, keepdims=True)
def slope(fn, x, y, e=2.): gx, gy = (fn(x + e, y) - fn(x - e, y)) / (2 * e), (fn(x, y + e) - fn(x, y - e)) / (2 * e); n = np.stack([-gx, -gy, np.ones_like(gx)], -1); return n / np.linalg.norm(n, axis=-1, keepdims=True)
def group_light(fn, x, y, e=14.):
    "what the big form gets from the sun, without its small bumps: a painter lights the hill first and the tree afterwards"
    n = slope(fn, x, y, e); z = fn(x, y) + 5; P = np.stack([x, y, z], -1); L = sun_at(P); lit = np.clip((n * L).sum(-1), 0, 1); sh = np.ones(x.shape)
    for s in np.geomspace(12, 260, 14): q = P + L * s; sh = np.minimum(sh, sstep(-10, 4, q[..., 2] - fn(q[..., 0], q[..., 1])))
    return lit * sh

def cut(Q, faces): return faces[(Q[faces][:, :, 2] > -.35).any(1)]
def sheet(name, fn, x0, x1, y0, y1, step, mat, tone=True):
    "ground as a sheet cut at the water, so that the mirrored camera looks out from under it"
    xs, ys = np.arange(x0, x1 + step, step), np.arange(y0, y1 + step, step); X, Y = np.meshgrid(xs, ys); Z = fn(X, Y); P = np.stack([X, Y, np.maximum(Z, -.4)], -1); r, c = X.shape; i = np.arange(r * c).reshape(r, c)
    q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4); q = q[(Z.ravel()[q] > -.35).any(1)]; n = slope(fn, X, Y, step); down = np.stack([n[..., 0] * n[..., 2], n[..., 1] * n[..., 2], -(1 - n[..., 2] ** 2)], -1)
    return raw(name, P.reshape(-1, 3), q, mat, flow=down.reshape(-1, 3), data=np.stack([group_light(fn, X, Y, max(14, step * 2)), X * 0, X * 0], -1).reshape(-1, 3) if tone else None)

def raw(name, P, faces, mat, flow=None, data=None, smooth=True, parent=None):
    "a mesh from arrays; `faces` (n, 3) or (n, 4) or a list; per point: flow (which way the brush goes), data (u, v, lot)"
    me = bpy.data.meshes.new(name); P = A(P, F)
    if isinstance(faces, np.ndarray):
        k = faces.shape[1]; used = np.unique(faces); m = np.zeros(len(P), np.int32); m[used] = np.arange(len(used)); faces = m[faces]; P = P[used]; flow = None if flow is None else A(flow, F)[used]; data = None if data is None else A(data, F)[used]
        me.vertices.add(len(P)); me.vertices.foreach_set("co", P.ravel()); me.loops.add(faces.size); me.loops.foreach_set("vertex_index", faces.ravel().astype(np.int32)); me.polygons.add(len(faces)); me.polygons.foreach_set("loop_start", np.arange(0, faces.size, k, dtype=np.int32)); me.update()
    else: me.from_pydata([tuple(p) for p in P.tolist()], [], faces); me.update()
    me.polygons.foreach_set("use_smooth", np.full(len(me.polygons), smooth)); give(me, flow, data); o = bpy.data.objects.new(name, me); link(o, parent)
    if mat is not None: me.materials.append(getattr(mat, "m", mat))
    return o

def give(me, flow=None, data=None):
    for k, v in (("flow", flow), ("data", data)):
        if v is None: continue
        a = me.attributes.get(k) or me.attributes.new(k, "FLOAT_VECTOR", "POINT"); a.data.foreach_set("vector", A(v, F).ravel())

# -- plants ----------------------------------------------------------------------------------------
def frond(L, rise, droop, w, teeth, lean=0., notch=.35, seed=0):
    "one frond in its own plane (x out, z up): a rib that rises, then hangs; leaflets as few broad pointed blades. -> P, faces, flow, (u, v)"
    r = np.random.default_rng(seed); s = np.linspace(0, 1, teeth + 1); an = rise - (rise + droop) * s ** 1.25; dx, dz = np.cos(an) * L / teeth, np.sin(an) * L / teeth; x = np.concatenate([[0], np.cumsum(dx[:-1])]); z = np.concatenate([[0], np.cumsum(dz[:-1])]); y = lean * L * s ** 2
    R = np.stack([x, y, z], -1); T = np.gradient(R, axis=0); T /= np.linalg.norm(T, axis=1)[:, None]; W = w * np.sin(np.pi * np.clip(.10 + .90 * s, 0, 1)) ** .7 * (1 - .25 * s); P, Q, fl, uv = [], [], [], []
    for side in (-1, 1):
        for i in range(teeth):
            a, b = R[i], R[i + 1]; g = T[i]; wd = .5 * (W[i] + W[i + 1]) * r.uniform(.85, 1.15); n = np.array([-g[2], 0, g[0]]); out = np.array([0, side, 0]) * .80 + g * .75 - n * .42 * (1 + s[i]); out /= np.linalg.norm(out); tip = (a + b) / 2 + out * wd * 1.25 + g * L / teeth * .3
            mid = b + (tip - b) * .55 + n * .05 * wd; k = len(P); P += [a, b, mid, tip, a + (tip - a) * .5 + n * .08 * wd]; Q += [(k, k + 1, k + 2, k + 4), (k + 4, k + 2, k + 3)]; fl += [g, g, out, out, out]; uv += [(s[i], 0), (s[i + 1], 0), (s[i + 1], .6 * side), (s[i], side), (s[i], .5 * side)]
    return A(P), Q, A(fl), A(uv, float)

def palm(seed, H=11., teeth=6, sway=(0., 0.), n=None, L=4.6, w=1.15, trunk=.26, sides=6, lean=None):
    "a palm: leaning ringed trunk, 14 to 20 fronds in three whorls (young ones up, grown ones out, old ones hanging). sway: the crown's push by the wind, and the fronds' own beat"
    r = np.random.default_rng(seed); n = n or int(r.integers(14, 19)); la = r.uniform(0, 6.28); ln = r.uniform(.10, .30) if lean is None else lean; s = np.linspace(0, 1, 9); C = np.stack([np.cos(la) * ln * H * s ** 1.7 + sway[0] * s ** 2, np.sin(la) * ln * H * s ** 1.7, H * s * (1 - .05 * ln * s)], -1)
    P, Q, fl, d = [], [], [], []; rad = trunk * (1.5 - .75 * s ** .5); rad[0] *= 1.3
    for i in range(len(s)):
        for j in range(sides): a = 6.2832 * j / sides; P.append(C[i] + rad[i] * A([math.cos(a), math.sin(a), 0])); fl.append(A([-math.sin(a), math.cos(a), .15])); d.append((-1 - s[i], j / sides, 0))
    for i in range(len(s) - 1):
        for j in range(sides): Q.append((i * sides + j, i * sides + (j + 1) % sides, (i + 1) * sides + (j + 1) % sides, (i + 1) * sides + j))
    top = C[-1]; nt = len(Q)
    for i in range(n):
        q = i / n; az = i * 2.39996 + r.uniform(-.25, .25); wh = (.95, .55, .15)[min(int(q * 3), 2)] if n > 5 else .5; gust = sway[1] * math.sin(i * 1.7 + seed); rise = wh + r.uniform(-.15, .15) + .10 * gust; dr = 1.15 + .45 * q + r.uniform(-.2, .2) - .10 * gust + .10 * sway[0] * math.cos(az)
        p, f, g, uv = frond(L * r.uniform(.85, 1.12), rise, dr, w * r.uniform(.9, 1.1), teeth, r.uniform(-.12, .12) + .05 * sway[1], seed=seed * 50 + i); c, s_ = math.cos(az), math.sin(az); R = A([[c, -s_, 0], [s_, c, 0], [0, 0, 1.]]); k = len(P); P += list(p @ R.T + top); fl += list(g @ R.T); lot = r.uniform(); d += [(u, v, lot) for u, v in uv]; Q += [tuple(a + k for a in t) for t in f]
    return A(P), Q, A(fl), A(d), nt

def palm_mesh(name, mats, **kw):
    P, Q, fl, d, nt = palm(**kw); me = bpy.data.meshes.new(name); me.from_pydata([tuple(p) for p in P.tolist()], [], Q); me.update(); give(me, fl, d); [me.materials.append(m.m) for m in mats]; me.polygons.foreach_set("material_index", (np.arange(len(Q)) < nt).astype(np.int32)); me.polygons.foreach_set("use_smooth", np.arange(len(Q)) < nt); return me

def bush_mesh(name, mat, seed, lobes=4, leaves=0):
    "a clump of canopy: a few swells, no leaf; the leaves are the brush's"
    r = np.random.default_rng(seed); import bmesh; bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=3, radius=1); me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free(); P = np.empty(len(me.vertices) * 3, F); me.vertices.foreach_get("co", P); P = P.reshape(-1, 3); c = r.normal(size=(lobes + 3, 3)); c[:, 2] = np.abs(c[:, 2]) * .8; c /= np.linalg.norm(c, axis=1)[:, None]
    k = np.max(np.exp(-6 * (1 - P @ c.T)) * r.uniform(.25, .5, len(c)), 1); P = P * (.72 + k)[:, None]; P[:, 2] = P[:, 2] * .82 - .05; me.vertices.foreach_set("co", P.astype(F).ravel()); me.update(); out = P / np.linalg.norm(P, axis=1)[:, None]
    if leaves:                                                                 # for the photographic variant: a crowd of leaves over a dark core
        j = r.integers(0, len(P), leaves); c = P[j] * r.uniform(.88, 1.12, (leaves, 1)); n = out[j] + r.normal(size=(leaves, 3)) * .7; n /= np.linalg.norm(n, axis=1)[:, None]; a = np.cross(n, r.normal(size=(leaves, 3))); a /= np.linalg.norm(a, axis=1)[:, None]; b = np.cross(n, a); s = r.uniform(.05, .13, (leaves, 1)); V = np.concatenate([P * .86, c - a * s * 1.8, c + b * s * .7, c + a * s * 1.8, c - b * s * .7]); m = len(P); q = np.empty(len(me.polygons) * 3, np.int32); me.polygons.foreach_get("vertices", q); k = np.arange(leaves); fs = [tuple(x) for x in q.reshape(-1, 3).tolist()] + [tuple(x) for x in np.stack([m + k, m + leaves + k, m + 2 * leaves + k, m + 3 * leaves + k], 1).tolist()]
        me = bpy.data.meshes.new(name + "-leaves"); me.from_pydata([tuple(p) for p in V.tolist()], [], fs); me.update(); me.materials.append(mat.m); return me
    give(me, out * .8 + A([0, 0, -.45]), np.zeros_like(P)); me.polygons.foreach_set("use_smooth", np.ones(len(me.polygons), bool)); me.materials.append(mat.m); return me

def scatter(v, M, fn, box, step, dens, seed=0):
    "jittered places on the ground: x, y, z, and who grows there by `dens(x, y, z, n)` 0..1"
    r = np.random.default_rng(seed); xs, ys = np.arange(box[0], box[1], step), np.arange(box[2], box[3], step); X, Y = np.meshgrid(xs, ys); X = (X + r.uniform(-.48, .48, X.shape) * step).ravel(); Y = (Y + r.uniform(-.48, .48, Y.shape) * step).ravel(); Z = fn(X, Y); n = slope(fn, X, Y, 3.); k = r.uniform(size=X.shape) < dens(X, Y, Z, n); return X[k], Y[k], Z[k], n[k]

def forest(v, M, wind):
    "instances: bushes for the mass, palms for the rhythm. The palms share 12 meshes (4 plants x 3 phases of the wind), bent anew on twos"
    s = v.spec.get("palms", 1.); r = np.random.default_rng(12); bush = [bush_mesh(f"bush{i}", M["bush"], i, 4, 1500 if v.spec.get("photo") and not v.spec.get("flat") else 0) for i in range(4)]; spec = [dict(seed=i, H=(9.5, 12.5, 11., 14.)[i], teeth=6 if i != 1 else 5, L=(4.4, 4.9, 5.2, 4.7)[i]) for i in range(4)]
    P = [[palm_mesh(f"palm{i}{j}", (M["frond"], M["trunk"]), **spec[i]) for j in range(3)] for i in range(4)]; village = lambda x, y: sstep(74, 62, inside(LEFT, x, y)) * sstep(118, 128, y) * sstep(232, 222, y); clump = lambda x, y, k=0: fnoise(x / 24 + k, y / 24, 71 + k, 2); coll = bpy.data.collections.new("forest"); bpy.context.scene.collection.children.link(coll)
    shore = lambda x, y: np.maximum(inside(LEFT, x, y), inside(RIGHT, x, y))
    def put(me, x, y, z, k, size, tone, tilt=0.):
        o = bpy.data.objects.new(me.name, me); o.location = (x, y, z); o.scale = (size * k[0], size * k[0], size * k[1]); o.rotation_euler = (tilt * k[2], tilt * k[3], k[4] * 6.283); o.color = (float(np.clip(tone, 0, 1)), k[4], 0, 1); coll.objects.link(o); return o
    kk = lambda: (r.uniform(.85, 1.18), r.uniform(.8, 1.15), r.normal(), r.normal(), r.uniform()); n = 0
    if v.on("scatter"):
        for fn, box in ((height, (-300, 12, 112, 420)), (height, (46, 200, 108, 290))):
            x, y, z, nn = scatter(v, M, fn, box, 3.7, lambda x, y, z, n: (z > 2.2) * sstep(.42, .62, n[..., 2]) * sstep(2, 7, shore(x, y)) * (1 - .80 * village(x, y)), 5); g = group_light(fn, x, y) + .10 * clump(x, y, 3)
            for i in range(len(x)): put(bush[int(r.integers(4))], x[i], y[i], z[i] - .3, kk(), r.uniform(1.9, 3.7) * (1.12 if y[i] > 260 else .92), g[i], .2)
            m = len(x); x, y, z, nn = scatter(v, M, fn, box, 5.6, lambda x, y, z, n: (z > 1.8) * sstep(.46, .66, n[..., 2]) * sstep(2, 5, shore(x, y)) * np.clip(.42 + 1.1 * clump(x, y), .04, .95) * (1 - .72 * village(x, y)), 6); g = group_light(fn, x, y) + .10 * clump(x, y, 3)
            for i in range(len(x)): a = int(r.integers(4)); b = int((x[i] * .021 + y[i] * .013) * 3) % 3; put(P[a][b], x[i], y[i], z[i] - .4, kk(), r.uniform(.78, 1.12), g[i] + .16, .05)
            n += m + len(x)
        for j, q in enumerate(FAR):                                             # far hills: palms along the ridge as a fringe, larger than they are
            fn = lambda x, y, j=j: far_height(j, x, y); big = (1.25, 1.7, 2.1)[j]; st = (11., 17., 30.)[j]
            x, y, z, nn = scatter(v, M, fn, (*q["x"], *q["y"]), st, lambda x, y, z, n: (z > 14) * np.clip(.35 + 1.2 * clump(x / (1 + j), y / (1 + j)), .05, .9) * sstep(.30, .02, (fn(x, y + 30 + 15 * j) - z) / 30 * 0 + np.abs(n[..., 1])) * sstep(.5, .7, n[..., 2]), 9 + j)
            for i in range(len(x)): put(P[int(r.integers(4))][int(r.integers(3))], x[i], y[i], z[i] - .5, kk(), big * r.uniform(.8, 1.15), .5, .05)
            n += len(x)
    else:                                                                       # a few big trees on smooth hills
        for x, y, h in ((-60, 250, 1.6), (-95, 230, 1.8), (-48, 292, 1.5), (-120, 300, 2.), (-85, 300, 1.7), (74, 188, 1.3), (92, 200, 1.5), (110, 160, 1.2), (-70, 180, 1.5)): put(P[n % 4][0], x, y, float(height(x, y)) - .4, kk(), h, .5); n += 1
    def bend(t):
        "the slow wind: the crowns lean and come back late, each phase on its own"
        tw = math.floor(t * 12 + 1e-6) / 12 if v.on("twos") else t
        for i in range(4):
            for j in range(3):
                a = tw * 1.25 + j * 2.1 + i * .7; pw = .28 + .16 * math.sin(a * .7 + 1); sw = (pw * (1 + .5 * math.sin(a)) * wind, wind * math.sin(a * 1.6)); p, _, fl, d, _ = palm(**spec[i], sway=sw); me = P[i][j]; me.vertices.foreach_set("co", p.astype(F).ravel()); me.update()
    print("forest:", n, "plants"); return bend

# -- the village -----------------------------------------------------------------------------------
def boxy(name, parts, parent, at, turn):
    for nm, P, Q, mat, fl in parts: o = raw(name + nm, P, Q, mat, fl, None, False, parent); o.location = at; o.rotation_euler = (0, 0, turn)

def house(M, i, at, turn, w, d, h, roof=1.9, hip=.35, over=.45, wins=(), door=True, lean=0.):
    "walls that lean in a little, a low hipped roof with a deep eave, windows as lit patches in a frame. Front is -y"
    r = np.random.default_rng(100 + i); x, y = w / 2, d / 2; b = .10; base = -4.; wallP = [(-x - b, -y - b, base), (x + b, -y - b, base), (x + b, y + b, base), (-x - b, y + b, base), (-x + b, -y + b, h), (x - b, -y + b, h + lean), (x - b, y - b, h + lean), (-x + b, y - b, h)]; wq = [(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    X, Y = x + over, y + over; hp = max(X * hip, .3) if w > d else max(Y * hip, .3); e = .18
    if w >= d: rP = [(-X, -Y, h - e), (X, -Y, h - e + lean), (X, Y, h - e + lean), (-X, Y, h - e), (-X + hp * 1.6, 0, h + roof), (X - hp * 1.6, 0, h + roof + lean)]; rq = [(0, 1, 5, 4), (1, 2, 5), (2, 3, 4, 5), (3, 0, 4), (3, 2, 1, 0)]
    else: rP = [(-X, -Y, h - e), (X, -Y, h - e + lean), (X, Y, h - e + lean), (-X, Y, h - e), (0, -Y + hp * 1.6, h + roof), (0, Y - hp * 1.6, h + roof)]; rq = [(0, 1, 4), (1, 2, 5, 4), (2, 3, 5), (3, 0, 4, 5), (3, 2, 1, 0)]
    g = empty(f"house{i}", at); g.rotation_euler = (0, 0, turn); boxy(f"h{i}", [("w", wallP, wq, M["wall"], [(0, 0, -1)] * 8), ("r", rP, rq, M["roof"], [(0, -1, -.5)] * 6)], g, (0, 0, 0), 0)
    P, Q, D = [], [], []
    def win(cx, cz, ww, hh, side=0, lit=1.):
        k = len(P); q = [(cx - ww / 2, cz - hh / 2), (cx + ww / 2, cz - hh / 2), (cx + ww / 2, cz + hh / 2), (cx - ww / 2, cz + hh / 2)]; lean_ = lambda z: b * (1 - 2 * (z - base) / (h - base))
        for a, z in q: P.append((a, -y - lean_(z) - .05, z) if side == 0 else (side * (x + lean_(z) + .05), a, z)); D.append(((a - cx) / ww + .5, (z - cz) / hh + .5, lit))
        Q.append((k, k + 1, k + 2, k + 3))
    for q in wins: win(*q)
    if P: raw(f"win{i}", P, Q, M["window"], [(0, 0, 1)] * len(P), D, False, g)
    return g

def village(v, M):
    "fourteen houses in two rows and a church, set by hand as a silhouette: low, low, high, low"
    zz = lambda x, y: float(height(x, y)); H = []; r = np.random.default_rng(4); W = lambda n, w, z, hh=1.15, ww=.8, lit=(1,): [((-.5 + (i + .5) / n) * w * .92, z, ww, hh, 0, lit[i % len(lit)]) for i in range(n)]
    rows = [(-63, 140, 7.5, 6, 3.4, .55), (-55.5, 151, 8.5, 6.5, 5.6, .62), (-48, 163, 7, 6, 3.3, .66), (-43, 173, 9.5, 7, 6., .72), (-35, 188, 8, 6, 3.5, .75), (-31.5, 201, 7, 6, 5.2, .85), (-28, 214, 6.5, 5.5, 3.2, .9)]
    for i, (x, y, w, d, h, tn) in enumerate(rows): H.append(house(M, i, (x - 5.5, y + 2, max(zz(x - 5.5, y + 2), 1.8) - .2), tn, w, d, h, 1.7 + .1 * (i % 3), wins=(W(3, w, 1.5, 1.3, .85, (1, .8, 0)) + W(3, w, 4.2, 1.1, .75, (0, 1, .9)) if h > 5 else W(3, w, 1.6, 1.25, .9, (1, 0, .9))) + [(-d * .2, 1.6, .8, 1.1, 1, .8)]))
    for i, (x, y, w, d, h, tn) in enumerate([(-79, 158, 8, 6, 3.6, .5), (-70, 170, 8.5, 6.5, 4.8, .5), (-63, 181, 7, 6, 3.4, .7), (-45, 217, 6.5, 5.5, 3.3, .8), (-84, 185, 7, 6, 3.4, .5)]): H.append(house(M, 20 + i, (x, y, zz(x, y) + .2), tn, w, d, h, 1.6, wins=W(2, w, 1.9, 1.2, .85, (1, .7)) + (W(2, w, 3.9, .9, .7, (0, 1)) if h > 4.5 else [])))
    x, y = -52, 200; z = zz(x, y) + .3; g = house(M, 40, (x, y, z), .62, 13, 7, 5.4, 2.6, .05, wins=[(a, 2.9, .8, 2.1, 0, 1.) for a in (-4, -1.4, 1.2)]); tw = empty("tower", (5.2, -2.6, 0), g); tw.scale = (1.15, 1.15, 1.22)       # the church
    s = 1.9; raw("tw", [(-s, -s, -3), (s, -s, -3), (s, s, -3), (-s, s, -3), (-s * .9, -s * .9, 11.6), (s * .9, -s * .9, 11.6), (s * .9, s * .9, 11.6), (-s * .9, s * .9, 11.6)], [(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7)], M["wall"], [(0, 0, -1)] * 8, None, False, tw)
    lathe("cornice", [(0, 11.5), (2.75, 11.5), (2.75, 11.9), (0, 11.95)], 4, M["wall"], tw, (0, 0, 0), 10).rotation_euler = (0, 0, math.pi / 4); lathe("dome", [(2.0, 11.9), (1.95, 12.6), (1.6, 13.4), (1.0, 14.0), (.3, 14.35), (.12, 14.9), (.05, 16.2), (0, 16.2)], 16, M["roof"], tw)
    P, D = [], []; [P.extend([(a, -s * .93 - .06, b), (a + 1.3, -s * .93 - .06, b), (a + 1.3, -s * .92 - .06, b + c), (a, -s * .92 - .06, b + c)]) or D.extend([(0, 0, l), (1, 0, l), (1, 1, l), (0, 1, l)]) for a, b, c, l in ((-.65, 8.4, 2.1, 1.), (-.4, 4.6, 1.2, .0))]; raw("belfry", P, [(0, 1, 2, 3), (4, 5, 6, 7)], M["window"], [(0, 0, 1)] * 8, D, False, tw)
    q = LEFT[3:8] + A([1.2, -.8]); q = A(kit.path([(i, p) for i, p in enumerate(q)], 0)) if False else q; P, Q = [], []                            # the quay: a wall along the water
    for i, p in enumerate(q): P += [(p[0], p[1], -.4), (p[0], p[1], 1.55), (p[0] - 6, p[1] + 3.6, 1.6)]
    for i in range(len(q) - 1): a = 3 * i; Q += [(a, a + 3, a + 4, a + 1), (a + 1, a + 4, a + 5, a + 2)]
    raw("quay", P, Q, M["wall"], [(1, 1, 0)] * len(P), None, False)
    for i in range(len(q) - 1):
        n = int(np.linalg.norm(q[i + 1] - q[i]) / 5.5)
        for j in range(n): p = q[i] + (q[i + 1] - q[i]) * (j + .5) / n; tube("post", [(p[0] + .5, p[1] - .4, -.4), (p[0] + .5 + r.uniform(-.1, .1), p[1] - .4, 2.3 + r.uniform(-.3, .5))], .17, M["wood"], None, 1)
    a, b = A([-45., 158.5]), A([-29, 149.]); P = [(*a, 1.35), (*b, 1.35), (b[0] + 1.1, b[1] + 1.9, 1.35), (a[0] + 1.1, a[1] + 1.9, 1.35)]; P += [(x, y, 1.05) for x, y, z in P]; raw("jetty", P, [(0, 1, 2, 3), (0, 4, 5, 1), (1, 5, 6, 2)], M["wood"], [(*(b - a) / 19, 0)] * 8, None, False)
    for j in range(7):
        for k in (0, 1): p = a + (b - a) * (j + .4) / 7 + A([1.1, 1.9]) * k; tube("pile", [(*p, -.4), (*p, 1.9 + .5 * ((j + k) % 2))], .15, M["wood"], None, 1)
    return H

def boat(M, name, L=6.5, mast=6.):
    "a fishing boat, bow to +x: a strip of ribs, a mast, an oar"
    g = empty(name); s = np.linspace(-1, 1, 13); w = 1.05 * (1 - np.abs(s) ** 2.4) ** .8 * (1 - .15 * s); z1 = .62 + .55 * np.abs(s) ** 2.5 + .12 * s; P, Q, fl = [], [], []
    for i in range(13):
        x = s[i] * L / 2 * (1 + .04 * z1[i]); P += [(x * .9, 0, -.1), (x * .97, -w[i] * .75, .15), (x, -w[i], z1[i]), (x * .98, -w[i] * .8, z1[i] - .06), (x * .9, 0, .12), (x * .98, w[i] * .8, z1[i] - .06), (x, w[i], z1[i]), (x * .97, w[i] * .75, .15)]; fl += [(1, 0, 0)] * 8
    for i in range(12):
        for j in range(8): a, b = i * 8 + j, i * 8 + (j + 1) % 8; Q.append((a, a + 8, b + 8, b))
    raw(name + "h", P, Q, M["boat"], fl, None, False, g)
    if mast: tube(name + "m", [(.5, 0, .1), (.35, .05, mast)], .085, M["wood"], g, 1); tube(name + "y", [(-1.7, 0, mast * .42), (2.0, .1, mast * .8)], .13, M["wood"], g, 1)
    return g

def boats(v, M, frames):
    for i, (x, y, tn, L, m) in enumerate([(-24, 133, .35, 8.5, 7.5), (-35.5, 146, 2.7, 7., 0), (-17, 171, -.25, 8., 7.), (-15, 203, .2, 7., 6.), (-44, 140, .9, 7., 6.5)]):
        g = boat(M, f"boat{i}", L, m); kit.animate(g, lambda f, i=i, x=x, y=y, tn=tn: {"loc": (x, y, .06 * math.sin(two(v, f) * 1.3 + i * 2)), "rot": (.035 * math.sin(two(v, f) * 1.05 + i), .015 * math.sin(two(v, f) * 1.4 + 3 * i), tn + .02 * math.sin(two(v, f) * .5 + i))}, frames)

def two(v, f): "drawn on twos: the time of the pose this frame holds"; return (math.floor((f + 1e-6) / 2) * 2 if v.on("twos") else f) / 24

# -- in front --------------------------------------------------------------------------------------
def big_leaf(L, w, az, rise, droop, twist=0., seed=0, n=14, tears=3):
    "a banana leaf as a painter cuts it: one broad arched blade folded along the rib, torn in a few places"
    r = np.random.default_rng(seed); s = np.linspace(0, 1, n); an = rise - (rise + droop) * s ** 1.4; x = np.concatenate([[0], np.cumsum(np.cos(an[:-1]) * L / (n - 1))]); z = np.concatenate([[0], np.cumsum(np.sin(an[:-1]) * L / (n - 1))]); W = w * np.clip(np.sin(np.pi * np.clip(s * .93 + .05, 0, 1)), 0, 1) ** .62 * (1 - .15 * s); W[0] = .06 * w
    P, fl, d, Q = [], [], [], []; ts = r.integers(3, n - 2, tears); sd = r.integers(0, 2, tears) * 2 - 1; ca, sa = math.cos(az), math.sin(az)
    for i in range(n):
        g = np.array([math.cos(an[i]), 0, math.sin(an[i])]); up = np.array([-g[2], 0, g[0]]); a = twist * s[i]
        for k, q in enumerate((-1, -.5, 0, .5, 1)):
            ww = W[i] * (1 - (.45 if any(ts[j] == i and sd[j] * q > .6 for j in range(tears)) else 0)); p = np.array([x[i], 0, z[i]]) + np.array([0, 1, 0]) * q * ww * math.cos(a) + up * (abs(q) * ww * .34 - .22 * ww * q * q + q * ww * math.sin(a)); P.append((ca * p[0] - sa * p[1], sa * p[0] + ca * p[1], p[2])); e = g * .8 + np.array([0, 1, 0]) * np.sign(q) * .6 * (q != 0); fl.append((ca * e[0] - sa * e[1], sa * e[0] + ca * e[1], e[2])); d.append((s[i], q, r.uniform() if k == 0 and i == 0 else d[0][2]))
    for i in range(n - 1):
        for k in range(4): Q.append((5 * i + k, 5 * i + k + 1, 5 * i + k + 6, 5 * i + k + 5))
    return A(P), Q, A(fl), A(d)

def front(v, M, frames):
    "the frame in the frame: a leaning palm, broad leaves, two rocks, hibiscus. It bends in the wind by its own formula, on twos"
    parts = []; r = np.random.default_rng(8)
    for i, (x, y, z, L, w, az, ri, dr) in enumerate([
        (-13.5, 21, .4, 7.5, 1.15, .15, .9, .75), (-13.8, 20, -.2, 7., 1.2, -.15, .55, .75), (-11.5, 20, -.6, 6.5, 1.1, .35, .75, .9), (-14, 19, .6, 7., 1.1, .8, 1.15, .5), (-9.6, 20, -1.2, 5.6, 1.0, .05, .75, 1.0), (-8.6, 19, -1.7, 5.2, 1., -.35, .6, .95), (-7.2, 20.5, -1.6, 5.2, .95, .4, .85, .95), (-12, 18, -.8, 6., 1.1, -.5, .5, .8), (-5.6, 20, -2., 4.6, .9, -.1, .7, 1.1), (-4.2, 21, -2.1, 4.2, .85, .5, .85, 1.1), (-15, 22, 2.2, 6.5, 1.1, .3, 1.1, .6),]):
        z = z + 6.2; w = w * 1.55; o = raw(f"leaf{i}", *big_leaf(L, w, az, ri, dr, 0, i)[:2], M["leaf"], *big_leaf(L, w, az, ri, dr, 0, i)[2:]); tw = r.uniform(-.5, .5); parts.append((o, dict(L=L, w=w, az=az, rise=ri, droop=dr, twist=tw, seed=i), A([x, y, z]), r.uniform(0, 6)))
        o.location = (x, y, z)
    C = A(kit.path([(0, (-13.5, 26, -4.)), (.4, (-11.6, 26, 5.)), (.75, (-8.6, 26, 12.4)), (1, (-5.6, 26, 17.6))], 0)); pts = [kit.path([(0, (-14.2, 26, -4.)), (.4, (-12.2, 26, 5.)), (.75, (-9.0, 26, 12.6)), (1, (-5.4, 26, 18.6))], s) for s in np.linspace(0, 1, 40)]
    n = 40; P, fl, d, Q = [], [], [], []; k = 14
    for i, p in enumerate(pts):                                                  # rings that step out like stacked collars
        for sub, rr in ((0, 1.), (1, 1.045)):
            for j in range(k): a = 6.2832 * j / k; R = (.80 - .22 * i / n) * rr * (1 + .03 * math.sin(3 * a + i)); q = p + A([math.cos(a) * R, math.sin(a) * R, (sub * .80) * .55 + .08 * math.sin(a * 2 + i * 1.7)]); P.append(q); fl.append((-math.sin(a), math.cos(a), .1)); d.append((i / n, j / k, (i * .618) % 1))
    for i in range(2 * n - 1):
        for j in range(k): Q.append((i * k + j, i * k + (j + 1) % k, (i + 1) * k + (j + 1) % k, (i + 1) * k + j))
    raw("fg-trunk", P, Q, M["bark"], fl, d, False); top = A(pts[-1]) + A([0, 0, .3]); crown = []
    for i in range(13):
        az = [-.35, .1, -.9, .55, -1.5, 1.2, 2.4, 3.0, -2.2, -2.9, 1.8, -.1, .3][i]; q = dict(L=[9.5, 9., 8.6, 9., 8.4, 8.6, 9., 9., 8.5, 9., 8., 7.4, 7.][i], rise=[.45, .55, .4, .5, .35, .4, .5, .55, .4, .5, .9, .2, .1][i], droop=[1.45, 1.25, 1.5, 1.3, 1.5, 1.3, 1.3, 1.45, 1.45, 1.3, .9, 1.7, 1.75][i], w=1.5, teeth=9, lean=.0, seed=900 + i)
        p, f, g, uv = frond(**q); o = raw(f"fg-frond{i}", p, f, M["frond"], g, np.concatenate([uv, np.full((len(uv), 1), (i * .618) % 1)], 1), False); o.color = (.55, (i * .37) % 1, 1, 1); crown.append((o, q, az, r.uniform(0, 6)))
    flowers = []
    for i, (x, y, z, s, a) in enumerate([(-10.9, 17.6, .55, .72, .35), (-7.3, 17.4, -1.0, .62, -.2), (-12.9, 17.2, -1.0, .5, .1)]):
        P, Q, fl, d = [], [], [], []; z = z + 6.2
        for j in range(5):
            b = 6.2832 * j / 5 + a; e = A([math.cos(b), 0, math.sin(b)]); t = A([-math.sin(b), 0, math.cos(b)]); o_ = A([0, -1., .25]); m = len(P); pr = [(0, 0, 0), (.45, -.32, .22), (.95, -.40, .10), (1.12, -.05, -.10), (1.0, .36, .12), (.45, .34, .30), (.6, 0, .28)]; P += [e * u * s + t * w_ * s * 1.05 + o_ * h * s for u, w_, h in pr]; Q += [(m, m + 1, m + 6), (m + 1, m + 2, m + 6), (m + 2, m + 3, m + 6), (m + 3, m + 4, m + 6), (m + 4, m + 5, m + 6), (m + 5, m, m + 6)]; fl += [e] * 7; d += [(u, w_, j / 5) for u, w_, h in pr]
        o = raw(f"flower{i}", P, Q, M["flower"], fl, d, False); o.location = (x, y, z); g = tube(f"stamen{i}", [(0, 0, 0), (.1 * s, -.6 * s, .12 * s), (.25 * s, -1.0 * s, .4 * s)], .05 * s, M["window"], o, 1); flowers.append((o, i))
    for i, (x, y, z, s) in enumerate([(-9.0, 25.5, -4.6, 3.1), (-4.6, 24.5, -5.4, 2.3), (-14.5, 26.5, -3.6, 3.3), (14.2, 25, -4.9, 2.5)]): rock(M, f"fg-rock{i}", (x, y, z + 5.0), s, 60 + i, 1.5)
    def move(t):
        for o, q, at, ph in parts: a = .06 * math.sin(t * 1.5 + ph) + .03 * math.sin(t * 2.9 + 2 * ph); p = big_leaf(**{**q, "rise": q["rise"] + a, "droop": q["droop"] + .8 * a, "twist": q["twist"] + a})[0]; o.data.vertices.foreach_set("co", p.astype(F).ravel()); o.data.update()
        for o, q, az, ph in crown:
            a = .05 * math.sin(t * 1.3 + ph) + .03 * math.sin(t * 2.3 + 2 * ph); p = frond(**{**q, "rise": q["rise"] + a, "droop": q["droop"] - 1.2 * a, "lean": .03 * math.sin(t * 1.1 + ph)})[0]; c, s = math.cos(az), math.sin(az); p = p @ A([[c, -s, 0], [s, c, 0], [0, 0, 1.]]).T + top; o.data.vertices.foreach_set("co", p.astype(F).ravel()); o.data.update()
            f = o.data.attributes.get("flow0")
        for o, i in flowers: o.rotation_euler = (.05 * math.sin(t * 1.4 + i), 0, .06 * math.sin(t * 1.9 + 2 * i))
    for o, q, az, ph in crown: _, _, g, _ = frond(**q); c, s = math.cos(az), math.sin(az); give(o.data, g @ A([[c, -s, 0], [s, c, 0], [0, 0, 1.]]).T)
    return move

def rock(M, name, at, s, seed, squash=.8):
    "a boulder of few planes: a sphere cut by a dozen planes"
    import bmesh; r = np.random.default_rng(seed); bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=4, radius=1); me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free(); P = np.empty(len(me.vertices) * 3, F); me.vertices.foreach_get("co", P); P = P.reshape(-1, 3).astype(float); N = r.normal(size=(13, 3)); N[:, 2] = np.abs(N[:, 2]) * .9; N /= np.linalg.norm(N, axis=1)[:, None]
    for n, d in zip(N, r.uniform(.52, .86, 13)): k = P @ n; P -= np.clip(k - d, 0, None)[:, None] * n
    P = P * A([1.25, 1, squash]) * s; me.vertices.foreach_set("co", P.astype(F).ravel()); me.update(); me.set_sharp_from_angle(angle=.35); o = bpy.data.objects.new(name, me); link(o); o.location = at; o.rotation_euler = (0, 0, r.uniform(0, 6)); give(me, np.tile(A([.3, .1, -1.]), (len(P), 1)), np.zeros_like(P)); me.materials.append(M["rock"].m); return o

def shore_rocks(v, M):
    r = np.random.default_rng(31); n = 0
    for poly, m, lo in ((LEFT[7:12], 26, 1.2), (RIGHT[:6], 24, 1.)):
        for i in range(m): k = r.uniform(0, len(poly) - 1.001); j = int(k); p = poly[j] + (poly[j + 1] - poly[j]) * (k - j) + r.normal(size=2) * 1.6; s = lo + 3.0 * r.uniform() ** 2.5; rock(M, f"rock{n}", (*p, r.uniform(-.2, .35) * s), s, 200 + n, .7); n += 1

def land(v, M):
    s = 1. if v.on("scatter") else 1.
    sheet("left", height, -330, 16, 60, 470, 1.6, M["ground"]); sheet("right", height, 40, 240, 100, 330, 1.4, M["ground"])
    for j, q in enumerate(FAR): sheet(f"far{j}", lambda x, y, j=j: far_height(j, x, y), *q["x"], *q["y"], q["step"], M["far"])
    shore_rocks(v, M)
