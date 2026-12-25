"""Her shirt and apron, made once and kept: `run.py -- shot2_cloth --no-render` writes assets/s2/<variant>-*.npz and .pc2; `wear` puts
them on. The shirt is the body's own skin from hip to forearm, grown by a seventh so that there is cloth to fold, hung on
neck, shoulders' yoke and cuffs, and let fall by Blender's cloth while she bends from the rig's rest into frame 0 and acts.
The apron and its straps ride on the shirt: points of its surface, smoothed until they are as stiff as leather."""
from kit import *
import struct
from shot2_rain import Rain
from shot2_skin import coords
import shot2_act as act_
N, FPS = 216, 24; VARIANTS = {"target": {}, "no-acting": {"off": ["acting"]}}; TABLE = .86; OUT = os.path.join(ASSETS, "s2"); PRE = 70
def unit_(x): x = A(x, float); return x / np.linalg.norm(x)
def garment(R):
    o = R.g["body_nomask"]; me = o.data.copy(); s = bpy.data.objects.new("shirt", me); link(s); me.materials.clear()
    if me.shape_keys: s.shape_key_clear()
    for g in o.vertex_groups: s.vertex_groups.new(name=g.name)
    bm = bmesh.new(); bm.from_mesh(me)
    def cut(co, no):
        g = bm.verts[:] + bm.edges[:] + bm.faces[:]; bmesh.ops.bisect_plane(bm, geom=g, plane_co=co, plane_no=no, clear_outer=True, dist=1e-4)
    cut((0, 0, .87), (0, 0, -1)); cut((.452, 0, 0), (1, 0, -.02)); cut((-.452, 0, 0), (-1, 0, -.02))
    top = [f for f in bm.faces if abs(f.calc_center_median().x) < .11 and f.calc_center_median().z > 1.15]; g = {e for f in top for e in (*f.verts, *f.edges, f)}      # the neck's opening leans forward
    n_ = Vector((0, -.42, 1)).normalized(); bmesh.ops.bisect_plane(bm, geom=list(g), plane_co=(0, -.02, 1.272), plane_no=n_, dist=1e-4); bmesh.ops.delete(bm, geom=[f for f in bm.faces if (f.calc_center_median() - Vector((0, -.02, 1.272))).dot(n_) > 1e-4 and abs(f.calc_center_median().x) < .11], context="FACES"); bm.to_mesh(me); bm.free(); me.update()
    # finer, then stood off from the skin: more at the sleeves than at the yoke
    bpy.context.view_layer.objects.active = s; s.select_set(True); sb = s.modifiers.new("s", "SUBSURF"); sb.subdivision_type = "CATMULL_CLARK"; sb.levels = 1; bpy.ops.object.modifier_apply(modifier="s")
    me = s.data; me.update(); Q = coords(s); nr = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get("normal", nr); nr = nr.reshape(-1, 3); x = np.abs(Q[:, 0]); z = Q[:, 2]
    e = np.zeros(len(Q), int); ed = np.empty(len(me.edges) * 2, int); me.edges.foreach_get("vertices", ed); fc = {}
    for p in me.polygons:
        for a, b in p.edge_keys: fc[(a, b)] = fc.get((a, b), 0) + 1
    rim = np.zeros(len(Q), bool); [rim.__setitem__(list(k), True) for k, c in fc.items() if c == 1]; cuff = x > .40; col = (z > 1.18) & (x < .115)
    off = .006 + .016 * np.clip((x - .13) / .08, 0, 1) - .010 * np.clip((x - .40) / .05, 0, 1) + .007 * np.clip((1.2 - z) / .1, 0, 1); Q = Q + nr * off[:, None]; me.vertices.foreach_set("co", Q.astype(np.float32).ravel()); me.update()
    pin = np.clip(np.where(rim & (col | cuff), 1., 0) + np.where(col, np.clip(((Q - A([0, -.02, 1.272])) @ unit_([0, -.42, 1]) + .022) / .014, 0, 1), 0) + np.clip((x - .425) / .02, 0, 1) + np.where(z < .90, 1., 0), 0, 1); g = s.vertex_groups.new(name="pin"); [g.add([i], float(w), "REPLACE") for i, w in enumerate(pin) if w > 0]
    return s
