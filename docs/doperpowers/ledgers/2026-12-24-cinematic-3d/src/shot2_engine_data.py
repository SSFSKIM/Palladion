"""Shot 2 as arrays and baked pictures for the SDK script shot2_engine.py. Runs in Blender over the target's own build(); nothing is rendered but the skin's pictures.
    blender -b --factory-startup --disable-autoexec -noaudio -t 16 -P src/shot2_engine_data.py -- <out> <frames 60,126,180,100-150> [bake]
<out>/still.npz .json   what never moves, merged by material, in the world:  <material>.v .n .f .uv
<out>/rigid.npz         what moves as it is: <object>.v .n .f .uv in its own space, <object>.m (samples, 7) place and quaternion, a quarter of a frame apart (times in `rt`), <object>.s scale
<out>/f####.npz         what bends, in the world: <object>/<slot>.v .n; hair locks and brows as points; eyes; lamps
<out>/bends.npz         its triangles and uvs;  hair.npz: the combed hair, knot and down in the head's space
<out>/skin-*.png        baked by Cycles: colour, roughness and normals of head and body, the eye, the scarf"""
import sys, os, json, math, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np, bpy, kit, shot2 as S2, to_palladion as TP
from mathutils import Matrix
import shot2_act as act_, shot2_set as set_
a = sys.argv[sys.argv.index("--") + 1:]; out = a[0]; fr = sorted({k for p in a[1].split(",") for k in (range(int(p.split("-")[0]), int(p.split("-")[1]) + 1) if "-" in p else [int(p)])}); bake = "bake" in a[2:]; F = np.float32; os.makedirs(out, exist_ok=True)
T0 = time.time(); v = kit.Variant("target", {}); kit.reset(S2.N, S2.FPS); S2.build(v, list(range(min(fr) - 1, max(fr) + 2))); s = bpy.context.scene; print("BUILT", round(time.time() - T0), flush=True)
for o in s.objects:                                       # the depsgraph a script asks is the viewport's: without this it hands out the coarse shapes
    for m in o.modifiers:
        if m.type == "SUBSURF" and m.levels != m.render_levels: print("LEVELS", o.name, m.levels, m.render_levels); m.levels = m.render_levels if o.name.startswith(("shirt", "cuff", "apron", "strap")) else min(m.render_levels, 1)
SKIP = ("smoke", "sky", "flame-shape")
def matof(o, m): return o.material_slots[m].material.name if m < len(o.material_slots) and o.material_slots[m].material else "none"
def shape(o, dg):
    ev = o.evaluated_get(dg); me = ev.to_mesh(); r = TP.corners(me); ev.to_mesh_clear(); return r
def bends(o): return any(m.type in ("ARMATURE", "MESH_CACHE", "LATTICE") for m in o.modifiers) and o.name.startswith(("GEO-rain", "shirt", "cuff", "apron", "strap", "buckle"))
obs = [o for o in s.objects if o.type in ("MESH", "CURVE") and not o.hide_render and not o.name.startswith(SKIP)]
s.frame_set(fr[0]); M0 = {o.name: np.array(o.matrix_world) for o in obs}; s.frame_set(fr[-1] if len(fr) > 1 else fr[0] + 7); M1 = {o.name: np.array(o.matrix_world) for o in obs}
soft = [o for o in obs if bends(o)]; rigid = [o for o in obs if o not in soft and (np.abs(M0[o.name] - M1[o.name]).max() > 1e-6 or o.name.startswith("mote"))]; still = [o for o in obs if o not in soft and o not in rigid]; print("SOFT", [o.name for o in soft], "RIGID", [o.name for o in rigid if not o.name.startswith("mote")], len(rigid), "STILL", len(still), flush=True)
J = dict(frames=fr, materials={}, lamps=[]); dg = bpy.context.evaluated_depsgraph_get(); G = {}
for o in obs:
    for sl in o.material_slots:
        if sl.material and sl.material.name not in J["materials"]: J["materials"][sl.material.name] = TP.material(sl.material)
def rot(M, no): N = np.linalg.inv(M[:3, :3]); q = no @ N; return q / (np.linalg.norm(q, axis=1, keepdims=True) + 1e-12)
for o in still:
    vi, co, no, uv, mi = shape(o, dg); M = np.array(o.matrix_world); W, N = co @ M[:3, :3].T + M[:3, 3], rot(M, no); flip = np.linalg.det(M[:3, :3]) < 0
    for m in np.unique(mi) if len(mi) else ():
        q = np.repeat(mi == m, 3); f0, tri = TP.weld(vi[q], N[q], uv[q] if uv is not None else None); tri = tri[:, ::-1] if flip else tri; g = G.setdefault(matof(o, m) + ("" if uv is not None else "~"), [[], [], [], [], 0]); g[0].append(W[vi[q][f0]]); g[1].append(N[q][f0]); g[2].append(tri + g[4]); g[4] += len(f0)
        if uv is not None: g[3].append(uv[q][f0])
