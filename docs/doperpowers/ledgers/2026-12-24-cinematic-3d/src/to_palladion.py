"""A built shot as data that an SDK script reads: <out>/shot.json + <out>/shot.npz. Called by run.py's --export, inside our Blender.

shot.json
  fps, frames [first, last], unit ("1 unit = ...": the shot's own), size [1920, 1080]
  nodes   {name: {parent: name | null, table: key | null, still: [16 numbers, row major] | null}}  the things that move (animated objects and
          empties). `table` is (samples, 10): place, quaternion (x, y, z, w; its sign follows on), scale, `per_frame` samples a frame from the
          first frame on, relative to the parent node.
  meshes  {key: {vertices, triangles, uv: bool, deforms: bool, per_frame}}   arrays <key>.v .n .f [.uv]; a deforming one's .v .n are (samples, n, 3)
  parts   [{name, mesh, material, node: name | null, at: [16]}]              one for each object and material; `at` relative to the node.
          Things that share a mesh, a material and a node are one entry with `copies: n` and the array <name>.at (n, 16).
  materials {name: {color (linear), metalness, roughness, opacity, transmission, ior, emission, coat, images: [...], procedural: [...]}}
  camera  arrays camera.table (samples, 11): place 3, quaternion 4 (x, y, z, w; looks along -z), vertical fov (radians), focus distance, lens
          radius, roll-free always 0; `per_frame`
  lamps   [{name, kind, at: [16], size, color (linear, brightest 1), radiance, lumens | lux, spread, ...}] in the engine's units, so that with
          EV100 = -log2(1.2) the engine's light is Cycles' own, number by number (`AREA` was measured: see notes/engine.md)
  world   {over, horizon, ground: linear radiance, from the picture of the surroundings or the one colour}"""
import bpy, json, math, os
import numpy as np
from mathutils import Matrix, Vector
AREA = 1 / math.pi                            # measured in Blender 5.2: an area lamp of P watts has the radiance P / (pi * its area), so P watts are P of the engine's lumens


def mat16(m): return [round(float(x), 9) for r in m for x in r]

def pose(m):
    p, q, s = m.decompose(); return [*p, q.x, q.y, q.z, q.w, *s]

def moves(o):
    if o.constraints or (o.parent and o.parent_type != "OBJECT"): return True
    a = o.animation_data
    return bool(a and (a.action or a.drivers or a.nla_tracks))

def deforms(o):
    sk = getattr(o.data, "shape_keys", None)
    return bool((sk and sk.animation_data) or (o.data.animation_data and o.data.animation_data.action) or any(m.type in {"ARMATURE", "NODES", "CLOTH", "OCEAN", "HOOK", "LATTICE", "WAVE", "MESH_DEFORM", "SIMPLE_DEFORM", "MESH_SEQUENCE_CACHE", "SURFACE_DEFORM"} for m in o.modifiers))

def corners(me):
    "per triangle corner: place, normal, uv; and the material of each triangle"
    me.calc_loop_triangles(); T = len(me.loop_triangles)
    vi, li, mi = np.empty(T * 3, np.int32), np.empty(T * 3, np.int32), np.empty(T, np.int32)
    me.loop_triangles.foreach_get("vertices", vi); me.loop_triangles.foreach_get("loops", li); me.loop_triangles.foreach_get("material_index", mi)
    co = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get("co", co); no = np.empty(len(me.loops) * 3, np.float32); me.corner_normals.foreach_get("vector", no)
    uv = None
    if me.uv_layers.active: uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers.active.uv.foreach_get("vector", uv); uv = uv.reshape(-1, 2)[li]
    return vi, co.reshape(-1, 3), no.reshape(-1, 3)[li], uv, mi

def weld(vi, n, uv):
    "corners with the same vertex, normal and uv are one: (which corner stands for each, the triangles)"
    k = np.concatenate([vi[:, None], np.round(n * 512).astype(np.int32)] + ([np.round(uv * 8192).astype(np.int32)] if uv is not None else []), 1)
    k = np.ascontiguousarray(k).view(np.dtype((np.void, k.dtype.itemsize * k.shape[1]))).ravel(); _, first, inv = np.unique(k, return_index=True, return_inverse=True)
    return first, inv.reshape(-1, 3).astype(np.uint32)