def pose_at(R, f, v):
    "the acting, and before it the way there from the rig's rest"
    d = R.bones(act_.act(R, max(f, 0.), v)); 
    if f >= 0: return d
    t = smooth(-PRE + 4, -14, f); out = {}
    for (b, k), x in d.items():
        r = A([1., 0, 0, 0]) if "quat" in k else np.ones(3) if k == "scale" else np.zeros(3); x = A(x); x = -x if "quat" in k and x[0] < 0 else x; y = r + (x - r) * t; out[(b, k)] = y / np.linalg.norm(y) if "quat" in k else y
    return out
def pc2(path, S, start):
    with open(path, "wb") as f: f.write(b"POINTCACHE2\0" + struct.pack("<iiffi", 1, S.shape[1], float(start), 1., S.shape[0])); f.write(S.astype("<f4").tobytes())
def keep_(name, S, F, uv, rest):
    "1/25 mm steps, as second differences in time: a few megabytes"
    q = np.round(S / 4e-5).astype(np.int16); d = np.diff(q, axis=0); d[1:] = np.diff(d, axis=0); np.savez_compressed(os.path.join(OUT, name + ".npz"), q0=q[0], d=d.astype(np.int16), F=F.astype(np.int32), uv=uv, rest=rest.astype(np.float32))
def fetch(name):
    d = np.load(os.path.join(OUT, name + ".npz")); q = d["d"].astype(np.int32); v = np.cumsum(q, axis=0); S = np.concatenate([d["q0"][None].astype(np.int32), d["q0"][None] + np.cumsum(v, axis=0)]) * 4e-5; f = os.path.join(OUT, f"{name}-{os.getpid()}.pc2"); pc2(f, S, -1); return S, d["F"], d["uv"], f, d["rest"] if "rest" in d else None
def build(v, frames):
    s = bpy.context.scene; s.frame_start, s.frame_end = -PRE, N + 1; R = Rain(v, keep=("body", "head", "body_nomask")); R.rig.location = (0, 0, -TABLE); R.p["Properties_Face"]["eye_target_parents"] = 0; bpy.context.view_layer.update()
    keep = R.bones; tab = {}; 
    for f in range(-PRE - 1, N + 2): tab[float(f)] = pose_at(R, float(f), v)
    R.bones = lambda d: d; R.drive(lambda f: tab[f], range(-PRE, N + 1)); R.bones = keep
    sh = garment(R); sh.parent = R.rig; b = R.g["body_nomask"]; [c.objects.unlink(b) for c in list(b.users_collection)]; link(b); b.hide_viewport = b.hide_render = False; b.modifiers.clear(); a = b.modifiers.new("a", "ARMATURE"); a.object = R.rig; co = b.modifiers.new("c", "COLLISION"); b.collision.thickness_outer = .004; b.collision.cloth_friction = 12
    a = sh.modifiers.new("a", "ARMATURE"); a.object = R.rig; c = sh.modifiers.new("cloth", "CLOTH"); q = c.settings; q.quality = 9; q.mass = .16; q.tension_stiffness = q.compression_stiffness = 14; q.shear_stiffness = 5; q.bending_stiffness = .10; q.tension_damping = q.compression_damping = 6; q.shear_damping = 4; q.bending_damping = .5; q.air_damping = 1.2; q.shrink_min = -.14; q.vertex_group_mass = "pin"; q.pin_stiffness = 1.
    k = c.collision_settings; k.collision_quality = 3; k.distance_min = .003; k.use_self_collision = True; k.self_distance_min = .0025; c.point_cache.frame_start, c.point_cache.frame_end = -PRE, N + 1
    for n in ("GEO-rain-body", "GEO-rain-head"): bpy.data.objects[n].hide_viewport = True
    S_ = []; me = sh.data; import time; t0 = time.time(); inv = sh
    for f in range(-PRE, N + 1):
        s.frame_set(f); e = sh.evaluated_get(bpy.context.evaluated_depsgraph_get()); em = e.to_mesh(); X = np.empty(len(em.vertices) * 3, np.float32); em.vertices.foreach_get("co", X); X = X.reshape(-1, 3); X = X + A([0, 0, -TABLE]); e.to_mesh_clear()
        if f >= -1: S_.append(X.copy())
        if f % 20 == 0: print("NOTE", f, round(time.time() - t0), "s", X.min(0).round(3), X.max(0).round(3), flush=True)
    S_ = A(S_); os.makedirs(OUT, exist_ok=True); F = A([tuple(p.vertices) + ((-1,) if len(p.vertices) == 3 else ()) for p in me.polygons]); uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get("uv", uv)
    # smooth the time a little: cloth shivers where it lies on moving skin
    T_ = S_.copy(); T_[1:-1] = (S_[:-2] + 2 * S_[1:-1] + S_[2:]) / 4; keep_(v.name + "-shirt", T_, F, uv, coords(sh)); print("NOTE kept", T_.shape, "sway of the cloth, mm", (np.abs(np.diff(T_, axis=0)).max((1, 2)) * 1000).round(1)[:12])
    camera(lambda f: dict(at=(0, -1, 0), to=(0, 0, 0), focal=50), frames)

