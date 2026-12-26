"""Shot 1, the storm, in Palladion itself. The models and their motion are the target's own arrays (shot1_engine_data.py); all else is said here.
    python3 shot1_engine.py --out out/x --build          FR=176 | 128-176, DATA=dir, STEP=1 (every so many grid points of the sea)
1 unit = 1 m. Scene time 0 is the first frame of FR. The light is the target's: Blender's watts are lumens, exposure = -log2(1.2) makes the two alike."""
import json, math, os
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group, Light                                             # CORE: no lamp in P
E = os.environ.get; on = lambda k, d="1": E(k, d) == "1"; num = lambda k, d: float(E(k, str(d)))
DATA = E("DATA", "data/shot1-stills"); FPS = 24; S = "shot1_engine.slang"
a, *b = E("FR", "176").split("-"); FR = list(range(int(a), int(b[0]) + 1)) if b else [int(a)]; N = len(FR); STEP = int(E("STEP", "1"))
Z = [np.load(f"{DATA}/f{f:04d}.npz") for f in FR]; SH = np.load(f"{DATA}/ship.npz"); SJ = json.load(open(f"{DATA}/ship.json")); I0 = SJ["frames"].index(FR[0]); t = X.time(); smooth = lambda a, b, x: (lambda q: q * q * (3 - 2 * q))(min(max((x - a) / (b - a), 0), 1))
D, (GLOW, ACAM) = SH["D"], SH["glow"]; WIND = math.atan2(D[1], D[0])

def quarter(key, cut=slice(None)):
    "samples a quarter of a frame apart, over the whole take"
    rows = np.concatenate([z[key][:4] for z in Z] + [Z[-1][key][4:]]).astype(float); return rows[:, cut]
def follow(v):
    v = np.asarray(v, float).reshape(len(v), -1); tb = X.SampledTable(0, (len(v) - 1) / 4 / FPS, v); r = [X.sampled(tb, t, i) for i in range(v.shape[1])]; return r[0] if len(r) == 1 else tuple(r)
def level(q):
    q = q.copy()
    for i in range(1, len(q)): q[i] = q[i] if q[i] @ q[i - 1] > 0 else -q[i]
    return q
def srgb(c): c = np.clip(np.asarray(c, float), 0, 1); return np.where(c <= .0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - .055)

scene = P.Scene(fps=FPS, background="#000000", camera=P.Camera(near=.5, far=9000.)); cam = scene.camera
c = quarter("cam"); cam.set(look_at=(0, 0, 0), distance=8, fov=.5); cam.node.translation = follow(c[:, :3]); cam.node.rotation = follow(level(c[:, 3:7])); cam.node.vertical_fov = follow(2 * np.arctan(18 / c[:, 7] * 9 / 16)); cam.node.exposure = -math.log2(1.2) - num("STOPS", .5)     # CORE: a free place, roll, exposure
eye = c[:, :3]; focus = quarter("cam", slice(8, 9))[:, 0]; fl = quarter("flash"); sheet, cloud = fl[:, 0], fl[:, 1]; secs = np.array([FR[0] / FPS + i / 96 for i in range(len(eye))])
fo = Z[0]["focus"]; mid = np.array([WIND - math.atan2(*(z["focus"] - z["cam"][0, :3])[1::-1]) for z in Z]); mid = np.repeat(mid, 4)[: len(eye)]; mid = np.pad(mid, (0, len(eye) - len(mid)), mode="edge")
AIR = {"eye": follow(eye), "ship": follow(focus + 8), "middle": follow(mid), "veil": follow(1 + 1.1 * sheet + .8 * cloud), "wind": WIND, "amount": num("HAZE", 1)}
tx = np.load(f"{DATA}/../s1tex.npz"); alpha = lambda a: np.concatenate([a, np.full(a.shape[:2] + (1,), 255, np.uint8)], -1); SKYT = {"still": alpha(tx["sky"]), "inside": alpha(tx["flash"]), "behind": alpha(tx["flash2"])}
def shared(prefix, d): return {f"{prefix}_{k}": v for k, v in d.items()}
SKY = {**SKYT, "tops": tuple(map(float, tx["tops"])), "flashes": (follow(cloud), follow(sheet), follow(secs * .0022)), "wind": WIND}
smp = P.ShaderSampler(); mir = P.ShaderSampler(wrap="edge")
def made(name, **k):
    vals = dict(k)
    if name in ("Water", "Soaked", "Plain", "Canvas"): vals.update(shared("air", AIR))
    if name in ("Water", "Dome"): vals.update(shared("sky", SKY))
    return P.ShaderMaterial(S, name, values=vals)

