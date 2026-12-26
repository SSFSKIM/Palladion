"""Shot 2, the apprentice by candlelight, in Palladion itself. Models, acting and hair are the target's own arrays and baked pictures (shot2_engine_data.py); all light is said here.
    python3 shot2_engine.py --out out/x --build          FR=126 | 100-150
1 unit = 1 m; scene time 0 is the first frame of FR; Blender's watts are lumens."""
import json, math, os
import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group, Light                                             # CORE: no lamp in P
E = os.environ.get; on = lambda k, d="1": E(k, d) == "1"; num = lambda k, d: float(E(k, str(d)))
DATA = os.path.abspath(E("DATA2", "data/shot2")); TEX = os.path.abspath("data/tex2"); FPS = 24; S = "shot2_engine.slang"; A = np.asarray
a, *b = E("FR", "126").split("-"); FR = list(range(int(a), int(b[0]) + 1)) if b else [int(a)]; N = len(FR); t = X.time()
Z = [np.load(f"{DATA}/f{f:04d}.npz") for f in FR]; RG = np.load(f"{DATA}/rigid.npz"); BE = np.load(f"{DATA}/bends.npz"); ST = np.load(f"{DATA}/still.npz"); HA = np.load(f"{DATA}/hair.npz"); J = json.load(open(f"{DATA}/scene.json")); rt = RG["rt"]
row = np.concatenate([np.nonzero(np.abs(rt - f) < .9)[0][np.searchsorted(rt[np.abs(rt - f) < .9], f):][:4] for f in FR])

def follow(v):
    v = A(v, float).reshape(len(v), -1); v = np.concatenate([v, v[-1:]]); tb = X.SampledTable(0, (len(v) - 1) / 4 / FPS, v); r = [X.sampled(tb, t, i) if np.ptp(v[:, i]) > 1e-9 else float(v[0, i]) for i in range(v.shape[1])]; return r[0] if len(r) == 1 else tuple(r)
def level(q):
    q = q.copy()
    for i in range(1, len(q)): q[i] = q[i] if q[i] @ q[i - 1] > 0 else -q[i]
    return q