def cached(name, F, uv, file, mat, V):
    me = bpy.data.meshes.new(name); me.from_pydata([tuple(p) for p in V], [], [tuple(int(i) for i in f if i >= 0) for f in F]); me.uv_layers.new(name="UVMap").data.foreach_set("uv", uv); me.polygons.foreach_set("use_smooth", np.ones(len(me.polygons), bool)); o = bpy.data.objects.new(name, me); link(o); me.materials.append(getattr(mat, "m", mat))
    m = o.modifiers.new("cache", "MESH_CACHE"); m.cache_format = "PC2"; m.filepath = file; m.frame_start = -1.; m.interpolation = "LINEAR"; return o
def wear(R, v, frames):
    n = "no-acting" if not v.on("acting") else "target"
    if not v.on("cloth"): return stiff(R, v)
    S, F, uv, f, rest = fetch(n + "-shirt"); cuffs(S, F, linen(v)); apron(S, F, rest, v) if rest is not None else None; o = cached("shirt", F, uv, f, linen(v), S[1]); m = o.modifiers.new("sub", "SUBSURF"); m.levels = 0; m.render_levels = 1; m = o.modifiers.new("t", "SOLIDIFY"); m.thickness = .0014; m.offset = 0; import atexit; atexit.register(lambda: os.path.exists(f) and os.remove(f)); return o
def rims(F, n):
    "the closed border loops of a mesh, as lists of vertex numbers"
    c = {}
    for f in F:
        f = [i for i in f if i >= 0]
        for a, b in zip(f, f[1:] + f[:1]): c[(a, b)] = 1
    nx = {a: b for a, b in c if (b, a) not in c}; out = []
    while nx:
        a = next(iter(nx)); L = [a]
        while L[-1] in nx: b = nx.pop(L[-1]); L.append(b)
        out.append(L[:-1] if L[0] == L[-1] else L)
    return out