# -- the lamps ------------------------------------------------------------------------------------
glow_to = np.array([math.cos(GLOW) * .97, math.sin(GLOW) * .97, .24]); glow_to /= np.linalg.norm(glow_to); RIGHT = SH["RIGHT"]; bolt_to = D * .55 + RIGHT * .62 + np.array([0, 0, .62]); bolt_to = bolt_to / np.linalg.norm(bolt_to)
SUNC = np.array([.55, 1., .84]); SUNLUX = .9 * num("AFTER", .22)
def sun(to, wide, color, lux): l = Light(kind="directional", color=tuple(color), angular_size=wide, casts_shadows=True); l.translation = tuple(to * 100); l.aim((0, 0, 0)); l.illuminance = lux; scene.add(P.Mobject(l)); return l
sun(glow_to, math.radians(24), SUNC, SUNLUX)
if cloud.max() > .002: sun(bolt_to, .12, (.86, .84, 1.), follow(2.2 * cloud))
sky = Light(kind="sky", color=(.026, .042, .047), horizon=(.036, .060, .064), ground=(.004, .010, .012), casts_shadows=on("SKYSHADE")); sky.illuminance = follow(math.pi * num("SKY", 1) * (1 + 3 * sheet + 2 * cloud)); scene.add(P.Mobject(sky))
if on("FILL", "0"): fill = Light(kind="fill", color=(.6, 1., .9)); fill.illuminance = num("FILLUX", .02); scene.add(P.Mobject(fill))

# -- the sky, on a ball far away ---------------------------------------------------------------------
dome = P.Sphere(radius=4000, material=made("Dome", eye=AIR["eye"], smooth=mir), casts_shadows=False).shift(tuple(map(float, eye[0]))); dome.node.double_sided = True; scene.add(dome)

# -- the sea: a formula surface whose formula reads the frame's own points from a table, moved on by their speed -----------------
def window(node, i): node.visible = X.where(X.logical_and(t * FPS >= i - .5 if i else X.lift(True), t * FPS < i + .5 if i < N - 1 else X.lift(True)), 1., 0.) if N > 1 else 1.
lampP = SH["lamp"]; ship_pose = quarter("ship"); place, turn = follow(ship_pose[:, :3]), follow(level(ship_pose[:, 3:7]))
def rot(q): x, y, z, w = q; return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
WL = .9; lamp_world = np.array([p[:3] + rot(p[3:7]) @ (lampP - [0, 0, WL]) for p in ship_pose]); flick = np.repeat(SH["flick"][I0:I0 + N], 4); flick = np.pad(flick, (0, len(eye) - len(flick)), mode="edge"); WATTS = 2600 * 1.7; LC = np.array([1., .42, .13]); lamp_I = follow(np.outer(flick, LC * WATTS / (4 * math.pi)))
through = follow(np.array([1.9 + 1.2 * smooth(2.5, 7.5, s) + 4.5 * a + 1. * b for s, a, b in zip(secs, sheet, cloud)]) * num("THROUGH", 1))
def sea(i, z):
    A = z["P"][::-STEP, ::STEP].astype(float); V = z["V"][::-STEP, ::STEP].astype(float); G = np.stack([z[k][::-1] for k in ("foam", "air", "thin", "lace")], -1); H, W = A.shape[:2]
    top = 4_000_000 // W; cuts = list(range(0, H - 1, top)) + [H - 1]                                        # at most 4,194,240 points for a surface
    for y0, y1 in zip(cuts, cuts[1:]):
        h = y1 - y0 + 1; g = np.ascontiguousarray(G[y0 * STEP:y1 * STEP + 1, :(W - 1) * STEP + 1])                  # a picture covers a surface's own u and v from 0 to 1, whatever its u_range and v_range
        m = made("Water", grown=g, smooth=smp, glow=(math.cos(GLOW), math.sin(GLOW), 0.), open=num("OPEN", .5), through=through, mirror=num("MIRROR", 1.7), rough=num("ROUGH", 1.), lift=num("LIFT", .12), cells=(float(g.shape[1]), float(g.shape[0])), lamp=follow(lamp_world), lampLight=follow(np.outer(flick, np.array([1., .36, .085]) * 30 * 1.7 * math.pi * .26 ** 2 * num('SPARK', 5))))
        tb = X.SampledTable(0, h * W - 1, np.concatenate([A[y0:y1 + 1], V[y0:y1 + 1]], -1).reshape(-1, 6)); past = t - i / FPS
        def f(u, v, h=h, tb=tb):
            x, y = u * (W - 1), v * (h - 1); r = X.minimum(X.maximum(X.floor(y + 2e-3), 0), h - 2); q = y - r; one = lambda j, k: X.sampled(tb, r * W + x + k * W, j)
            return tuple(sum((one(j, k) + (one(j + 3, k) * past if N > 1 or on("BLUR") else 0)) * (1 - q if k == 0 else q) for k in (0, 1)) for j in range(3))
        s = P.ParametricSurface(f, u_range=(0, 1), v_range=(0, 1), resolution=(W - 1, h - 1), material=m, casts_shadows=on("SEASHADE")); window(s.node, i); scene.add(s)