np.savez(f"{out}/still.npz", **{k + e: x for k, g in G.items() for e, x in ((".v", np.concatenate(g[0]).astype(F)), (".n", np.concatenate(g[1]).astype(F)), (".f", np.concatenate(g[2]).astype(np.uint32)), (".uv", np.concatenate(g[3]).astype(F) if g[3] else np.zeros((0, 2), F)))}); print("STILL", {k: g[4] for k, g in G.items() if g[4] > 3000}, flush=True)
R, keyed = {}, {}
for o in rigid:
    vi, co, no, uv, mi = shape(o, dg)
    for m in np.unique(mi): q = np.repeat(mi == m, 3); f0, tri = TP.weld(vi[q], no[q], uv[q] if uv is not None else None); k = f"{o.name}/{matof(o, m)}"; R[k + ".v"], R[k + ".n"], R[k + ".f"] = co[vi[q][f0]].astype(F), no[q][f0].astype(F), tri.astype(np.uint32); R[k + ".uv"] = uv[q][f0].astype(F) if uv is not None else np.zeros((0, 2), F)
# hair at rest in the head's space
H = {}; hh = bpy.data.objects["combed"].parent
def strands(o, ev=None):
    d = (ev or o).data; n = len(d.points); P = np.empty(n * 3, F); d.attributes["position"].data.foreach_get("vector", P); r = np.empty(n, F); d.attributes["radius"].data.foreach_get("value", r); k = len(d.curves); return P.reshape(k, -1, 3), r.reshape(k, -1)
for n in ("combed", "knot", "baby"): H[n + ".P"], H[n + ".r"] = strands(bpy.data.objects[n])
np.savez(f"{out}/hair.npz", **H); locks = [o for o in s.objects if o.type == "CURVES" and o.name.startswith(("lock", "brow"))]; B = {}
print("HAIR", {k: x.shape for k, x in H.items()}, [o.name for o in locks], flush=True)
lamps = [o for o in s.objects if o.type == "LIGHT"]; flame = bpy.data.objects["flame"]; cam = s.camera; rt = []; Rm = {o.name: [] for o in rigid}; Hm, Fm, Cm, Lm = [], [], [], {o.name: [] for o in lamps}
pose = lambda m: (lambda p, q, sc: [*p, q.x, q.y, q.z, q.w, *sc])(*m.decompose())
for f in fr:
    t0 = time.time()
    for d in range(4):
        s.frame_set(f, subframe=d / 4); rt.append(f + d / 4)
        for o in rigid: Rm[o.name].append(pose(o.matrix_world))
        Hm.append(pose(hh.matrix_world)); Fm.append(pose(flame.matrix_world)); c = cam.data; Cm.append([*pose(cam.matrix_world)[:7], c.lens, c.dof.focus_distance, c.lens * 1e-3 / (2 * c.dof.aperture_fstop)])
        for o in lamps: Lm[o.name].append([*pose(o.matrix_world), o.data.energy])
    s.frame_set(f); dg = bpy.context.evaluated_depsgraph_get(); D = {}
    for o in soft:
        vi, co, no, uv, mi = shape(o, dg); M = np.array(o.matrix_world); W, N = co @ M[:3, :3].T + M[:3, 3], rot(M, no)
        for m in np.unique(mi):
            k = f"{o.name}/{matof(o, m)}"
            if k + ".f" not in B: q = np.repeat(mi == m, 3); f0, tri = TP.weld(vi[q], N[q], uv[q] if uv is not None else None); B[k + ".f"], B[k + ".uv"] = tri.astype(np.uint32), uv[q][f0].astype(F) if uv is not None else np.zeros((0, 2), F); keyed[k] = (np.nonzero(q)[0][f0])
            if o.modifiers and any(x.type == "BEVEL" for x in o.modifiers): q = np.repeat(mi == m, 3); i, D[k + ".f"] = (lambda t: (np.nonzero(q)[0][t[0]], t[1].astype(np.uint32)))(TP.weld(vi[q], N[q], uv[q] if uv is not None else None)); D[k + ".uv"] = uv[i].astype(F) if uv is not None else np.zeros((0, 2), F)      # a bevel by angle: other corners in every frame
            else: i = keyed[k]
            D[k + ".v"], D[k + ".n"] = W[vi[i]].astype(F), N[i].astype(np.float16)
    for o in locks: P, r = strands(o, o.evaluated_get(dg)); M = np.array(o.matrix_world); D[o.name + ".P"] = (P @ M[:3, :3].T + M[:3, 3]).astype(F); B[o.name + ".r"] = r
    np.savez(f"{out}/f{f:04d}.npz", **D); print(f"DONE frame {f} {time.time() - t0:.1f}s", flush=True)
