"""Shot 5 for the engine, first half, run inside Blender: every mesh of the bay as arrays, no picture drawn.
    blender -b --factory-startup --disable-autoexec -noaudio -P src/shot5_engine_export.py -- <out folder>
bay.npz    static things merged by kind in the scene's space; plants as 16 shapes and a table; boats, ship and front plants each in a space of its own
poses.npz  what moves: the ship's and boats' places a frame, the front plants' points a pose (84 poses, on twos)"""
import sys, os, math, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy, kit, shot5, shot5_world as WD, shot5_ship as SP
out = sys.argv[sys.argv.index("--") + 1]; os.makedirs(out, exist_ok=True); F = np.float32; A = np.asarray
v = kit.Variant("target", shot5.VARIANTS["target"]); kit.reset(shot5.N, 24); fr = list(range(shot5.N)); shot5.build(v, fr); S = shot5.S
KIND = {m.m.name: WD.KIND[k] for k, m in S.M.items()}
def kind_of(mat): n = mat.name; return KIND.get(n, 9 if n.startswith("hull") else 10 if n.startswith("rig") else KIND.get(n.split(".")[0], 0))
def M4(o): return A(o.matrix_world, float)

def arrays(o, only=None):
    "a mesh as corners that share a place and a normal: P, N, tri, flow, data, uv, vertex, kind of each triangle"
    me = o.data; me.calc_loop_triangles(); nl, nv, nt = len(me.loops), len(me.vertices), len(me.loop_triangles); g = lambda c, k, n, t=F: (lambda a: (c.foreach_get(k, a), a)[1])(np.empty(n, t))
    P = g(me.vertices, "co", nv * 3).reshape(-1, 3); lv = g(me.loops, "vertex_index", nl, np.int32); cn = g(me.corner_normals, "vector", nl * 3).reshape(-1, 3); tl = g(me.loop_triangles, "loops", nt * 3, np.int32).reshape(-1, 3); mi = g(me.loop_triangles, "material_index", nt, np.int32)
    at = lambda n: (lambda a: g(a.data, "vector", nv * 3).reshape(-1, 3) if a else np.zeros((nv, 3), F))(me.attributes.get(n)); fl, da = at("flow"), at("data"); uvl = me.uv_layers.active; uv = g(uvl.data, "uv", nl * 2).reshape(-1, 2) if uvl else np.zeros((nl, 2), F)
    kinds = A([kind_of(m) for m in me.materials])[mi] if len(me.materials) else np.zeros(nt, int); key = np.concatenate([lv[:, None], np.round(cn * 512).astype(np.int32), np.round(uv * 8192).astype(np.int32)], 1); _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True); inv = inv.reshape(-1)
    return dict(P=P[lv[first]], N=cn[first], T=inv[tl].astype(np.int32), fl=fl[lv[first]], da=da[lv[first]], uv=uv[first], v=lv[first], k=kinds.astype(np.int32))
def moved(a, M): R = M[:3, :3]; n = a["N"] @ np.linalg.inv(R); return {**a, "P": (a["P"] @ R.T + M[:3, 3]).astype(F), "N": (n / (np.linalg.norm(n, axis=1, keepdims=True) + 1e-12)).astype(F), "fl": (a["fl"] @ R.T).astype(F)}
def join(l):
    n = np.cumsum([0] + [len(a["P"]) for a in l]); o = {k: np.concatenate([a[k] for a in l]) for k in ("P", "N", "fl", "da", "uv", "k")}; o["T"] = np.concatenate([a["T"] + n[i] for i, a in enumerate(l)]); o["part"] = np.repeat(np.arange(len(l)), [len(a["P"]) for a in l]).astype(np.int32); return o