if on("SEA"): [sea(i, z) for i, z in enumerate(Z)]

# -- the ship -------------------------------------------------------------------------------------
ship = Group(key="ship"); ship.translation, ship.rotation = place, turn; hull = Group(key="hull"); hull.translation = (0, 0, -WL); ship.add(hull)
TEX = f"{DATA}/../tex/dutch_ship_large_01_"; pic = lambda k: os.path.abspath(TEX + k + "_2k.png")
MATS = {"dutch_ship_large_01_hull": lambda: made("Soaked", look=pic("hull_diff"), rough=pic("hull_rough"), metal=pic("hull_metal"), bent=pic("hull_nor_gl"), smooth=P.ShaderSampler(wrap="repeat"), wet=(.75, .78, .82), gloss=num('GLOSS', 3.), bump=1., metals=0.),
        "dutch_ship_large_01_rigging": lambda: made("Soaked", look=pic("rigging_diff"), rough=pic("rigging_rough"), metal=pic("rigging_metal"), bent=pic("rigging_nor_gl"), smooth=P.ShaderSampler(wrap="repeat"), wet=(.75, .78, .82), gloss=num('GLOSS', 3.), bump=1., metals=0.),
        "dutch_ship_large_01_sails": lambda: made("Soaked", look=pic("sails_diff"), rough=pic("sails_rough"), metal=pic("hull_metal"), bent=pic("sails_nor_gl"), smooth=P.ShaderSampler(wrap="repeat"), wet=(.5, .52, .52), gloss=num('GLOSS', 1.6), bump=1., metals=0.)}
def flat(name): q = SJ["materials"][name]; return made("Plain", base=tuple(q["color"]), light=(0., 0., 0.), metal=q["metalness"], rough=q["roughness"])
mats = {}
def upright(n): n = n.copy(); n[(n ** 2).sum(1) < 1e-6] = (0, 0, 1); return n                  # one normal of no length and the whole mesh is refused
def mat(name):
    if name not in mats: mats[name] = MATS[name]() if name in MATS else made("Plain", base=(0., 0., 0.), light=follow(np.outer(flick, np.array([1., .36, .085]) * 30 * 1.7)), metal=0., rough=1.) if name == "lantern-light" else flat(name)
    return mats[name]