def rot(q): x, y, z, w = q; return A([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
def window(node, i): node.visible = X.where(X.logical_and(t * FPS >= i - .5 if i else X.lift(True), t * FPS < i + .5 if i < N - 1 else X.lift(True)), 1., 0.) if N > 1 else 1.
def upright(n): n = A(n, float).copy(); n[(n ** 2).sum(1) < 1e-6] = (0, 0, 1); return n
def unit(x): x = A(x, float); return x / np.linalg.norm(x, axis=-1, keepdims=True)
def srgb(c): c = np.clip(A(c, float), 0, 1); return np.where(c <= .0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - .055)
def posed(name, group): m = RG[name + ".m"][row]; group.translation, group.rotation, group.scale = follow(m[:, :3]), follow(level(m[:, 3:7])), follow(m[:, 7:10]); return group

scene = P.Scene(fps=FPS, background="#000000", camera=P.Camera(near=.05, far=60.)); cam = scene.camera
C = RG["cam"][row]; cam.set(look_at=(0, 0, 0), distance=1, fov=.5); cam.node.translation = follow(C[:, :3]); cam.node.rotation = follow(level(C[:, 3:7])); cam.node.vertical_fov = follow(2 * np.arctan(18 / C[:, 7] * 9 / 16)); cam.node.exposure = -math.log2(1.2) - num("STOPS", 0)

# -- lamps --------------------------------------------------------------------------------------------
L = {q["name"]: q for q in J["lamps"]}; LM = {k: RG["lamp:" + k][row] for k in L}; aim = lambda m: -rot(m[3:7])[:, 2]
def lamp(name, size, power, turn=None, two=False, shade=True):
    m = LM[name]; l = Light(kind="rectangle", color=tuple(L[name]["color"]), size=size, two_sided=two, casts_shadows=shade); l.translation = follow(m[:, :3]); l.rotation = follow(level(m[:, 3:7])) if turn is None else turn; l.power = follow(m[:, 10] * power); scene.add(P.Mobject(l))
if on("CANDLE"):                                                                    # a lamp of 7 mm all round: three panels crossed, each shining both ways
    for q in ((0, 0, 0, 1), (0, math.sqrt(.5), 0, math.sqrt(.5)), (math.sqrt(.5), 0, 0, math.sqrt(.5))): lamp("candle", (.018, .018), num("KEY", 1) / 3, q, True)
if on("ROOM"):
    lamp("embers", tuple(L["embers"]["size"]), num("EMBERS", 1)); lamp("shelf-lamp", (.035, .035), .25 * num("SHELF", .6)); lamp("skylight", tuple(L["skylight"]["size"]), num("SKYLIGHT", 1))
    m = LM["moonlight"][0]; sun = Light(kind="directional", color=tuple(L["moonlight"]["color"]), angular_size=max(L["moonlight"]["angle"], .01), casts_shadows=True); sun.rotation = tuple(m[3:7]); sun.illuminance = float(m[10]) * num("MOON", 1); scene.add(P.Mobject(sun))
if on("FILL"): fill = Light(kind="fill", color=(1., .346, .204)); fill.illuminance = math.pi * .0862 * num("FILLUX", 1); scene.add(P.Mobject(fill))
WARM = A(L["candle"]["color"]); candle_at = follow(LM["candle"][:, :3]); candle_I = follow(np.outer(LM["candle"][:, 10], WARM / (4 * math.pi)))
def hers():
    at, am, li = [], [], []
    for k, soft, cone in (("brass-back", .35, 0.), ("moon-rim", .25, 0.), ("hand-edge", .1, 1.), ("glint", .02, 1.)):
        m, q = LM[k], L[k]; d = np.stack([aim(x) for x in m]); I = m[:, 10] / (4 * math.pi if cone else math.pi); at.append((*follow(m[:, :3]), 1.)); am.append((*follow(d), math.cos(q["cone"] / 2) if cone else 0.)); li.append((*follow(np.outer(I, A(q["color"]) * (num("HERS", 1) if k != "glint" else num("GLINT", 1)))), soft))
    return dict(her_at=at, her_aim=am, her_light=li, candle=candle_at, candleLight=candle_I, skull=(*follow(np.stack([m[:3] + rot(m[3:7]) @ (A([0., -.03, 1.47]) * m[7:10]) for m in RG['head.m'][row]])), .085))
HERS = hers()

# -- what things are made of --------------------------------------------------------------------------
rep = P.ShaderSampler(wrap="repeat"); smp = P.ShaderSampler(); T = lambda n: f"{TEX}/{n}.png"; B = lambda n: f"{DATA}/skin-{n}.png"
def made(name, **k): return P.ShaderMaterial(S, name, values=k)
def brass(c, rough, tarnish=.6, size=1., stain=(.20, .095, .035), fill=.1, inner=1., flare=.13): return made("Brass", base=c, stain=stain, rough=rough, tarnish=tarnish, size=size, candle=candle_at, candleLight=candle_I, open=min(fill * num("BRASSFILL", 1), 1.), inner=inner * num("INNER", 1), flare=flare, heart=(-.089, -.513, .114))
def boxed(n, tint, scale, gloss=1.): return made("Boxed", open=num("ROOMFILL", .35), look=T(n + "_look"), orm=T(n + "_orm"), bent=T(n + "_bent"), smooth=rep, tint=tint, scale=scale, bump=num("BUMP", .6), gloss=gloss)
def lib(n): return made("Library", open=num("LIBFILL", .12), look=T(n + "_look"), orm=T(n + "_orm"), bent=T(n + "_bent"), smooth=rep)
def plain(c, rough, metal=0., light=(0., 0., 0.)): return made("Plain", base=tuple(map(float, c)), light=tuple(map(float, light)), metal=float(metal), rough=float(rough))
def cloth(n, tint, times, plain_, mixed, rough, bump, wrap): return made("Cloth", **HERS, look=T(n + "_look"), bent=T(n + "_bent"), smooth=rep, tint=tint, plain=plain_, times=times, bump=bump, mixed=mixed, rough=rough, wrap=wrap)
def skin(n, tile): return made("Skin", **HERS, look=B(n + "-diffuse"), rough=B(n + "-roughness"), bent=B(n + "-normal"), smooth=rep, slide=(tile, 0.), across=1. if n == "head" else .5, bump=num("PORES", .45), inside=num("INSIDE", 1), gain=tuple(num("SKIN", .94) * x for x in (1.03, .83, .70)))
MADE = {"bench": lambda: boxed("wood_table_worn", (.52, .36, .26), .8), "plaster": lambda: boxed("worn_plaster_wall", (.30, .25, .20), .5), "panel": lambda: boxed("dark_wooden_planks", (.42, .30, .22), .7),
        "linen": lambda: cloth("rough_linen", (.74, .58, .42), 5.5, (.42, .34, .245), .85, .85, .3 * num("CLOTHBUMP", 1), .3), "leather": lambda: cloth("brown_leather", (.42, .27, .19), 7., (.17, .085, .042), .8, .5, .6, .02), "MAT-rain.scarf": lambda: made("Cloth", **HERS, look=B("scarf-diffuse"), bent=T("rough_linen_bent"), smooth=rep, tint=(1., 1., 1.), plain=(0., 0., 0.), times=1., bump=0., mixed=1., rough=.65, wrap=.15),
        "MAT-rain.body~head": lambda: skin("head", 2.), "MAT-rain.body": lambda: skin("body", 0.), "wax": lambda: made("Wax", base=(.24, .115, .032), foot=.035, top=.155, power=follow(LM["candle"][:, 10] / 5.2 * num("WAX", 1)), flame=candle_at),
        "drum-brass": lambda: brass((.80, .53, .22), .24, inner=.07), "t-brass": lambda: brass((.80, .53, .22), .24), "stick": lambda: brass((.78, .50, .21), .2, .5, inner=.05, flare=0.), "brass": lambda: brass((.90, .67, .33), .2, .4, 4.), "perlage": lambda: brass((.92, .67, .33), .2, .3, 6.), "gilt.066": lambda: brass((.93, .66, .30), .34, .5, 6.), "ring-gilt": lambda: brass((.34, .19, .065), .55, .5), "brass_line": lambda: brass((.90, .67, .33), .2, .4, 4.), "ruby": lambda: plain((.30, .010, .022), .06, light=(.012, .0006, .001)), "teeth": lambda: plain((.62, .52, .40), .7), "gums": lambda: plain((.35, .08, .07), .7), "tongue": lambda: plain((.42, .10, .09), .7), "none": lambda: plain((.02, .02, .02), .5)}
for i in ("01", "02", "03"): MADE["brass_goblets_" + i] = lambda i=i: lib("brass_goblets_" + i)
for n in ("mantel_clock_01", "brass_pot_01", "vintage_grandfather_clock_01", "brass_vase_02", "ceramic_vase_01", "wicker_basket_01", "round_spectacles", "seadogs_compass"): MADE[n] = lambda n=n: lib(n)
mats = {}
def mat(name):
    key = name if name in MADE or name in J["materials"] else "none"; key = "linen" if key.startswith("linen") else key
    if key not in mats: q = J["materials"].get(key); mats[key] = MADE[key]() if key in MADE else brass(tuple(q["color"]), max(q["roughness"], .06), 0., 1., tuple(q["color"]), inner=.12 if key in ("tool-steel", "buckle") or key.startswith("gilt") else .8) if q["metalness"] > .5 and key != "MAT-rain.scarf" else plain(q["color"], max(q["roughness"], .04), q["metalness"], q["emission"])
    return mats[key]
GLASS = ("cornea", "mantel_clock_01_glass", "round_spectacles_glass", "vintage_grandfather_clock_01_glass")
def mesh(v, n, f, uv, m, key, **k): return P.Mesh(A(v, float), A(f).astype(int), normals=upright(n), uvs=A(uv, float) * (1, -1) + (0, 1) if len(uv) else None     # "v upwards" for ImagePaint, but a shader's at.sample stands the picture on its head
                                                  , material=m, double_sided=True, key=key, **k)

# -- the room --------------------------------------------------------------------------------------------
if on("STILL"):
    for k in sorted({k[:-2] for k in ST.files if k.endswith(".v")}):
        name = k.rstrip("~")
        if name in GLASS or name == "moon": continue
        scene.add(mesh(ST[k + ".v"], ST[k + ".n"], ST[k + ".f"], ST[k + ".uv"], mat(name), "still " + k, casts_shadows=name not in ("lit", "roof")))
    sky = P.Mesh([(-14, 14, -3), (8, 14, -3), (8, 14, 12), (-14, 14, 12)], [(0, 1, 2), (0, 2, 3)], normals=[(0, -1, 0)] * 4, material=made("Night", power=.95 * num("NIGHT", 1)), double_sided=True, casts_shadows=False); scene.add(sky)
# -- what moves as it is ------------------------------------------------------------------------------------
movers = sorted({k.split("/")[0] for k in RG.files if "/" in k})
if on("RIGID"):
    for o in [o for o in movers if not o.startswith("mote")]:
        g = posed(o, Group(key="turning " + o))
        for k in sorted({k[:-2] for k in RG.files if k.startswith(o + "/") and k.endswith(".v")}): g.add(mesh(RG[k + ".v"], RG[k + ".n"], RG[k + ".f"], RG[k + ".uv"], mat(k.split("/", 1)[1]), k).node)
        scene.add(P.Mobject(g))
    motes = [o for o in movers if o.startswith("mote")]; at = np.stack([RG[o + ".m"][row][:, :3] for o in motes], 1); size = A([RG[o + ".m"][0, 7:10] for o in motes])
    scene.add(P.Copies(P.Sphere(radius=1, color=(.9, .86, .82), roughness=1., casts_shadows=False), P.Rows.from_samples(FPS * 4, dict(place=np.concatenate([at, at[-1:]])), size=size * num("MOTES", .6))))
def calm(v, n, f, times):
    "normals smoothed over their neighbours: light that scatters in linen fills its small creases"
    from scipy.sparse import coo_matrix
    _, j = np.unique(np.round(A(v, float) * 1e5).astype(np.int64), axis=0, return_inverse=True); j = j.ravel(); f = j[A(f).astype(int)]; m = j.max() + 1; a_ = np.concatenate([f[:, 0], f[:, 1], f[:, 2], f[:, 1], f[:, 2], f[:, 0]]); b_ = np.concatenate([f[:, 1], f[:, 2], f[:, 0], f[:, 0], f[:, 1], f[:, 2]]); W = coo_matrix((np.ones(len(a_)), (a_, b_)), (m, m)).tocsr(); q = np.zeros((m, 3)); np.add.at(q, j, A(n, float))
    for _ in range(times): q = unit(unit(q + 1e-12) + unit(W @ q + 1e-12))
    return q[j]
# -- she: a mesh for each frame, each shown in its turn ------------------------------------------------------------
if on("HER"):
    for i, z in enumerate(Z):
        for k in sorted({k[:-2] for k in z.files if k.endswith(".v")}):
            o, m = k.split("/", 1)
            if m in GLASS: continue
            f, uv = (z[k + ".f"], z[k + ".uv"]) if k + ".f" in z.files else (BE[k + ".f"], BE[k + ".uv"])
            if m == "eye": continue
            nn = calm(z[k + ".v"], z[k + ".n"], f, int(num("CALM", 2))) if m.startswith("linen") else z[k + ".n"]
            w = mesh(z[k + ".v"], nn, f, uv, mat("MAT-rain.body~head" if o == "GEO-rain-head" else m), f"{k} {i}"); window(w.node, i); scene.add(w)
# -- her eyes -----------------------------------------------------------------------------------------------------
def ball(p):
    "the sphere through points: middle and radius"
    q = np.linalg.lstsq(np.c_[2 * p, np.ones(len(p))], (p ** 2).sum(1), rcond=None)[0]; return q[:3], math.sqrt(q[3] + q[:3] @ q[:3])
if on("HER") and on("EYES"):
    cards = dict(card=[], cardX=[], cardY=[], cardLight=[])
    for k, box in (("eye-light", 0.), ("brass-back", 1.)): m = LM[k][0]; R = rot(m[3:7]); q = A(L[k]["size"]) * (.62 if box else 1.); ar = q[0] * q[1] * (1 if box else math.pi / 4); cards["card"].append((*map(float, m[:3]), box)); cards["cardX"].append((*map(float, R[:, 0] * q[0] / 2), 0.)); cards["cardY"].append((*map(float, R[:, 1] * q[1] / 2), 0.)); cards["cardLight"].append((*map(float, m[10] / (math.pi * ar) * A(L[k]["color"]) * num("CARD", 1)), 0.))
    for i, z in enumerate(Z):
        v, c = z["GEO-rain-eyes/eye.v"].astype(float), z["GEO-rain-eye_cornea/cornea.v"].astype(float); h = np.linalg.eigh(np.cov((v - v.mean(0)).T))[1][:, -1]; s0 = (v - v.mean(0)) @ h > 0; s1 = (c - v.mean(0)) @ h > 0; mid = [ball(v[s0]), ball(v[~s0])]; gz = [unit(c[s1].mean(0) - mid[0][0]), unit(c[~s1].mean(0) - mid[1][0])]
        cap = [c[side][(unit(c[side] - m_[0]) @ g_) > .90] for side, m_, g_ in ((s1, mid[0], gz[0]), (~s1, mid[1], gz[1]))]; bulge = [ball(q) for q in cap]
        if i == 0: print("bulge", [(len(q), np.round((b_[0] - m_[0]) @ g_, 4), round(b_[1], 4)) for q, b_, m_, g_ in zip(cap, bulge, mid, gz)]); print("eyes", [np.round(m, 4) for m, _ in mid], [round(r, 4) for _, r in mid], [np.round(g, 2) for g in gz])
        m = made("Eye", **HERS, look=B("eyes-diffuse"), smooth=smp, middle=[(*map(float, m_), float(r_)) for m_, r_ in mid], gaze=[(*map(float, g_), 0.) for g_ in gz], bulge=[(*map(float, b_[0]), 0.) for b_ in bulge], **cards, flameLight=tuple(A([34., 17., 6.]) * num("SPARK", 1)))
        w = mesh(v, z["GEO-rain-eyes/eye.n"], BE["GEO-rain-eyes/eye.f"], BE["GEO-rain-eyes/eye.uv"], m, f"eyes {i}"); window(w.node, i); scene.add(w)
# -- hair: strands as rods of three sides -------------------------------------------------------------------------------
def rods(P_, r, sides=3, seed=1):
    n, k, _ = P_.shape; P_ = P_.astype(float); T_ = unit(np.gradient(P_, axis=1) + 1e-12); up = unit(np.cross(T_, A([.3, .2, 1.]))); w = np.cross(T_, up); an = np.linspace(0, 2 * math.pi, sides, endpoint=False); nr = np.cos(an)[None, None, :, None] * up[:, :, None] + np.sin(an)[None, None, :, None] * w[:, :, None]; V = P_[:, :, None] + nr * r[:, :, None, None]
    ix = np.arange(n * k * sides).reshape(n, k, sides); a_, b_ = ix[:, :-1], ix[:, 1:]; F = np.stack([a_, np.roll(a_, -1, 2), np.roll(b_, -1, 2), a_, np.roll(b_, -1, 2), b_], -1).reshape(-1, 3); luck = np.random.default_rng(seed).random(n); uv = np.stack(np.broadcast_arrays(luck[:, None, None], np.linspace(0, 1, k)[None, :, None]), -1); uv = np.broadcast_to(uv, (n, k, sides, 2)); return V.reshape(-1, 3), nr.reshape(-1, 3), F, uv.reshape(-1, 2)
if on("HER") and on("HAIR"):
    HM = RG["head.m"][row]; crown = [m[:3] + rot(m[3:7]) @ (A([0., -.018, 1.49]) * m[7:10]) for m in HM]; base = tuple(A([.050, .021, .0095]) * num("HAIRC", .3)); hair = made("Strand", **HERS, base=base, sheen=(1., .9, .8), rough=.5, bare=num("BARE", 0), amount=num("HAIRL", .40), head=.11, middle=follow(crown)); brow = made("Strand", **HERS, base=(.016, .008, .005), sheen=(.3, .3, .3), rough=.6, bare=0., amount=.14, head=.11, middle=follow(crown))
    g = Group(key="head"); m = HM; g.translation, g.rotation, g.scale = follow(m[:, :3]), follow(level(m[:, 3:7])), follow(m[:, 7:10]); keep = num("STRANDS", .5); rng = np.random.default_rng(5)
    for n, thick in (("combed", 2.4), ("knot", 2.4), ("baby", 2.2)): q = rng.random(len(HA[n + ".P"])) < (keep if n != "baby" else .8); V, Nn, F, uv = rods(HA[n + ".P"][q], HA[n + ".r"][q] * thick); g.add(mesh(V, Nn, F, uv, hair, n).node)
    scene.add(P.Mobject(g))
    for i, z in enumerate(Z):
        for m_, names, thick in ((hair, [k[:-2] for k in z.files if k.startswith("lock") and k.endswith(".P")], 1.7), (brow, [k[:-2] for k in z.files if k.startswith("brow") and k.endswith(".P")], 1.3)):
            parts = [rods(z[k + ".P"], BE[k + ".r"] * thick, seed=j) for j, k in enumerate(names)]; off = np.cumsum([0] + [len(p[0]) for p in parts]); w = mesh(np.concatenate([p[0] for p in parts]), np.concatenate([p[1] for p in parts]), np.concatenate([p[2] + o for p, o in zip(parts, off)]), np.concatenate([p[3] for p in parts]), m_, f"{names[0]} {i}"); window(w.node, i); scene.add(w)
# -- the flame: a clear card that carries its picture -----------------------------------------------------------------------
def pictured(corners, rgb, alpha, key, **k):
    "a flat picture of light in the world: rgb as light (any brightness), alpha what it hides"
    import dataclasses
    top = max(float(rgb.max()), 1e-6); im = np.concatenate([(srgb(rgb / top) * 255 + .5).astype(np.uint8), (np.clip(alpha, 0, 1) * 255 + .5).astype(np.uint8)[..., None]], -1); c = P.Mesh(corners, [(0, 1, 2), (0, 2, 3)], uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], color=P.ImagePaint(np.ascontiguousarray(im)), roughness=1., casts_shadows=False, key=key, double_sided=True); own = next(m for m in c.node.maps if m.kind == "color"); c.node.base_color = (0., 0., 0.); c.node.maps = (*c.node.maps, dataclasses.replace(own, kind="emission", alpha=False)); c.node.emission = (top,) * 3; return c
if on("FLAME"):
    pr = A([(0, 0), (.0022, .0010), (.0040, .0045), (.0050, .0095), (.0049, .0150), (.0040, .0215), (.0027, .0285), (.0013, .0350), (.0004, .0395), (0, .0410)]); H_, W_ = 512, 160; zz = (1 - (np.arange(H_) + .5) / H_) * .043; xx = ((np.arange(W_) + .5) / W_ - .5) * .0125; rz = np.interp(zz, pr[:, 1], pr[:, 0], right=0.); face = np.sqrt(np.clip(1 - (xx[None] / np.maximum(rz[:, None], 1e-6)) ** 2, 0, 1)); h = np.clip(zz / .041, 0, 1)
    ramp = lambda ps: np.stack([np.interp(h, [p[0] for p in ps], [p[1][i] for p in ps]) for i in range(3)], 1); col = ramp([(0., (.10, .22, 1.)), (.10, (.35, .30, .55)), (.22, (1., .42, .10)), (.5, (1., .60, .22)), (.8, (1., .55, .17)), (1., (1., .36, .07))]); pw = np.interp(h, [0, .12, .30, .55, .85, 1.], [.010, .02, .35, 1., .8, .35]); al = np.clip(face * 2.5, 0, 1) * np.clip(pw[:, None] * 4, .1, 1); rgb = col[:, None] * (pw[:, None] * face ** .8)[..., None] * 60 * 2
    Fm = RG["flame.m"][row]; g = Group(key="flame"); g.translation, g.rotation, g.scale = follow(Fm[:, :3]), follow(level(Fm[:, 3:7])), follow(Fm[:, 7:10]); d = C[0, :3] - Fm[0, :3]; sx = unit((-d[1], d[0], 0)); q = [sx * x + A([0, 0, z]) for x, z in ((-.00625, 0), (.00625, 0), (.00625, .043), (-.00625, .043))]; fl = pictured(q, rgb * num("FLAMEL", .10), al, "flame card"); g.add(fl.node); scene.add(P.Mobject(g))
# -- the moonlit air: worked out in numbers along each line of sight through the smoke, shown on one clear card before the wall ---
if on("AIR"):
    w, h_ = 480, 270; eye = C[0, :3]; y1 = .32; xs = np.linspace(-1.35, 1.25, w); zs = np.linspace(1.15, -.45, h_); G = np.stack(np.meshgrid(xs, zs), -1); p1 = np.concatenate([G[..., :1], np.full(G.shape[:2] + (1,), y1), G[..., 1:]], -1); dr = unit(p1 - eye); far = (1.98 - y1) / dr[..., 1:2]; md = -aim(LM["moonlight"][0]); sky_at = LM["skylight"][0, :3]; out = np.zeros(p1.shape); n = 40; dens = .10; HG = lambda c, g_=.35: (1 - g_ ** 2) / (4 * math.pi * (1 + g_ ** 2 - 2 * g_ * c) ** 1.5); tau = np.zeros(G.shape[:2] + (1,)); wx0, wx1, wz0, wz1 = -1.13, -.50, .02, 1.75
    for i in range(n):
        ds = far / n; p = p1 + dr * ds * (i + .5); k = (2.0 - p[..., 1]) / md[1]; hx, hz = p[..., 0] + md[0] * k, p[..., 2] + md[2] * k; inn = (hx > wx0) & (hx < wx1) & (hz > wz0) & (hz < wz1); px = ((hx - wx0) / (wx1 - wx0) * 3) % 1; pz = ((hz - wz0) / (wz1 - wz0) * 7) % 1; pane = inn * np.clip((np.minimum(px, 1 - px) * .21 - .010) / .012, 0, 1) * np.clip((np.minimum(pz, 1 - pz) * .247 - .009) / .012, 0, 1)
        r = sky_at - p; r2 = (r ** 2).sum(-1); cs = np.clip((r @ -aim(LM["skylight"][0])) / np.sqrt(r2), 0, 1); gate = np.clip((cs - .30) / .45, 0, 1); Is = LM["skylight"][0, 10] / math.pi * cs * gate * gate * (3 - 2 * gate) / np.maximum(r2, .25) * HG((dr * -r).sum(-1) / np.sqrt(r2)) ; dn = dens * (1 + .5 * np.sin(p[..., 0] * 5 + 2 * np.sin(p[..., 2] * 4)) * np.sin(p[..., 1] * 4 + p[..., 2] * 3)); tau += dn[..., None] * ds
        out += ds * (dn * np.exp(-tau[..., 0]))[..., None] * ((LM["moonlight"][0, 10] * pane * HG((dr @ -md)))[..., None] * A(L["moonlight"]["color"]) + Is[..., None] * A(L["skylight"]["color"]))
    al = 1 - np.exp(-tau[..., 0]); scene.add(pictured([(xs[0], y1, zs[-1]), (xs[-1], y1, zs[-1]), (xs[-1], y1, zs[0]), (xs[0], y1, zs[0])], out / np.maximum(al, 1e-3)[..., None] * num("AIRL", 5), al, "moonlit air"))
# -- the lens: how far out of focus each place of the frame is ---------------------------------------------------------------
LW, LH = (640, 360) if N <= 4 else (480, 270)
def unfocus(z, i, w=LW, h=LH, most=12.):
    from scipy.ndimage import median_filter, gaussian_filter
    c = C[4 * i + 2]; R = rot(c[3:7]); k = c[7] / 36 * w; near = np.full(w * h, 30.)
    def put(P_, grow):
        q = (P_ - c[:3]) @ R; d = -q[:, 2]; ok = d > .05; x, y = q[ok, 0] / d[ok] * k + w / 2, h / 2 - q[ok, 1] / d[ok] * k; d = d[ok]
        for ox in range(-grow, grow + 1):
            for oy in range(-grow, grow + 1): xi, yi = np.floor(x + ox).astype(int), np.floor(y + oy).astype(int); m = (xi >= 0) & (xi < w) & (yi >= 0) & (yi < h); np.minimum.at(near, yi[m] * w + xi[m], d[m])
    put(PTS, 0); near = median_filter(near.reshape(h, w), 5).ravel(); [put(z[k_].astype(float), 1) for k_ in z.files if k_.endswith(".v")]
    for o in [o for o in movers if not o.startswith("mote")]:
        m = RG[o + ".m"][row][4 * i + 2]; [put((points(RG[k_ + ".v"], RG[k_ + ".f"], 60_000) * m[7:10]) @ rot(m[3:7]).T + m[:3], 0) for k_ in sorted({k_[:-2] for k_ in RG.files if k_.startswith(o + "/") and k_.endswith(".v")})]
    m = RG["head.m"][row][4 * i]; [put((HA[n_][::2].reshape(-1, 3) * m[7:10]) @ rot(m[3:7]).T + m[:3], 1) for n_ in ("combed.P", "knot.P")]; near = gaussian_filter(1 / median_filter(near.reshape(h, w), 3), .6)
    r = c[9] * c[7] / 36 * 1920 * (near - 1 / c[8]); return np.round(np.clip(.5019608 + r / most / 2, 0, 1) * 255).astype(np.uint8)
def points(v, f, n, seen=None):
    "n points strewn over triangles, evenly as the camera sees them; only those before it"
    tri = v[f].astype(float); mid = tri.mean(1); q = (mid - C[0, :3]) @ rot(C[0, 3:7]); d = -q[:, 2]; ar = np.linalg.norm(np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]), axis=1) / 2
    if seen: k = C[0, 7] / 18 * seen; ar = ar * ((d > .02) & (np.abs(q[:, 0] * k) < np.maximum(d, .05) * 1.0 + np.sqrt(ar) * 3) & (np.abs(q[:, 1] * k) < np.maximum(d, .05) * .6 + np.sqrt(ar) * 3)) / np.maximum(d, .2) ** 2
    if ar.sum() <= 0: return np.zeros((0, 3))
    pk = rng.choice(len(tri), n, p=ar / ar.sum()); u = rng.random((n, 2)); o = u.sum(1) > 1; u[o] = 1 - u[o]; T_ = tri[pk]; return T_[:, 0] + (T_[:, 1] - T_[:, 0]) * u[:, :1] + (T_[:, 2] - T_[:, 0]) * u[:, 1:]