def material(m):
    out = dict(color=[.8, .8, .8], metalness=0., roughness=.5, opacity=1., transmission=0., ior=1.5, coat=0., emission=[0, 0, 0], images=[], procedural=[])
    if m is None or not m.node_tree: return out
    b = next((n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
    if b is None:
        e = next((n for n in m.node_tree.nodes if n.type == "EMISSION"), None)
        if e is not None: s = e.inputs[1].default_value; out["emission"] = [float(x) * s for x in e.inputs[0].default_value[:3]]
        out["procedural"].append("no Principled node"); return out
    g = lambda n: b.inputs[n].default_value
    out.update(color=[float(x) for x in g("Base Color")[:3]], metalness=float(g("Metallic")), roughness=float(g("Roughness")), opacity=float(g("Alpha")), transmission=float(g("Transmission Weight")), ior=float(g("IOR")), coat=float(g("Coat Weight")), emission=[float(x) * g("Emission Strength") for x in g("Emission Color")[:3]])
    def up(sock, seen):
        for l in sock.links:
            n = l.from_node
            if n.name in seen: continue
            seen.add(n.name); yield n
            for i in n.inputs: yield from up(i, seen)
    for s in b.inputs:
        if not s.is_linked: continue
        ns = list(up(s, set())); ims = [n for n in ns if n.type == "TEX_IMAGE" and n.image]
        for n in ims:
            src = [q for q in up(n.inputs[0], set())]; mp = next((q for q in src if q.type == "MAPPING"), None); tc = next((q for q in src if q.type in ("TEX_COORD", "UVMAP")), None)
            which = next((l.from_socket.name for q in src if q.type == "TEX_COORD" for o in q.outputs for l in o.links), "UV")
            out["images"].append(dict(to=s.name, file=bpy.path.abspath(n.image.filepath), data=n.image.colorspace_settings.name == "Non-Color", through=sorted({q.type for q in ns} - {"TEX_IMAGE", "MAPPING", "TEX_COORD"}), coord=which, direct=s.links[0].from_node == n,
                                      scale=list(mp.inputs["Scale"].default_value) if mp else [1, 1, 1], loc=list(mp.inputs["Location"].default_value) if mp else [0, 0, 0], rot=list(mp.inputs["Rotation"].default_value) if mp else [0, 0, 0]))
        rest = sorted({q.type for q in ns if q.type.startswith("TEX_") and q.type not in ("TEX_IMAGE", "TEX_COORD")})
        if rest: out["procedural"].append(f"{s.name}: {', '.join(rest)}")
    return out

def lamp(o, scale):
    l = o.data; c = np.array(l.color[:]); top = max(c.max(), 1e-9); m = o.matrix_world; d = dict(name=o.name, at=mat16(m), color=[float(x) for x in c / top])
    if l.type == "AREA":
        w, h = l.size * scale[0], (l.size_y if l.shape in ("RECTANGLE", "ELLIPSE") else l.size) * scale[1]; a = w * h * (math.pi / 4 if l.shape in ("DISK", "ELLIPSE") else 1); L = AREA * l.energy * top / a
        d.update(kind="rectangle" if l.shape in ("SQUARE", "RECTANGLE") else "disc", size=[w, h], radiance=L, lumens=math.pi * a * L, spread=l.spread)
    elif l.type == "SUN": d.update(kind="sun", lux=float(l.energy * top), angle=l.angle)
    else: d.update(kind=l.type.lower(), radius=l.shadow_soft_size, watts=float(l.energy * top), radiance_at_1=float(l.energy * top / (4 * math.pi ** 2)), cone=getattr(l, "spot_size", 0), blend=getattr(l, "spot_blend", 0))
    return d

def world():
    w = bpy.context.scene.world; out = dict(over=[0, 0, 0], horizon=[0, 0, 0], ground=[0, 0, 0], picture=None)
    if not w or not w.node_tree: return out
    b = next((n for n in w.node_tree.nodes if n.type == "BACKGROUND" and any(l.from_node.type == "TEX_ENVIRONMENT" or l.from_node.type == "VECT_MATH" for l in n.inputs[0].links)), None); e = next((n for n in w.node_tree.nodes if n.type == "TEX_ENVIRONMENT"), None)
    b0 = next((n for n in w.node_tree.nodes if n.type == "BACKGROUND"), None)
    if e is not None and e.image:
        im = e.image; W, H = im.size; a = np.empty(W * H * 4, np.float32); im.pixels.foreach_get(a); a = a.reshape(H, W, 4)[..., :3]; s = b.inputs[1].default_value if b else 1.
        row = a.mean(1); up = np.sin(np.pi * ((np.arange(H) + .5) / H - .5)); cs = np.cos(np.pi * ((np.arange(H) + .5) / H - .5))              # rows go up; the engine's sky is ground below, horizon + (over - horizon) * up above
        A = np.stack([1 - up, up], 1)[up > 0]; ww = cs[up > 0][:, None] ** .5; fit = np.linalg.lstsq(A * ww, row[up > 0] * ww, rcond=None)[0].clip(0); gr = (row * cs[:, None])[up < 0].sum(0) / cs[up < 0].sum()
        out.update(over=[float(x) * s for x in fit[1]], horizon=[float(x) * s for x in fit[0]], ground=[float(x) * s for x in gr], picture=im.filepath)
    elif (r := next((n for n in w.node_tree.nodes if n.type == "VALTORGB"), None)) is not None and len(r.color_ramp.elements) == 3 and b0 is not None:      # kit.sky3
        g, h, o = ([float(x) * b0.inputs[1].default_value for x in e_.color[:3]] for e_ in r.color_ramp.elements); out.update(over=o, horizon=h, ground=g)
    else:
        b = b0
        if b: c = [float(x) * b.inputs[1].default_value for x in b.inputs[0].default_value[:3]]; out.update(over=c, horizon=c, ground=c)
    return out

def thin(t, per, fine=2e-4):
    "the fewest samples a frame whose straight lines stay within a hair of all of them"
    n = len(t)
    for p in (1, 2, 4):
        if per % p or p >= per: continue
        s = per // p; x = np.arange(n) / s; j = np.minimum(x.astype(int), (n - 1) // s - 1).clip(0); f = (x - j)[:, None]; k = t[::s]
        if len(k) < 2: continue
        if np.abs(k[j] * (1 - f) + k[j + 1] * f - t)[: (n - 1) // s * s + 1].max() < fine * max(1., np.abs(t[:, :3]).max() * .02): return k, p
    return t, per


def export(out, shot, v, frames, per=8, unit=None):
    s = bpy.context.scene; os.makedirs(out, exist_ok=True); arr = {}; first, last = min(frames), max(frames)
    J = dict(shot=shot, variant=v.name, fps=s.render.fps, frames=[first, last], size=[1920, 1080], unit=unit, nodes={}, meshes={}, parts=[], materials={}, lamps=[])
    s.frame_set(first); obs = [o for o in s.objects if not o.hide_render]
    movers = [o for o in s.objects if o.type != "CAMERA" and o.type != "LIGHT" and moves(o)]; mv = set(movers)
    def node_of(o):
        while o is not None and o not in mv: o = o.parent
        return o
    bend = [o for o in obs if o.type in ("MESH", "CURVE") and deforms(o)]; cam = s.camera
    # the still shape of everything, at the first frame
    dg = bpy.context.evaluated_depsgraph_get(); groups = {}; tri = 0
    for o in obs:
        if o.type not in ("MESH", "CURVE", "SURFACE", "META"): continue
        key = o.data.name if not o.modifiers and o not in bend else o.name; ev = o.evaluated_get(dg)
        if key + "/0" not in J["meshes"] and not any(k.startswith(key + "/") for k in J["meshes"]):
            me = ev.to_mesh(); vi, co, no, uv, mi = corners(me)
            for m in np.unique(mi) if len(mi) else []:
                sel = np.repeat(mi == m, 3); first_, f = weld(vi[sel], no[sel], uv[sel] if uv is not None else None); k = f"{key}/{m}"; arr[k + ".v"], arr[k + ".n"], arr[k + ".f"] = co[vi[sel][first_]], no[sel][first_], f
                if uv is not None: arr[k + ".uv"] = uv[sel][first_]
                J["meshes"][k] = dict(vertices=len(first_), triangles=len(f), uv=uv is not None, deforms=o in bend, per_frame=0)
                if o in bend: o["_weld"] = 1; WELD[k] = (sel, first_)
            ev.to_mesh_clear()
        n = node_of(o); rel = (n.matrix_world.inverted() @ o.matrix_world) if n else o.matrix_world.copy()
        for k in [k for k in J["meshes"] if k.rsplit("/", 1)[0] == key]:
            slot = int(k.rsplit("/", 1)[1]); sl = o.material_slots[slot].material if slot < len(o.material_slots) else None; mn = sl.name if sl else "none"
            if mn not in J["materials"]: J["materials"][mn] = material(sl)
            groups.setdefault((k, mn, n.name if n else None), []).append((o.name, rel)); tri += J["meshes"][k]["triangles"]
    for (k, mn, n), L in groups.items():
        p = dict(name=L[0][0], mesh=k, material=mn, node=n, at=mat16(L[0][1]))
        if len(L) > 1: p["copies"] = len(L); arr[f"{L[0][0]}@{mn}.at"] = np.array([mat16(m) for _, m in L], np.float64)
        J["parts"].append(p)
    # what moves
    S = (last - first) * per + 1; T = {o.name: np.empty((S, 10)) for o in movers}; C = np.empty((S, 10)); D = {}
    for i in range(S):
        f = first + i / per; s.frame_set(int(math.floor(f)), subframe=f - math.floor(f))
        for o in movers: pn = node_of(o.parent); T[o.name][i] = pose((pn.matrix_world.inverted() @ o.matrix_world) if pn else o.matrix_world)
        m = cam.matrix_world; cd = cam.data; p, q, _ = m.decompose(); C[i] = [*p, q.x, q.y, q.z, q.w, 2 * math.atan(cd.sensor_width * 9 / 16 / 2 / cd.lens), cd.dof.focus_distance, cd.lens * 1e-3 / (2 * cd.dof.aperture_fstop) if cd.dof.use_dof else 0.]
        if bend and i % (per // BEND) == 0:
            dg = bpy.context.evaluated_depsgraph_get()
            for o in bend:
                ev = o.evaluated_get(dg); me = ev.to_mesh(); vi, co, no, uv, mi = corners(me)
                for k in [k for k in J["meshes"] if k.rsplit("/", 1)[0] == o.name]: sel, fi = WELD[k]; D.setdefault(k, []).append((co[vi[sel][fi]].copy(), no[sel][fi].copy()))
                ev.to_mesh_clear()
    for o in movers:
        t = T[o.name]
        for i in range(1, S):
            if (t[i, 3:7] * t[i - 1, 3:7]).sum() < 0: t[i, 3:7] *= -1
        pn = node_of(o.parent); still = np.abs(t - t[0]).max() < 1e-7; k, p = thin(t, per)
        if not still: arr[f"node.{o.name}"] = k
        J["nodes"][o.name] = dict(parent=pn.name if pn else None, table=None if still else f"node.{o.name}", per_frame=p, still=[float(x) for x in t[0]] if still else None)
    for i in range(1, S):
        if (C[i, 3:7] * C[i - 1, 3:7]).sum() < 0: C[i, 3:7] *= -1
    arr["camera.table"], p = thin(C, per, 1e-5); J["camera"] = dict(per_frame=p)
    for k, L in D.items(): arr[k + ".v"], arr[k + ".n"] = np.stack([a for a, _ in L]), np.stack([b for _, b in L]); J["meshes"][k]["per_frame"] = BEND
    s.frame_set(first); J["lamps"] = [lamp(o, o.matrix_world.to_scale()) for o in s.objects if o.type == "LIGHT" and not o.hide_render]; J["world"] = world()
    json.dump(J, open(os.path.join(out, "shot.json"), "w"), indent=1); np.savez(os.path.join(out, "shot.npz"), **arr)
    print(f"EXPORTED {shot} {v.name}: {len(J['parts'])} parts, {len(J['meshes'])} meshes, {tri} triangles drawn, {len(movers)} movers, {len(bend)} bending, {sum(a.nbytes for a in arr.values()) / 1e6:.0f} MB -> {out}", flush=True)
WELD = {}; BEND = 2