if on("SHIP"):
    byname = {}
    for k, q in SJ["parts"].items(): byname.setdefault((q["material"], q["moves"]), []).append(k)
    for (name, moves), keys in byname.items():
        for i in range(N if moves and N > 1 else 1):
            j = min(I0 + i, SH[keys[0] + ".v"].shape[0] - 1) if moves else 0; vs = [SH[k + ".v"][j if SH[k + ".v"].shape[0] > j else 0] for k in keys]; ns = [upright(SH[k + ".n"][j if SH[k + ".n"].shape[0] > j else 0].astype(float)) for k in keys]; uv = [SH[k + ".uv"] for k in keys]; off = np.cumsum([0] + [len(v) for v in vs]); F = np.concatenate([SH[k + ".f"].astype(int) + o for k, o in zip(keys, off)]); full = all(len(u) for u in uv)
            m = P.Mesh(np.concatenate(vs), F, normals=np.concatenate(ns), uvs=np.concatenate(uv) if full else None, material=mat(name), double_sided=True, casts_shadows=name != "lantern-light", key=f"{name}-{moves}-{i}"); (window(m.node, i) if moves else None); hull.add(m.node)
    canvas = made("Canvas", sun=tuple(glow_to), sunLight=tuple(SUNC * SUNLUX * num("SAILSUN", .2)), lamp=follow(lamp_world), lampLight=lamp_I, tint=(1., 1., 1.), through=.45, seams=1.); red = made("Canvas", sun=tuple(glow_to), sunLight=tuple(SUNC * SUNLUX * num("SAILSUN", .2)), lamp=follow(lamp_world), lampLight=lamp_I, tint=(.40, .075, .07), through=.5, seams=0.)
    for name, m in (("sail-main", canvas), ("sail-fore", canvas), ("pennant", red)):
        for i in range(N):
            p = SH[name + ".P"][I0 + i].astype(float); r, w = p.shape[:2]; k = np.arange(r * w).reshape(r, w); q = np.stack([k[:-1, :-1], k[:-1, 1:], k[1:, 1:], k[1:, :-1]], -1).reshape(-1, 4)
            if name != "pennant": torn = SH[name + ".torn"].ravel() > .5; q = q[torn[q].sum(1) < 2]                       # a material can't cut holes: the torn cells are left out of the mesh
            n = np.cross(np.gradient(p, axis=1), np.gradient(p, axis=0)); n += 1e-7 * np.array([0, 1., 0]); n /= np.linalg.norm(n, axis=-1, keepdims=True) + 1e-12; V_, U_ = np.mgrid[0:r, 0:w]; s = P.Mesh(p.reshape(-1, 3), np.concatenate([q[:, :3], q[:, [0, 2, 3]]]), normals=n.reshape(-1, 3), uvs=np.c_[U_.ravel() / (w - 1), 1 - V_.ravel() / (r - 1)], material=m, double_sided=True, key=f"{name}{i}"); window(s.node, i); hull.add(s.node)
    # the lantern: no lamp of a point or a ball, so three panels crossed at its place, each shining both ways
    if on("LANTERN"):
        for k, q in enumerate(((0, 0, 0, 1), (0, math.sqrt(.5), 0, math.sqrt(.5)), (math.sqrt(.5), 0, 0, math.sqrt(.5)))): l = Light(kind="rectangle", color=tuple(LC), size=(.45, .45), two_sided=True, casts_shadows=True); l.translation, l.rotation = tuple(map(float, lampP)), q; l.power = follow(flick * WATTS / 3 * num("LAMP", 1)); hull.add(l)
    scene.add(P.Mobject(ship))

# -- the spray: the target's own clear cards, each a picture at its depth -------------------------------------------
if on("SPRAY"):
    import dataclasses
    for i, z in enumerate(Z):
        im = z["spray"].astype(np.uint8); L, H, W = im.shape[:3]; X_, Y_, Z_ = z["axes"].astype(float); ey, k = z["eye"].astype(float), float(z["k"]); full = W / (W - 2 * 16.) * 1920
        for l in range(L):
            a = im[l, ..., 3]; hit = np.argwhere(a > 1)
            if not len(hit): continue
            y0, x0 = np.maximum(hit.min(0) - 2, 0); y1, x1 = np.minimum(hit.max(0) + 3, (H, W)); a = a[y0:y1, x0:x1]; col = (im[l, y0:y1, x0:x1, :3] / 255.) ** 2.2 * 4.; top = max(float(col[a > 1].max()), 1e-3); shine = np.concatenate([(srgb(col / top) * 255 + .5).astype(np.uint8), a[..., None]], -1); d = float(z["dep"][l]); kk = k * W / full if False else k * (W - 32) / 1920.
            at = lambda x, y: ey + Z_ * d + X_ * (x - W / 2) * d / kk + Y_ * (y - H / 2) * d / kk; q = np.array([at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1)])
            card = P.Mesh(q, [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], color=P.ImagePaint(np.ascontiguousarray(shine[::-1])), roughness=1., casts_shadows=False, key=f"spray{i}-{l}")
            own = next(m for m in card.node.maps if m.kind == "color"); card.node.base_color = (0., 0., 0.); card.node.maps = (*card.node.maps, dataclasses.replace(own, kind="emission", **({"alpha": False} if hasattr(own, "alpha") else {})))                   # CORE: light from a picture (15 of shot 4): black paint, whose alpha is the cover, and the same picture as light
            card.node.emission = (top,) * 3; window(card.node, i); scene.add(card)