def cuffs(S, F, mat):
    "the sleeve turned over twice: a soft flat ring that follows the sleeve's edge"
    for j, L in enumerate(l for l in rims(F, S.shape[1]) if S[1][l].shape[0] > 12):
        P = S[:, L]; c = P.mean(1); ext = np.linalg.norm(P[1] - c[1], axis=1).mean()
        if ext > .075 or abs(c[1][0]) < .10: continue
        m = 56; seg = np.linalg.norm(np.diff(np.concatenate([P[1], P[1][:1]]), axis=0), axis=1); s = np.concatenate([[0], np.cumsum(seg)]); s /= s[-1]; u = np.linspace(0, 1, m, endpoint=False); Q = np.stack([np.stack([np.interp(u, s, np.concatenate([p[:, k], p[:1, k]])) for k in range(3)], 1) for p in P]); 
        for _ in range(3): Q = (np.roll(Q, 1, 1) + 2 * Q + np.roll(Q, -1, 1)) / 4
        cc = Q.mean(1, keepdims=True); r = Q - cc; ax = np.cross(r, np.roll(r, -1, 1)).sum(1); ax /= np.linalg.norm(ax, axis=1)[:, None]; back = S.mean(1); ax *= np.sign(((back - cc[:, 0]) * ax).sum(1))[:, None]; r = r - (r * ax[:, None]).sum(-1, keepdims=True) * ax[:, None]; r /= np.linalg.norm(r, axis=-1, keepdims=True); rng = np.random.default_rng(j)
        a = 2 * math.pi * u; wv = lambda k, amp: amp * sum(rng.normal() * np.cos(a * q + rng.uniform(0, 6.28)) for q in range(1, k)); prof = [(-.003, -.001), (.000, .0035), (.006, .0062), (.013, .0072), (.021, .0066), (.028, .0060), (.033, .0040), (.034, .0010), (.030, -.0015)]; V = []
        for x, y in prof: V.append(Q + ax[:, None] * (x + wv(6, .0009))[..., None] + r * (y + .0015 + wv(9, .0007))[..., None])
        V = np.stack(V, 1); nf, k, _, _ = V.shape; ix = lambda a_, b_: a_ * m + b_ % m; G = [(ix(a_, b_), ix(a_, b_ + 1), ix(a_ + 1, b_ + 1), ix(a_ + 1, b_)) for a_ in range(k - 1) for b_ in range(m)]; V = V.reshape(nf, k * m, 3); uv = A([(x / 56 * .12, y * .006) for f in G for x, y in ((f[0] % m, f[0] // m), (f[0] % m + 1, f[1] // m), (f[0] % m + 1, f[2] // m), (f[0] % m, f[3] // m))], np.float32).ravel()
        f = os.path.join(OUT, f"cuff{j}-{os.getpid()}.pc2"); pc2(f, V, -1); o = cached(f"cuff{j}", G, uv, f, mat, V[1]); q = o.modifiers.new("s", "SUBSURF"); q.render_levels = 1; q.levels = 0; import atexit; atexit.register(lambda f=f: os.path.exists(f) and os.remove(f))
def ride(S, F, rest, P, off, stiff):
    "a sheet of points (rows, cols, 3) laid on the resting shirt, carried by it through every frame, as stiff as `stiff` rounds of smoothing"
    from mathutils.bvhtree import BVHTree
    T = np.concatenate([F[:, [0, 1, 2]], F[F[:, 3] >= 0][:, [0, 2, 3]]]); bv = BVHTree.FromPolygons([tuple(p) for p in rest], [tuple(int(i) for i in t) for t in T]); r, c, _ = P.shape; I, B = np.empty(r * c, int), np.empty((r * c, 3))
    for i, p in enumerate(P.reshape(-1, 3)):
        q, _, t, _ = bv.find_nearest(Vector(p)); I[i] = t; a, b, d = rest[T[t]]; q = A(q); M = np.stack([b - a, d - a], 1); uv, *_ = np.linalg.lstsq(M, q - a, rcond=None); B[i] = (1 - uv.sum(), uv[0], uv[1])
    V = S[:, T[I]]; X = (V * B[None, :, :, None]).sum(2).reshape(len(S), r, c, 3)
    def nrm(X): du, dv = np.gradient(X, axis=1), np.gradient(X, axis=2); n = np.cross(dv, du); return n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
    n0 = np.cross(V[:, :, 1] - V[:, :, 0], V[:, :, 2] - V[:, :, 0]).reshape(len(S), r, c, 3); n0 /= np.linalg.norm(n0, axis=-1, keepdims=True) + 1e-12; Y = X.copy()
    for _ in range(stiff):
        for ax in (1, 2):
            if Y.shape[ax] < 3: continue
            Z = Y.copy(); s0 = [slice(None)] * 4; a, b, m = list(s0), list(s0), list(s0); a[ax], b[ax], m[ax] = slice(None, -2), slice(2, None), slice(1, -1); Z[tuple(m)] = (Y[tuple(a)] + 2 * Y[tuple(m)] + Y[tuple(b)]) / 4
            for e, e1, e2 in ((0, 1, 2), (-1, -2, -3)): q, q1, q2 = list(s0), list(s0), list(s0); q[ax], q1[ax], q2[ax] = e, e1, e2; Z[tuple(q)] = .5 * Y[tuple(q)] + .5 * (2 * Y[tuple(q1)] - Y[tuple(q2)])
            Y = Z
    n = nrm(Y); n *= np.sign((n * n0).sum(-1, keepdims=True).mean((1, 2), keepdims=True)); lift = np.maximum(((X - Y) * n).sum(-1), 0)
    for _ in range(4):
        for ax in (1, 2):
            if lift.shape[ax] < 3: continue
            lift = (np.roll(lift, 1, ax) + np.roll(lift, -1, ax) + 2 * lift) / 4 if lift.shape[ax] > 6 else lift
    return Y + n * (off + lift[..., None])
def sheet(name, X, mat, thick, uvs):
    nf, r, c, _ = X.shape; ix = lambda a, b: a * c + b; G = [(ix(a, b), ix(a, b + 1), ix(a + 1, b + 1), ix(a + 1, b)) for a in range(r - 1) for b in range(c - 1)]; uv = A([((i % c) / (c - 1) * uvs[0], (i // c) / (r - 1) * uvs[1]) for f in G for i in f], np.float32).ravel(); f = os.path.join(OUT, f"{name}-{os.getpid()}.pc2"); pc2(f, X.reshape(nf, r * c, 3), -1); o = cached(name, G, uv, f, mat, X[1].reshape(-1, 3))
    m = o.modifiers.new("t", "SOLIDIFY"); m.thickness = thick; m.offset = 0; m = o.modifiers.new("b", "BEVEL"); m.width = thick * .3; m.segments = 2; m.limit_method = "ANGLE"; m = o.modifiers.new("s", "SUBSURF"); m.levels = 0; m.render_levels = 1; import atexit; atexit.register(lambda: os.path.exists(f) and os.remove(f)); return o
def apron(S, F, rest, v):
    L_ = Mat("leather", color=(.075, .030, .013), rough=.46, coat=.12, coat_rough=.3)
    if v.on("texture"):
        d = os.path.join(ASSETS, "ph", "brown_leather"); f = lambda k: next(os.path.join(d, x) for x in sorted(os.listdir(d)) if k in x); at = L_.coord("UV", (7., 7., 7.)); g = L_.image(f("_albedo"), at).outputs[0]; wear_ = L_.noise(14, 5, .6, L_.coord("UV")); L_.set(color=L_.mix(L_.range(wear_, .45, .75, 0., .45), L_.mix(1., g, (.42, .27, .19), "MULTIPLY"), (.17, .085, .042)), rough=L_.range(wear_, .3, .7, .36, .58)); L_.bump(L_.image(f("_disp"), at, True).outputs[0], .6, .0012)
    zt = 1.155; bib = A([[(x * lerp(1., .80, (z - .95) / (zt - .95)), -.2, z) for x in np.linspace(-.098, .098, 15)] for z in np.linspace(.95, zt, 15)]); br = Mat("buckle", color=(.70, .45, .17), metallic=1, rough=.25); sheet("apron", ride(S, F, rest, bib, .0050, 5), L_, .0032, (.196, .205))
    for s in (-1, 1):
        t = np.linspace(0, 1, 60); g = path_pts([(.070 * s, -.17, zt - .022), (.073 * s, -.15, 1.19), (.074 * s, -.09, 1.262), (.072 * s, -.02, 1.292), (.066 * s, .05, 1.262), (.055 * s, .10, 1.17), (.042 * s, .11, 1.05)], t); w = np.linspace(-.0135, .0135, 4); P = g[:, None] + np.stack([w, 0 * w, 0 * w], -1)[None]; X = ride(S, F, rest, P, .0085, 6); sheet(f"strap{s}", X, L_, .0028, (.027, .42))
        # a buckle near the bib's corner
        a = X[:, 5:9].mean(1); ex, ey = a[:, -1] - a[:, 0], X[:, 9].mean(1) - X[:, 4].mean(1); ex /= np.linalg.norm(ex, axis=1)[:, None]; ey -= (ey * ex).sum(1)[:, None] * ex; ey /= np.linalg.norm(ey, axis=1)[:, None]; ez = np.cross(ex, ey); c = a.mean(1); sg = np.sign((ez[1] * (c[1] - S[1].mean(0))).sum()) or 1.; q = tube(f"strap-buckle{s}", [(x, y, 0) for x, y in ((-.0175, -.011), (.0175, -.011), (.0175, .011), (-.0175, .011))], .0019, br, cyclic=True)
        def at_(f, c=c, ex=ex, ey=ey, ez=ez, sg=sg):
            i = clamp(f + 1, 0, len(c) - 1); j = int(i); k = min(j + 1, len(c) - 1); u = i - j; m = Matrix((ex[j] * (1 - u) + ex[k] * u, ey[j] * (1 - u) + ey[k] * u, ez[j] * (1 - u) + ez[k] * u)).transposed(); return dict(loc=tuple((c[j] + ez[j] * sg * .0026) * (1 - u) + (c[k] + ez[k] * sg * .0026) * u), quat=tuple(m.to_quaternion()))
        animate(q, at_, FR_)
def path_pts(K, t): K = A(K); s = np.linspace(0, 1, len(K)); P = np.stack([np.interp(t, s, K[:, i]) for i in range(3)], 1); return smooth_rows(P)
def smooth_rows(P):
    for _ in range(12): P[1:-1] = (P[:-2] + 2 * P[1:-1] + P[2:]) / 4
    return P
FR_ = range(0, 216)
def stiff(R, v):
    "the same shirt without cloth: it only follows the bones"
    s = bpy.context.scene; o = garment(R); o.parent = R.rig; a = o.modifiers.new("a", "ARMATURE"); a.object = R.rig; me = o.data; F = A([tuple(p.vertices) + ((-1,) if len(p.vertices) == 3 else ()) for p in me.polygons]); uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get("uv", uv); S = []; heavy = [x for x in R.g.values()]; W_ = np.empty(len(me.vertices) * 3, np.float32)
    for f in range(-1, 217):
        s.frame_set(f); e = o.evaluated_get(bpy.context.evaluated_depsgraph_get()); e.data.vertices.foreach_get("co", W_); S.append(W_.reshape(-1, 3) + A([0, 0, -TABLE]))
    S = A(S); rest = coords(o); bpy.data.objects.remove(o); f = os.path.join(OUT, f"stiff-{os.getpid()}.pc2"); pc2(f, S, -1); cuffs(S, F, linen(v)); apron(S, F, rest, v); o = cached("shirt", F, uv, f, linen(v), S[1]); m = o.modifiers.new("sub", "SUBSURF"); m.levels = 0; m.render_levels = 1; m = o.modifiers.new("t", "SOLIDIFY"); m.thickness = .0014; m.offset = 0; import atexit; atexit.register(lambda: os.path.exists(f) and os.remove(f)); return o
def linen(v):
    m = Mat("linen", color=(.42, .34, .245), rough=.85, sheen=.35, sheen_rough=.5, sss=.25, sss_radius=(1, .8, .5), sss_scale=.004)
    if v.on("texture"):
        d = os.path.join(ASSETS, "ph", "rough_linen"); f = lambda k: next(os.path.join(d, x) for x in sorted(os.listdir(d)) if k in x); at = m.coord("UV", (5.5, 5.5, 5.5)); g = m.image(f("_diff"), at).outputs[0]; m.set(color=m.mix(.85, (.42, .34, .245), m.mix(1., g, (.74, .58, .42), "MULTIPLY"), "MIX")); m.bump(m.image(f("_disp"), at, True).outputs[0], .5, .0012)
    return m
