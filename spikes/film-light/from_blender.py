"""A stretch of a Blender scene's frames as the light study's program reads it (stage.md).

    blender -b FILE -P from_blender.py -- FIRST COUNT MOMENTS OUT

The scene is read as a render engine gets it (modifiers and subdivision at their render levels, hidden things left out, instances), at the middle of
each of MOMENTS equal parts of the scene's own shutter. Lengths stay in Blender's units. What a stage cannot hold is named in the last line.
"""
import hashlib, math, os, sys, time, traceback
import bpy
import numpy as np

PI = math.pi
VERTEX = np.dtype([("p", "<f4", 3), ("normal", "<u4"), ("color", "<u4"), ("uv", "<f4", 2), ("pad", "<f4")])
lost = {}  # what the stage cannot hold: {what: the names it is so for}


def lose(what, name=""):
    names = lost.setdefault(what, [])
    if name and name not in names: names.append(name)


def octahedral(n):
    size = np.linalg.norm(n, axis=1, keepdims=True)
    n = np.where(size > 0, n / np.where(size > 0, size, 1), [0, 0, 1])
    n = n / np.abs(n).sum(1, keepdims=True)
    x, y, below = n[:, 0], n[:, 1], n[:, 2] < 0
    x, y = np.where(below, (1 - np.abs(y)) * np.where(x >= 0, 1, -1), x), np.where(below, (1 - np.abs(x)) * np.where(y >= 0, 1, -1), y)
    q = lambda v: np.rint(np.clip(v, -1, 1) * 32767).astype(np.int32).astype(np.uint32) & 0xffff
    return q(x) | q(y) << 16