# -- the lens: how far out of focus each place of the frame is, worked out from the same points ---------------------
def unfocus(z, i, w=320, h=180, most=12.):
    c = z["cam"][2].astype(float); R = rot(c[3:7]); k = c[7] / 36 * w; near = np.full(w * h, 1e9)
    def put(P_, grow):
        q = (P_ - c[:3]) @ R; d = -q[:, 2]; ok = d > 1; x, y = q[ok, 0] / d[ok] * k + w / 2, h / 2 - q[ok, 1] / d[ok] * k; d = d[ok]
        for ox in range(-grow, grow + 1):
            for oy in range(-grow, grow + 1): xi, yi = np.floor(x + ox).astype(int), np.floor(y + oy).astype(int); m = (xi >= 0) & (xi < w) & (yi >= 0) & (yi < h); np.minimum.at(near, yi[m] * w + xi[m], d[m])
    put(z["P"][:, ::3].reshape(-1, 3).astype(float), 0); put(z["P"][:, ::3].reshape(-1, 3).astype(float), 1) if False else None
    pose = z["ship"][2].astype(float); hullv = np.concatenate([SH[k_ + ".v"][0] for k_ in SJ["parts"]] + [SH[k_ + ".P"][I0 + i].reshape(-1, 3) for k_ in ("sail-main", "sail-fore", "pennant")]).astype(float) - [0, 0, WL]; put(hullv @ rot(pose[3:7]).T + pose[:3], 1)
    r = .16 * c[7] / 36 * 1920 * (1 / near - 1 / c[8]); return np.round(np.clip(.5019608 + r.reshape(h, w) / most / 2, 0, 1) * 255).astype(np.uint8)
if on("LENS"):
    cols = math.ceil(math.sqrt(N)); rws = math.ceil(N / cols); page = np.full((180 * rws, 320 * cols), 128, np.uint8)
    for i, z in enumerate(Z): page[180 * (i // cols):180 * (i // cols) + 180, 320 * (i % cols):320 * (i % cols) + 320] = unfocus(z, i)
    k = X.minimum(X.floor(t * FPS + .25), N - 1); row = X.floor(k / cols); scene.camera.add_effects(P.ShaderEffect(S, "Lens", far=np.repeat(page[..., None], 4, 2) | np.array([0, 0, 0, 255], np.uint8), smooth=smp, page=((k - row * cols) / cols, row / rws, 1. / cols, 1. / rws), most=12., reach=13., reach_unit="pixels"))

# -- the finish -----------------------------------------------------------------------------------
if on("FINISH"):
    G = lambda s, a, above, tint, white=0.: P.ShaderEffect(S, "Glow", sigma=s, share=a, above=above, tint=tint, white=white)
    scene.camera.add_effects(G(5., .10 * .40, 1., (1., 1., 1.)), G(22., .10 * .33, 1., (1., 1., 1.)), G(95., .10 * .27, 1., (1., 1., 1.)), G(8., .05, 1., (1., .22, .04), 1.), G(5., 1.2, 1., (1., .55, .25), 2.), G(24., 1.2, 1., (1., .50, .22), 2.), G(95., 1., 1., (1., .55, .3), 2.), P.ShaderEffect(S, "Finish", contrast=1.04, saturation=.86, vignette=.18, grain=.010, shadows=(.006, .011, .013), now=X.floor(t * FPS + .01) + FR[0]))
scene.wait(N / FPS)
P.run(scene)