R["rt"] = np.array(rt); R["head.m"], R["flame.m"], R["cam"] = np.array(Hm), np.array(Fm), np.array(Cm)
for o in rigid: R[o.name + ".m"] = np.array(Rm[o.name])
for o in lamps: R["lamp:" + o.name] = np.array(Lm[o.name]); l = o.data; J["lamps"].append(dict(name=o.name, type=l.type, color=list(l.color), size=[getattr(l, "size", 0), getattr(l, "size_y", 0)], shape=getattr(l, "shape", ""), radius=getattr(l, "shadow_soft_size", 0), cone=getattr(l, "spot_size", 0), blend=getattr(l, "spot_blend", 0), angle=getattr(l, "angle", 0), only=o.light_linking.receiver_collection.name if o.light_linking.receiver_collection else None))
np.savez(f"{out}/rigid.npz", **R); np.savez(f"{out}/bends.npz", **B); json.dump(J, open(f"{out}/scene.json", "w"), indent=1); print("EXPORTED", round(time.time() - T0), flush=True)
if bake:
    s.render.engine = "CYCLES"; s.cycles.device = "CPU"; s.cycles.samples = 4; s.render.use_motion_blur = False; s.render.bake.margin = 12; s.render.bake.use_selected_to_active = False
    for name, size, kinds in (("GEO-rain-head", 4096, ("DIFFUSE", "ROUGHNESS", "NORMAL")), ("GEO-rain-body", 2048, ("DIFFUSE", "ROUGHNESS", "NORMAL")), ("GEO-rain-eyes", 2048, ("DIFFUSE",)), ("GEO-rain-scarf", 2048, ("DIFFUSE", "ROUGHNESS"))):
        o = bpy.data.objects[name]; mt = o.material_slots[0].material; nt = mt.node_tree; bs = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"); keep = bs.inputs["Metallic"].default_value; bs.inputs["Metallic"].default_value = 0; ln = [l.from_socket for l in bs.inputs["Subsurface Weight"].links]; sw = bs.inputs["Subsurface Weight"].default_value; bs.inputs["Subsurface Weight"].default_value = 0; uvl = o.data.uv_layers; u = np.empty(len(o.data.loops) * 2, F); uvl.active.uv.foreach_get("vector", u); u = u.reshape(-1, 2); tile = np.floor(u.mean(0)); wide = 2 if name.endswith('body') else 1;       # the body lies on two tiles side by side: one picture twice as wide
        print("UV", name, u.min(0), u.max(0), tile, flush=True)
        nw = uvl.new(name="tile"); nw.uv.foreach_set("vector", ((u - tile) / (wide, 1)).ravel()); uvl.active = nw
        for ob in s.objects: ob.select_set(False)
        o.select_set(True); bpy.context.view_layer.objects.active = o
        for kind in kinds:
            im = bpy.data.images.new(f"{name}-{kind}", size * wide, size, float_buffer=kind == "NORMAL"); im.colorspace_settings.name = "sRGB" if kind == "DIFFUSE" else "Non-Color"; n = nt.nodes.new("ShaderNodeTexImage"); n.image = im; nt.nodes.active = n
            for x in nt.nodes: x.select = x == n
            t0 = time.time(); bpy.ops.object.bake(type=kind, **({"pass_filter": {"COLOR"}} if kind == "DIFFUSE" else {}), uv_layer="tile", use_clear=True); im.filepath_raw = f"{out}/skin-{name[9:]}-{kind.lower()}.png"; im.file_format = "PNG"; im.save(); nt.nodes.remove(n); print("BAKED", name, kind, round(time.time() - t0, 1), flush=True)
        bs.inputs["Subsurface Weight"].default_value = sw; bs.inputs["Metallic"].default_value = keep
print("ALL", round(time.time() - T0), flush=True)