ship = {id(o) for o in S.ship.hull.children_recursive}; forest = set(o.name for o in bpy.data.collections["forest"].objects); boats = [o for o in bpy.data.objects if o.type == "EMPTY" and o.name.startswith("boat")]; bchild = {c.name: i for i, b in enumerate(boats) for c in b.children_recursive}; sname = {o.name for o in S.ship.hull.children_recursive}
S.at_frame(84); bpy.context.scene.frame_set(84); bpy.context.view_layer.update(); D = {}; stat, bo, sh, front = [], [], [], []
MOV = ("leaf", "fg-frond"); shapes, inst, imesh = {}, [], []
for o in list(bpy.context.scene.objects):
    if o.type != "MESH" or not len(o.data.polygons): continue
    if o.name in forest:
        me = o.data.name; i = shapes.setdefault(me, len(shapes)); inst.append(np.concatenate([M4(o)[:3].ravel(), o.color[:2]])); imesh.append(i); continue
    a = arrays(o)
    if o.name in sname:
        if o.name.startswith(("sail-", "pennant")): continue
        sh.append((o.name, moved(a, np.linalg.inv(M4(S.ship.hull)) @ M4(o))))
    elif o.name in bchild: b = boats[bchild[o.name]]; q = moved(a, np.linalg.inv(M4(b)) @ M4(o)); q["da"][:, 2] = bchild[o.name]; bo.append(q)
    elif o.name.startswith(MOV): front.append(o)
    else: stat.append((o.name, moved(a, M4(o))))
def put(name, d): D.update({f"{name}.{k}": x for k, x in d.items()})
put("still", join([a for _, a in stat])); D["still.names"] = A([n for n, _ in stat]); put("boats", join(bo)); put("ship", join([a for _, a in sh])); D["ship.names"] = A([n for n, _ in sh])
for me, i in shapes.items(): o = next(o for o in bpy.data.objects if o.name in forest and o.data.name == me); put(f"plant{i}", arrays(o))
D["plants"] = A([k for k in shapes]); D["inst"] = A(inst, F); D["imesh"] = A(imesh, np.int32); x, y = D["inst"][:, 3], D["inst"][:, 7]
def lit(fn, x, y, e=14.): n = WD.slope(fn, x, y, e); P = np.stack([x, y, fn(x, y) + 5], -1); return np.clip((n * WD.sun_at(P)).sum(-1), 0, 1)
D["inst.lit"] = lit(WD.height, x, y).astype(F); D["inst.group"] = WD.group_light(WD.height, x, y).astype(F)      # what the big form gets, without and with what stands in the way
g = D["still.P"]; D["still.lit"] = lit(WD.height, g[:, 0].astype(float), g[:, 1].astype(float)).astype(F)
W = {}; W["ship"] = np.stack([S.ship.matrix(f) for f in fr]); W["cam"] = np.stack([shot5.cam_of(f) for f in fr]); m = []
for f in fr: bpy.context.scene.frame_set(f); bpy.context.view_layer.update(); m.append([M4(b)[:3] for b in boats])
W["boats"] = A(m); fa = [arrays(o) for o in front]; W["front.names"] = A([o.name for o in front]); j = join(fa); off = np.cumsum([0] + [len(a["P"]) for a in fa]); W.update({f"front.{k}": j[k] for k in ("T", "fl", "da", "k", "part")}); Ps, Ns = [], []
for f in range(0, shot5.N, 2):
    S.at_frame(f); bpy.context.view_layer.update(); p, n = [], []
    for o, a in zip(front, fa): b = moved(arrays_like(o, a) if False else {**a, "P": (lambda c: (o.data.vertices.foreach_get("co", c), c.reshape(-1, 3)[a["v"]])[1])(np.empty(len(o.data.vertices) * 3, F))}, M4(o)); p.append(b["P"])
    P = np.concatenate(p); T = j["T"]; fn = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]); N = np.zeros_like(P); [np.add.at(N, T[:, c], fn) for c in range(3)]; Ps.append(P); Ns.append(N / (np.linalg.norm(N, axis=1, keepdims=True) + 1e-12))
W["front.P"], W["front.N"] = A(Ps, F), A(Ns, F); W["lines"] = S.ship.lines()["seg"]; W["flower"] = A([(math.sin(1.4 * 0 + i), 0) for i in range(3)])
im = next(n.image for m in bpy.data.materials if m.name.startswith("hull") and m.node_tree for n in m.node_tree.nodes if n.type == "TEX_IMAGE"); w, h = im.size; a = np.empty(w * h * 4, F); im.pixels.foreach_get(a); a = a.reshape(h, w, 4)[::-1, :, :3]; k = max(1, w // 2048); a = a[:h // k * k, :w // k * k].reshape(h // k, k, w // k, k, 3).mean((1, 3)); print("hull picture", w, h, im.colorspace_settings.name, a.mean()); W["hull.tint"] = a.astype(np.float16)
np.savez(os.path.join(out, "bay.npz"), **D); np.savez(os.path.join(out, "poses.npz"), **W); print("OUT", {k: x.shape for k, x in {**D, **W}.items()}, flush=True)