if on("LENS"):
    rng = np.random.default_rng(1); PTS = np.concatenate([points(ST[k + ".v"], ST[k + ".f"], 1_500_000 if k.rstrip("~") in ("drum-brass", "bench", "wax", "plaster", "panel") else 150_000, 1.) for k in sorted({k[:-2] for k in ST.files if k.endswith(".v")}) if k.rstrip("~") not in ("moon",) + GLASS])
    cols = math.ceil(math.sqrt(N)); rws = math.ceil(N / cols); page = np.full((LH * rws, LW * cols), 128, np.uint8)
    for i, z in enumerate(Z): page[LH * (i // cols):LH * (i // cols) + LH, LW * (i % cols):LW * (i % cols) + LW] = unfocus(z, i)
    k = X.minimum(X.floor(t * FPS + .25), N - 1); rw = X.floor(k / cols); scene.camera.add_effects(P.ShaderEffect(S, "Lens", far=np.repeat(page[..., None], 4, 2) | A([0, 0, 0, 255], np.uint8), smooth=smp, page=((k - rw * cols) / cols, rw / rws, 1. / cols, 1. / rws), most=12., reach=13., reach_unit="pixels"))
if on("FINISH"):
    G = lambda s, a, above, tint, white=0.: P.ShaderEffect(S, "Glow", sigma=s, share=a, above=above, tint=tint, white=white)
    scene.camera.add_effects(G(6., .8 * num("GLOWS", .75), 1., (1., .60, .28), 2.), G(24., 1.0 * num("GLOWS", .75), 1., (1., .52, .22), 2.), G(95., 1.2 * num("GLOWS", .75), 1., (1., .48, .20), 2.), P.ShaderEffect(S, "Finish", contrast=1., saturation=1., vignette=.2, grain=0., shadows=(0., 0., 0.), now=X.floor(t * FPS + .01) + FR[0]))
scene.wait(N / FPS)
P.run(scene)