# ---- shapes ----------------------------------------------------------------------------------------------------------------------------
class Shapes:
    """Equal shapes are one, whichever objects and moments they come from. A mesh that only bends keeps its triangles and its corners, so that a
    triangle's number means the same place on it at every moment."""

    def __init__(self):
        self.vertices, self.indices, self.records = [], [], []
        self.nvertices = self.nindices = 0
        self.of, self.lists, self.cuts, self.last = {}, {}, {}, {}

    def meshed(self, name, mesh):
        """[(slot, shape)] of a mesh, one for each material slot that has faces."""
        points = np.empty(len(mesh.vertices) * 3, np.float32)
        mesh.vertices.foreach_get("co", points)
        corner = np.empty(len(mesh.loops), np.int32)
        mesh.loops.foreach_get("vertex_index", corner)
        normals = np.empty(len(mesh.loops) * 3, np.float32)
        mesh.corner_normals.foreach_get("vector", normals)
        starts, slots = np.empty(len(mesh.polygons), np.int32), np.empty(len(mesh.polygons), np.int32)
        mesh.polygons.foreach_get("loop_start", starts), mesh.polygons.foreach_get("material_index", slots)
        kin = (name, digest(corner, starts, slots))
        whole = digest(points, normals), kin
        if whole in self.of: return self.of[whole]
        points, codes = points.reshape(-1, 3), octahedral(normals.reshape(-1, 3))
        # A modifier that is worked out anew for a thing that moves rounds anew: that is no new shape.
        was = self.last.get(kin)
        if was and np.abs(was[0] - points).max() <= 5e-6 * np.ptp(points, axis=0).max() and not apart(was[1], codes): return was[2]
        cut = self.cuts.get(kin)
        if cut is None or any(apart(codes[first[same]], codes[loops]) for _, loops, first, same, _ in cut): cut = self.cuts[kin] = self.cut(mesh, corner, codes, slots)
        shapes = []
        for slot, _, first, _, at in cut:
            v = np.zeros(len(first), VERTEX)
            v["p"], v["normal"], v["color"] = points[corner[first]], codes[first], 0xffffffff
            key = digest(v, np.array(at))
            if key not in self.of:
                self.of[key] = len(self.records)
                self.records.append((self.nvertices, len(v), *at))
                self.vertices.append(v)
                self.nvertices += len(v)
            shapes.append((slot, self.of[key]))
        self.of[whole], self.last[kin] = shapes, (points, codes, shapes)
        return shapes

    def cut(self, mesh, corner, codes, slots):
        """How the mesh is cut: for each slot its loops (three a triangle), the loop that stands for each vertex, each loop's vertex, and where its list
        of triangles lies. Corners of one point with one normal are one vertex."""
        mesh.calc_loop_triangles()
        loops, polygons = np.empty(len(mesh.loop_triangles) * 3, np.int32), np.empty(len(mesh.loop_triangles), np.int32)
        mesh.loop_triangles.foreach_get("loops", loops), mesh.loop_triangles.foreach_get("polygon_index", polygons)
        loops, slots = loops.reshape(-1, 3), slots[polygons]
        out = []
        for slot in np.unique(slots):
            mine = loops[slots == slot].ravel()
            _, first, same = np.unique(corner[mine].astype(np.uint64) << 32 | codes[mine], return_index=True, return_inverse=True)
            # Vertices in the order in which the triangles meet them.
            order = np.argsort(first)
            rank = np.empty_like(order)
            rank[order] = np.arange(len(order))
            first, same = mine[first[order]], rank[same.ravel()].astype(np.uint32)
            key = digest(same)
            if key not in self.lists:
                self.lists[key] = self.nindices
                self.indices.append(same)
                self.nindices += len(same)
            out.append((int(slot), mine, first, same, (self.lists[key], len(same) // 3)))
        return out


def digest(*arrays):
    h = hashlib.blake2b(digest_size=16)
    for a in arrays: h.update(np.int64(a.size).tobytes()), h.update(a.tobytes())
    return h.digest()


def apart(a, b):
    """Whether two rows of normals differ by more than their rounding."""
    d = [np.abs(((a >> s) & 0xffff).astype(np.int16).astype(np.int32) - ((b >> s) & 0xffff).astype(np.int16)).max(initial=0) for s in (0, 16)]
    return max(d) > 4


# ---- materials ---------------------------------------------------------------------------------------------------------------------------
def record(base=(.8, .8, .8), metal=0., rough=1., ior=1.5):
    m = np.zeros(32, np.float32)
    m[0:3], m[3], m[7], m[11], m[13], m[16:21] = base, metal, rough, 1, ior, -1
    return m


def value(node, name, where, usual=None):
    """An input's own value; a picture or formula behind it is not held."""
    i = node.inputs.get(name)
    if i is None: return usual
    if i.is_linked: lose(f"what is linked to '{name}' (its own value is taken)", where)
    v = i.default_value
    return tuple(v)[:3] if hasattr(v, "__len__") else v


def material(mat):
    if mat is None: return record(ior=1.)  # Cycles draws faces without a material as plain matte
    m, tree, where = record(), mat.node_tree, mat.name
    out = tree and tree.get_output_node("CYCLES")
    if not out:
        m[0:3], m[3], m[7] = mat.diffuse_color[:3], mat.metallic, mat.roughness
        lose("materials without nodes (the viewport's values are taken)", where)
        return m
    behind = lambda socket: out.inputs[socket].links[0].from_node if out.inputs[socket].is_linked else None
    if behind("Displacement"): lose("displacement", where)
    s, kind = behind("Surface"), ""
    if s: kind = s.bl_idname
    if kind == "ShaderNodeBsdfPrincipled":
        get = lambda name, usual=None: value(s, name, where, usual)
        level, ior = get("Specular IOR Level", .5), get("IOR", 1.5)
        if level != .5:  # Blender's: this much more or less than what the index mirrors straight on, which is another index
            f = math.sqrt(min(((ior - 1) / (ior + 1)) ** 2 * 2 * level, .99))
            ior = (1 + f) / (1 - f)
        m[0:3], m[3], m[7], m[11], m[12], m[13] = get("Base Color"), get("Metallic"), get("Roughness"), get("Alpha", 1.), get("Transmission Weight", 0.), ior
        m[4:7] = np.array(get("Emission Color", (0, 0, 0))) * get("Emission Strength", 0.)
        m[28], m[29] = get("Coat Weight", 0.), get("Coat Roughness", 0.)
        if get("Thin Wall", 0): m.view(np.uint32)[14] |= 1
        matte = m[3] < 1 and m[12] < 1
        for name, holds, plain in (("Diffuse Roughness", matte, 0.), ("Subsurface Weight", matte, 0.), ("Specular Tint", True, (1., 1., 1.)), ("Anisotropic", True, 0.),
                                   ("Coat IOR", m[28] > 0, 1.5), ("Coat Tint", m[28] > 0, (1., 1., 1.)), ("Sheen Weight", True, 0.), ("Thin Film Thickness", True, 0.)):
            if holds and get(name, plain) != plain: lose(name, where)
        for name in ("Normal", "Coat Normal", "Tangent"):
            if s.inputs.get(name) and s.inputs[name].is_linked: lose(f"what is linked to '{name}'", where)
    elif kind == "ShaderNodeEmission":
        m[0:3], m[13], m[4:7] = 0, 1, np.array(value(s, "Color", where)) * value(s, "Strength", where)
    elif kind == "ShaderNodeBsdfDiffuse":
        m[0:3], m[13] = value(s, "Color", where), 1
    elif s:
        m[0:3], m[3], m[7] = mat.diffuse_color[:3], mat.metallic, mat.roughness
        lose(f"the shader {s.bl_label} (the viewport's values are taken)", where)
    v = behind("Volume")
    if v and v.bl_idname == "ShaderNodeVolumeAbsorption":
        m[8:11] = np.maximum(1 - np.array(value(v, "Color", where)), 0) * value(v, "Density", where)
    elif v: lose(f"the volume {v.bl_label}", where)
    return m


# ---- lamps, camera, sky ------------------------------------------------------------------------------------------------------------------
def emitted(tree, where):
    """What a lamp's or world's nodes multiply its own light by."""
    out = next((n for n in tree.nodes if n.bl_idname in ("ShaderNodeOutputLight", "ShaderNodeOutputWorld") and n.is_active_output), None) if tree else None
    if not out: return np.ones(3) if not tree or not tree.nodes else np.zeros(3)
    if "Volume" in out.inputs and out.inputs["Volume"].is_linked: lose("a volume", where)
    n = out.inputs["Surface"].links[0].from_node if out.inputs["Surface"].is_linked else None
    if n is None: return np.zeros(3)
    if n.bl_idname not in ("ShaderNodeEmission", "ShaderNodeBackground"):
        lose(f"the shader {n.bl_label}", where)
        return np.ones(3)
    return np.array(value(n, "Color", where)) * value(n, "Strength", where)


def lamp(ob, place):
    """20 floats: at, kind; x, size; y, flags; light, 0; way, 0."""
    l, o, name = ob.data, np.zeros(20, np.float32), ob.name
    if l.type not in ("AREA", "SUN"):
        lose(f"{l.type.lower()} lamps", name)
        return None
    if l.type == "AREA" and l.cycles.is_portal: return None
    light = np.array(l.color[:]) * l.energy * 2 ** l.exposure * (np.array(l.temperature_color[:]) if l.use_temperature else 1) * emitted(l.node_tree, name)
    o[11] = 2 if l.use_shadow else 0
    x, y, z = place[:3, 0], place[:3, 1], place[:3, 2] / np.linalg.norm(place[:3, 2])
    if l.type == "SUN":
        o[0:3], o[3], o[7], o[12:15] = z, 0, l.angle, light
    else:
        wide, tall = l.size, l.size if l.shape in ("SQUARE", "DISK") else l.size_y
        if l.shape in ("DISK", "ELLIPSE"):
            lose("round lamps (a rectangle of that area stands for each)", name)
            wide, tall = wide * math.sqrt(PI) / 2, tall * math.sqrt(PI) / 2
        if l.spread < PI * .999: lose("a lamp's spread", name)
        x, y = x * wide / 2, y * tall / 2
        area = 4 * np.linalg.norm(x) * np.linalg.norm(y)
        o[0:3], o[3], o[4:7], o[7], o[8:11], o[12:15], o[16:19] = place[:3, 3], 1, x, area, y, light / (PI * (area if l.normalize else 1)), -z
    for how in ("camera", "diffuse", "glossy", "transmission"):
        if getattr(ob, "visible_" + how) != (how != "camera"): lose("lamps the eye sees" if how == "camera" else f"lamps left out of {how} light", name)
    return o


def camera(scene, dg, ob, exposure):
    """20 floats: origin, perspective; ahead, near; across, exposure; down, aperture; focus, shift, 0."""
    c, k, r = ob.data, np.zeros(20, np.float32), scene.render
    if c.type not in ("PERSP", "ORTHO"): raise ValueError(f"a {c.type} camera")
    place = np.array(ob.matrix_world, np.float64)
    x, y, z = (place[:3, i] / np.linalg.norm(place[:3, i]) for i in range(3))
    part = r.resolution_percentage / 100
    p = np.array(ob.calc_matrix_camera(dg, x=int(r.resolution_x * part), y=int(r.resolution_y * part), scale_x=r.pixel_aspect_x, scale_y=r.pixel_aspect_y))
    wide, tall, eye = 2 / p[0, 0], 2 / p[1, 1], c.type == "PERSP"
    # The picture's middle, where the lens is shifted: at a distance of one, or beside the eye.
    middle = (x * p[0, 2] / p[0, 0] + y * p[1, 2] / p[1, 1]) if eye else -(x * p[0, 3] / p[0, 0] + y * p[1, 3] / p[1, 1])
    k[0:3], k[3], k[4:7], k[7] = place[:3, 3] + (0 if eye else middle), eye, -z + (middle if eye else 0), c.clip_start
    k[8:11], k[11], k[12:15], k[16] = x * wide, exposure, -y * tall, 1
    if c.dof.use_dof:
        d, eyes = c.dof, np.linalg.inv(np.column_stack([x, y, z]))
        k[15] = (c.lens * 1e-3 if eye else 1) / max(d.aperture_fstop, 1e-5)  # Cycles takes the lens's millimetres for thousandths of a unit
        k[16] = abs((eyes @ (np.array(d.focus_object.evaluated_get(dg).matrix_world)[:3, 3] - place[:3, 3]))[2]) if d.focus_object else d.focus_distance
        if d.focus_object and d.focus_subtarget: lose("a bone in focus (its object is)")
        if d.aperture_blades > 2 or d.aperture_ratio != 1: lose("a lens that is not round")
    return k


def sky(scene, exposure):
    """24 floats: overhead, horizon, ground, background, fill, lean."""
    s = np.zeros((6, 4), np.float32)
    if scene.world:
        light = emitted(scene.world.node_tree, "world") if scene.world.node_tree else np.array(scene.world.color[:])
        s[0:3, :3] = light
        if not scene.render.film_transparent: s[3, :3] = light * exposure
    return s.ravel()


# ---- the stretch -------------------------------------------------------------------------------------------------------------------------
def export(engine, dg, first, count, moments, out):
    began, scene = time.time(), dg.scene
    r = scene.render
    shutter = r.motion_blur_shutter if r.use_motion_blur else 0.
    opens = {"START": 0, "CENTER": -.5, "END": -1}[r.motion_blur_position] * shutter
    exposure = scene.cycles.film_exposure
    if r.use_motion_blur:
        if any(abs(p.location[1] - 1) > 1e-3 for p in r.motion_blur_shutter_curve.curves[0].points): lose("the shutter's curve")
        if scene.cycles.rolling_shutter_type != "NONE": lose("a rolling shutter")
    shapes, lamps, bodies, instants, materials = Shapes(), {}, {}, [], []
    for f in range(first, first + count):
        worn_materials = {}
        for m in range(moments):
            at = f + opens + shutter * (2 * m + 1) / (2 * moments)
            engine.frame_set(math.floor(at), subframe=at - math.floor(at))
            worn, lit, met = {}, {}, {}
            for i in dg.object_instances:
                if not i.show_self: continue
                ob = i.object
                place = np.array(i.matrix_world, np.float64)
                who = ob.name_full + (f" of {i.parent.name_full} {' '.join(str(n) for n in i.persistent_id if n != 0x7fffffff)}" if i.is_instance else "")
                if ob.type == "LIGHT":
                    if (l := lamp(ob, place)) is not None: lit[lamps.setdefault(who, len(lamps))] = l
                    continue
                if ob.type in ("EMPTY", "CAMERA", "ARMATURE", "LATTICE", "SPEAKER", "LIGHT_PROBE"): continue
                if ob.type not in ("MESH", "CURVE", "SURFACE", "META", "FONT"):
                    lose(f"{ob.type.lower()} objects", who)
                    continue
                for how in ("camera", "diffuse", "glossy", "transmission"):
                    if not getattr(ob, "visible_" + how): lose(f"things left out of {how} light", who)
                if ob.is_shadow_catcher or ob.is_holdout: lose("shadow catchers and holdouts", who)
                known = ob.name_full, ob.data.as_pointer()  # one mesh for all its instances
                if known not in met:
                    mesh = ob.to_mesh()
                    if not len(mesh.polygons) and len(mesh.vertices): lose("loose points and edges", who)
                    met[known] = shapes.meshed(ob.name_full, mesh) if len(mesh.polygons) else [], [s.material for s in ob.material_slots] or list(mesh.materials)
                    ob.to_mesh_clear()
                parts, slots = met[known]
                for slot, shape in parts:
                    mat = slots[min(slot, len(slots) - 1)] if slots else None
                    b = bodies.setdefault((who, slot), (len(bodies), len(bodies), 1 | (2 if ob.visible_shadow else 0), f"{who}/{mat.name if mat else 'none'}"))[0]
                    worn[b] = shape, place[:3].astype(np.float32).ravel()
                    if b not in worn_materials: worn_materials[b] = material(mat.evaluated_get(dg) if mat else None)
            instants.append((worn, lit, camera(scene, dg, scene.camera.evaluated_get(dg), exposure), sky(scene, exposure)))
        materials.append(worn_materials)
        print(f"frame {f}: {len(shapes.records)} shapes, {time.time() - began:.1f} s", flush=True)

    n, nl = len(bodies), len(lamps)
    wears = np.full((len(instants), n), 0xffffffff, np.uint32)
    poses = np.tile(np.eye(4, dtype=np.float32)[:3].ravel(), (len(instants), n, 1))
    all_lamps, all_materials = np.zeros((len(instants), nl, 20), np.float32), np.tile(record(), (count, n, 1))
    for k, (worn, lit, _, _) in enumerate(instants):
        for b, (shape, pose) in worn.items(): wears[k, b], poses[k, b] = shape, pose
        for l, v in lit.items(): all_lamps[k, l] = v
    for k, of in enumerate(materials):
        for b, v in of.items(): all_materials[k, b] = v
    os.makedirs(out, exist_ok=True)
    put = lambda name, a: a.tofile(os.path.join(out, name + ".bin"))
    joined = lambda a, t: np.concatenate(a) if a else np.zeros(0, t)
    put("vertices", joined(shapes.vertices, VERTEX)), put("indices", joined(shapes.indices, np.uint32)), put("shapes", np.array(shapes.records, np.uint32))
    put("bodies", np.array([(node, mat, flags, 0) for node, mat, flags, _ in bodies.values()], np.uint32))
    put("wears", wears), put("poses", poses), put("materials", all_materials), put("lamps", all_lamps)
    put("cameras", np.array([i[2] for i in instants])), put("skies", np.array([i[3] for i in instants]))
    aspect = r.resolution_x * r.pixel_aspect_x / (r.resolution_y * r.pixel_aspect_y)
    with open(os.path.join(out, "meta.txt"), "w") as meta:
        meta.write(f"stage 1\nfirst {first}\nframes {count}\nmoments {moments}\nangle {shutter * 360:g}\nfps {r.fps / r.fps_base:g}\nbodies {n}\nmaterials {n}\nlamps {nl}\n"
                   f"look {scene.view_settings.view_transform.replace(' ', '-').lower()}\naspect {aspect:g}\n")
        for b, _, _, name in bodies.values(): meta.write(f"body {b} {name}\n")
    shown = wears[0][wears[0] != 0xffffffff]
    size = sum(os.path.getsize(os.path.join(out, x)) for x in os.listdir(out) if x.endswith(".bin"))
    print(f"{count} frames of {moments} moments: {n} bodies, {len(shapes.records)} shapes, {sum(shapes.records[s][3] for s in shown)} triangles in the first, {shapes.nvertices} vertices, "
          f"{nl} lamps, {size / 1e6:.1f} MB, {time.time() - began:.1f} s")
    some = lambda names: ": " + ", ".join(names[:6]) + (f" and {len(names) - 6} more" if len(names) > 6 else "") if names else ""
    print("not held: " + ("; ".join(what + some(names) for what, names in lost.items()) or "nothing"))


class Engine(bpy.types.RenderEngine):
    """The one way to the scene as it renders: an engine is given it, and may step it through time."""
    bl_idname, bl_label = "FILM_LIGHT_STAGE", "Film light's stage"
    done = False

    def render(self, dg):
        try:
            export(self, dg, *Engine.asked)
            Engine.done = True
        except Exception: traceback.print_exc()


asked = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
if len(asked) != 4: sys.exit(__doc__)
Engine.asked = (*map(int, asked[:3]), os.path.abspath(asked[3]))
bpy.utils.register_class(Engine)
r = bpy.context.scene.render
r.engine, r.use_compositing, r.use_sequencer = Engine.bl_idname, False, False
bpy.context.scene.frame_set(Engine.asked[0])
bpy.ops.render.render()
if not Engine.done: sys.exit(1)
