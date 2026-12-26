"""The study's 3D kit, run inside Blender 5.2 (Cycles). A shot is a file with N, FPS, VARIANTS, build(v) and, if it
likes, finish(v). Everything is a pure function of the frame; what moves is keyed on every frame by `animate`.

Variants: `v.on(name)` is False when the variant leaves `name` out. The render-level ones are handled here:
  bounce shadow soft mirror sss dof mblur haze        see `apply_render_variant`
  light="planned" / "today"                          the engine's own rules, emulated (3d-light, 2026-12-24)
The picture's finish (exposure, glow, grade, grain) is `finish.py`'s, over linear EXR."""
import bpy, bmesh, math, os, sys, json, random
import numpy as np
from mathutils import Vector, Matrix, Quaternion, Euler
A = np.asarray
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ASSETS = os.path.join(ROOT, "assets")
W, H = 1920, 1080


class Variant:
    def __init__(self, name, spec):
        self.name, self.off = name, set(spec.get("off", ())); self.light = spec.get("light", "path"); self.spec = spec
    def on(self, what): return what not in self.off
    def __repr__(self): return f"<{self.name}: light {self.light}, without {sorted(self.off)}>"


# -- time ---------------------------------------------------------------------------------------
def clamp(x, a=0., b=1.): return max(a, min(b, x))
def smooth(a, b, x): t = clamp((x - a) / (b - a)); return t * t * (3 - 2 * t)
def smoother(a, b, x): t = clamp((x - a) / (b - a)); return t * t * t * (t * (6 * t - 15) + 10)
def lerp(a, b, t): return a + (b - a) * t
def noise1(x, seed=0):
    "smooth noise of one variable, -1..1"
    i = math.floor(x); f = x - i
    h = lambda n: random.Random((n * 73856093) ^ (seed * 19349663)).uniform(-1, 1)
    u = f * f * f * (f * (6 * f - 15) + 10); return h(i) + (h(i + 1) - h(i)) * u
def path(keys, x, ease=True):
    "keys [(x, value or vector)]; a monotone-ish smooth curve through them (Catmull-Rom in x), holding the ends"
    xs = [k[0] for k in keys]; vs = [A(k[1], float) for k in keys]
    if x <= xs[0]: return vs[0]
    if x >= xs[-1]: return vs[-1]
    i = max(j for j in range(len(xs)) if xs[j] <= x); h = xs[i + 1] - xs[i]; t = (x - xs[i]) / h
    def slope(j):
        if j == 0 or j == len(xs) - 1: return vs[0] * 0
        return (vs[j + 1] - vs[j - 1]) / (xs[j + 1] - xs[j - 1])
    m0, m1 = slope(i) * h, slope(i + 1) * h; t2, t3 = t * t, t * t * t
    return (2 * t3 - 3 * t2 + 1) * vs[i] + (t3 - 2 * t2 + t) * m0 + (-2 * t3 + 3 * t2) * vs[i + 1] + (t3 - t2) * m1


# -- scene --------------------------------------------------------------------------------------
def reset(n, fps):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene; s.frame_start, s.frame_end = 0, n - 1; s.render.fps = fps
    s.world = bpy.data.worlds.new("World"); return s

def link(o, parent=None, coll=None):
    (coll or bpy.context.scene.collection).objects.link(o)
    if parent is not None: o.parent = parent
    return o

def empty(name="empty", at=(0, 0, 0), parent=None):
    o = bpy.data.objects.new(name, None); o.location = at; return link(o, parent)

def mesh(name, verts, faces, mat=None, smooth_angle=30, parent=None, at=(0, 0, 0)):
    me = bpy.data.meshes.new(name); me.from_pydata([tuple(map(float, p)) for p in verts], [], [tuple(map(int, f)) for f in faces]); me.validate(); me.update()
    return finish_mesh(name, me, mat, smooth_angle, parent, at)

def grid_mesh(name, P, mat=None, parent=None, uv=None):
    "P: (rows, cols, 3) -> a smooth sheet"
    r, c, _ = P.shape; idx = np.arange(r * c).reshape(r, c)
    q = np.stack([idx[:-1, :-1], idx[:-1, 1:], idx[1:, 1:], idx[1:, :-1]], -1).reshape(-1, 4)
    me = bpy.data.meshes.new(name); me.vertices.add(r * c); me.vertices.foreach_set("co", P.astype(np.float32).ravel())
    me.loops.add(q.size); me.loops.foreach_set("vertex_index", q.ravel().astype(np.int32))
    me.polygons.add(len(q)); me.polygons.foreach_set("loop_start", np.arange(0, q.size, 4, dtype=np.int32)); me.update()
    me.polygons.foreach_set("use_smooth", np.ones(len(q), bool))
    if uv is not None:
        l = me.uv_layers.new(name="UVMap"); l.data.foreach_set("uv", uv.reshape(-1, 2)[q.ravel()].astype(np.float32).ravel())
    o = bpy.data.objects.new(name, me); link(o, parent)
    if mat: me.materials.append(getattr(mat, "m", mat))
    return o

def finish_mesh(name, me, mat, smooth_angle, parent, at):
    if smooth_angle is not None:
        me.polygons.foreach_set("use_smooth", np.ones(len(me.polygons), bool))
        me.set_sharp_from_angle(angle=math.radians(smooth_angle))
    o = bpy.data.objects.new(name, me); o.location = at; link(o, parent)
    if mat: me.materials.append(getattr(mat, "m", mat))
    return o

def plate(name, loops, z0, z1, bevel=.05, mat=None, parent=None, at=(0, 0, 0), res=3, smooth_angle=30):
    "a flat thing: closed outlines (holes included) from z0 to z1 with a rounded edge. Loops are lists of (x, y)"
    cu = bpy.data.curves.new(name, "CURVE"); cu.dimensions = "2D"; cu.fill_mode = "BOTH"
    for L in loops:
        s = cu.splines.new("POLY"); s.points.add(len(L) - 1); s.use_cyclic_u = True
        s.points.foreach_set("co", A([(x, y, 0, 1) for x, y in L], np.float32).ravel())
    cu.extrude = max((z1 - z0) / 2 - bevel, 1e-5); cu.bevel_depth = bevel; cu.bevel_resolution = res; cu.offset = -bevel
    tmp = bpy.data.objects.new(name, cu); link(tmp); dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(tmp.evaluated_get(dg)); me.materials.clear(); bpy.data.objects.remove(tmp); bpy.data.curves.remove(cu)
    bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5); bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.translate(bm, verts=bm.verts, vec=(0, 0, (z0 + z1) / 2)); bm.to_mesh(me); bm.free()
    o = finish_mesh(name, me, mat, smooth_angle, parent, at)
    m = o.modifiers.new("n", "WEIGHTED_NORMAL"); m.keep_sharp = True; m.weight = 80
    return o

def lathe(name, prof, n=96, mat=None, parent=None, at=(0, 0, 0), smooth_angle=30, turn=2 * math.pi):
    "revolve [(r, z), ...] about z; close the profile yourself (r = 0 at the ends makes a solid)"
    full = abs(turn - 2 * math.pi) < 1e-9; m = n if full else n + 1; V, F = [], []
    for i in range(m):
        a = turn * i / n; V += [(r * math.cos(a), r * math.sin(a), z) for r, z in prof]
    k = len(prof)
    for i in range(n):
        for j in range(k - 1):
            a, b = i * k + j, ((i + 1) % m) * k + j; F.append((a, b, b + 1, a + 1))
    me = bpy.data.meshes.new(name); me.from_pydata(V, [], F); bm = bmesh.new(); bm.from_mesh(me)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6); bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-6); bmesh.ops.recalc_face_normals(bm, faces=bm.faces); bm.to_mesh(me); bm.free()
    return finish_mesh(name, me, mat, smooth_angle, parent, at)

def fillet(prof, r=.05, n=3):
    "round the corners of an (r, z) or (x, y) polyline, ends kept"
    P = [A(p, float) for p in prof]; out = [P[0]]
    for a, b, c in zip(P, P[1:], P[2:]):
        u, w = a - b, c - b; lu, lw = np.linalg.norm(u), np.linalg.norm(w)
        if lu < 1e-9 or lw < 1e-9: continue
        d = min(r, lu * .45, lw * .45); p, q = b + u / lu * d, b + w / lw * d
        for i in range(n + 1): t = i / n; out.append((1 - t) ** 2 * p + 2 * t * (1 - t) * b + t * t * q)
    out.append(P[-1]); return [tuple(p) for p in out]

def tube(name, pts, radius, mat=None, parent=None, res=6, cyclic=False, radii=None, flat=None):
    "a wire along points; `flat` = (width, thickness) makes a ribbon with rounded edges instead"
    cu = bpy.data.curves.new(name, "CURVE"); cu.dimensions = "3D"; s = cu.splines.new("POLY"); s.points.add(len(pts) - 1); s.use_cyclic_u = cyclic
    s.points.foreach_set("co", A([(*p, 1) for p in pts], np.float32).ravel())
    if radii is not None: s.points.foreach_set("radius", A(radii, np.float32))
    cu.bevel_depth = radius; cu.bevel_resolution = res; cu.use_fill_caps = True; s.use_smooth = True
    tmp = bpy.data.objects.new(name, cu); link(tmp); dg = bpy.context.evaluated_depsgraph_get(); me = bpy.data.meshes.new_from_object(tmp.evaluated_get(dg)); me.materials.clear()
    bpy.data.objects.remove(tmp); bpy.data.curves.remove(cu); return finish_mesh(name, me, mat, 40, parent, (0, 0, 0))

def ribbon(name, C, B, w, t, mat=None, parent=None):
    "a flat spring: centres C (n, 3), unit width directions B (n, 3), width w, thickness t"
    C, B = A(C, float), A(B, float); T = np.gradient(C, axis=0); T /= np.linalg.norm(T, axis=1)[:, None]; N_ = np.cross(T, B); N_ /= np.linalg.norm(N_, axis=1)[:, None]
    b = min(w, t) * .3; ring = [(-w / 2 + b, -t / 2), (w / 2 - b, -t / 2), (w / 2, -t / 2 + b), (w / 2, t / 2 - b), (w / 2 - b, t / 2), (-w / 2 + b, t / 2), (-w / 2, t / 2 - b), (-w / 2, -t / 2 + b)]
    V = np.concatenate([C + B * x + N_ * y for x, y in ring], 0).reshape(8, -1, 3).transpose(1, 0, 2).reshape(-1, 3); n = len(C); F = []
    for i in range(n - 1):
        for j in range(8): F.append((i * 8 + j, i * 8 + (j + 1) % 8, (i + 1) * 8 + (j + 1) % 8, (i + 1) * 8 + j))
    F += [tuple(range(7, -1, -1)), tuple((n - 1) * 8 + j for j in range(8))]
    return mesh(name, V, F, mat, 50, parent)

def circle(r, n=64, at=(0, 0), start=0.): return [(at[0] + r * math.cos(start + 2 * math.pi * i / n), at[1] + r * math.sin(start + 2 * math.pi * i / n)) for i in range(n)]
def copy(o, parent=None, name=None):
    c = o.copy(); c.name = name or o.name; link(c); c.parent = parent if parent is not None else o.parent; return c


# -- motion -------------------------------------------------------------------------------------
def animate(o, fn, frames, step=1.):
    """fn(frame) -> dict(loc=, rot= (Euler, radians) or quat=, scale=, or 'data.path': value for the object's data).
    Keyed on every `step` frames, linear between, so that the shutter sees the true path."""
    fs = np.arange(min(frames) - 1, max(frames) + 2, step); vals = [fn(float(f)) for f in fs]; first = vals[0]
    names = {"loc": "location", "rot": "rotation_euler", "quat": "rotation_quaternion", "scale": "scale"}
    if "quat" in first: o.rotation_mode = "QUATERNION"
    for k in first:
        idb, dp = (o, names[k]) if k in names else ((o, k[4:]) if k.startswith("obj.") else (o.data, k))
        arr = A([np.atleast_1d(A(x[k], float)) for x in vals])
        if k == "quat":
            for i in range(1, len(arr)):
                if (arr[i] * arr[i - 1]).sum() < 0: arr[i] = -arr[i]
        if len(arr) and np.abs(arr - arr[0]).max() < 1e-12:
            cur = idb.path_resolve(dp)
            v0 = arr[0]; setattr_path(idb, dp, v0 if len(v0) > 1 or hasattr(cur, "__len__") else float(v0[0])); continue
        for c in range(arr.shape[1]): curve_of(idb, dp, c if hasattr(idb.path_resolve(dp), "__len__") else 0, fs, arr[:, c])

def setattr_path(idb, dp, v):
    if "." in dp: head, tail = dp.rsplit(".", 1); setattr(idb.path_resolve(head), tail, v)
    else: setattr(idb, dp, v)

def curve_of(idb, dp, i, fs, ys):
    "one f-curve with linear keys at frames fs"
    ad = idb.animation_data or idb.animation_data_create()
    if ad.action is None: ad.action = bpy.data.actions.new(idb.name + "-a")
    fc = ad.action.fcurve_ensure_for_datablock(idb, dp, index=i)
    n0 = len(fc.keyframe_points)
    if n0: fc.keyframe_points.clear()
    fc.keyframe_points.add(len(fs)); co = np.empty(2 * len(fs), np.float32); co[0::2], co[1::2] = fs, ys
    fc.keyframe_points.foreach_set("co", co); fc.keyframe_points.foreach_set("interpolation", np.ones(len(fs), np.int32)); fc.update()

def look(at, to, up=(0, 0, 1), roll=0.):
    "camera quaternion looking from `at` to `to`"
    d = Vector(to) - Vector(at); z = -d.normalized(); x = Vector(up).cross(z).normalized(); y = z.cross(x)
    m = Matrix((x, y, z)).transposed(); return tuple(m.to_quaternion() @ Quaternion((0, 0, 1), roll))

def camera(fn, frames, unit=1.):
    """fn(frame) -> dict(at, to, focal (mm on a 36 mm film), focus (distance) or focus_at (a point), aperture (radius in
    scene units), roll). What the lens does is stated in the scene's own units."""
    cd = bpy.data.cameras.new("cam"); cd.sensor_width = 36; cd.clip_start, cd.clip_end = .01, 1e6; o = link(bpy.data.objects.new("cam", cd)); bpy.context.scene.camera = o
    cd.dof.use_dof = True; cd.dof.aperture_blades = 0
    def g(f):
        c = fn(f); at, to = Vector(c["at"]), Vector(c["to"]); ax = (to - at).normalized()
        fd = c.get("focus") or max((Vector(c.get("focus_at", c["to"])) - at).dot(ax), 1e-3); ap = max(c.get("aperture", 0), 1e-7)
        return {"loc": tuple(at), "quat": look(at, to, c.get("up", (0, 0, 1)), c.get("roll", 0.)), "lens": c["focal"], "dof.focus_distance": fd, "dof.aperture_fstop": c["focal"] * 1e-3 / (2 * ap)}
    animate(o, g, frames); return o


# -- lights -------------------------------------------------------------------------------------
def area(name, at, to, size, power, color=(1, 1, 1), shape="RECTANGLE", spread=math.pi, visible=False):
    l = bpy.data.lights.new(name, "AREA"); l.shape = shape; l.size = size[0]; l.size_y = size[1]; l.energy = power; l.color = color; l.spread = spread
    o = link(bpy.data.objects.new(name, l)); o.location = at; o.rotation_mode = "QUATERNION"; o.rotation_quaternion = look(at, to); o.visible_camera = visible; return o

def lamp(name, at, radius, power, color=(1, 1, 1), kind="POINT", to=None, angle=1., blend=.3, visible=False):
    l = bpy.data.lights.new(name, kind); l.energy = power; l.color = color
    if kind == "SUN": l.angle = radius
    else: l.shadow_soft_size = radius
    if kind == "SPOT": l.spot_size = angle; l.spot_blend = blend
    o = link(bpy.data.objects.new(name, l)); o.location = at; o.visible_camera = visible
    if to is not None: o.rotation_mode = "QUATERNION"; o.rotation_quaternion = look(at, to)
    return o

def world_color(color, strength=1.):
    w = bpy.context.scene.world; w.use_nodes = True; nt = w.node_tree; nt.nodes.clear()
    b = nt.nodes.new("ShaderNodeBackground"); b.inputs[0].default_value = (*color, 1); b.inputs[1].default_value = strength
    o = nt.nodes.new("ShaderNodeOutputWorld"); nt.links.new(b.outputs[0], o.inputs[0]); return b

def world_hdri(file, strength=1., turn=0., tint=(1, 1, 1), seen=None):
    "an environment picture; `seen` = a colour the camera sees instead"
    w = bpy.context.scene.world; w.use_nodes = True; nt = w.node_tree; nt.nodes.clear(); N_ = nt.nodes.new; L = nt.links.new
    e = N_("ShaderNodeTexEnvironment"); e.image = bpy.data.images.load(file); m = N_("ShaderNodeMapping"); m.inputs["Rotation"].default_value = (0, 0, turn); t = N_("ShaderNodeTexCoord")
    L(t.outputs["Generated"], m.inputs[0]); L(m.outputs[0], e.inputs[0]); mu = N_("ShaderNodeVectorMath"); mu.operation = "MULTIPLY"; mu.inputs[1].default_value = tint; L(e.outputs[0], mu.inputs[0])
    b = N_("ShaderNodeBackground"); L(mu.outputs[0], b.inputs[0]); b.inputs[1].default_value = strength; o = N_("ShaderNodeOutputWorld")
    if seen is None: L(b.outputs[0], o.inputs[0])
    else:
        c = N_("ShaderNodeBackground"); c.inputs[0].default_value = (*seen, 1); mx = N_("ShaderNodeMixShader"); lp = N_("ShaderNodeLightPath")
        L(lp.outputs["Is Camera Ray"], mx.inputs[0]); L(b.outputs[0], mx.inputs[1]); L(c.outputs[0], mx.inputs[2]); L(mx.outputs[0], o.inputs[0])
    return b


# -- materials ----------------------------------------------------------------------------------
class Mat:
    "a Principled material with a few words for wiring: m = Mat('brass'); m.set(metallic=1); m.noise(...)"
    NAMES = dict(color="Base Color", metallic="Metallic", rough="Roughness", ior="IOR", alpha="Alpha", normal="Normal", sss="Subsurface Weight", sss_radius="Subsurface Radius", sss_scale="Subsurface Scale",
                 aniso="Anisotropic", aniso_rot="Anisotropic Rotation", tangent="Tangent", trans="Transmission Weight", coat="Coat Weight", coat_rough="Coat Roughness", coat_tint="Coat Tint", coat_ior="Coat IOR",
                 sheen="Sheen Weight", sheen_rough="Sheen Roughness", sheen_tint="Sheen Tint", emit="Emission Color", emit_power="Emission Strength", film="Thin Film Thickness", film_ior="Thin Film IOR", spec="Specular IOR Level", spec_tint="Specular Tint", diffuse_rough="Diffuse Roughness")
    def __init__(self, name, **kw):
        self.m = bpy.data.materials.new(name); self.m.use_nodes = True; self.nt = self.m.node_tree; self.nt.nodes.clear(); self.out = self.nt.nodes.new("ShaderNodeOutputMaterial")
        self.b = self.nt.nodes.new("ShaderNodeBsdfPrincipled"); self.link(self.b.outputs[0], self.out.inputs[0]); self.set(**kw)
    def node(self, kind, **props):
        n = self.nt.nodes.new("ShaderNode" + kind)
        for k, v in props.items():
            if k.startswith("i_"): self.put(n.inputs[int(k[2:]) if k[2:].isdigit() else k[2:].replace("_", " ")], v)
            else: setattr(n, k, v)
        return n
    def link(self, a, b): self.nt.links.new(a, b)
    def put(self, inp, v):
        if hasattr(v, "is_output"): self.link(v, inp)
        elif hasattr(v, "outputs"): self.link(v.outputs[0], inp)
        else:
            if hasattr(inp.default_value, "__len__"):
                d = len(inp.default_value); v = tuple(v) if hasattr(v, "__len__") else (v,) * d; v = (*v, 1.)[:d] if len(v) < d else v[:d]
            inp.default_value = v
    def set(self, **kw):
        for k, v in kw.items(): self.put(self.b.inputs[self.NAMES[k]], v)
        return self
    def coord(self, which="Object", scale=(1, 1, 1), loc=(0, 0, 0), rot=(0, 0, 0)):
        c = self.node("TexCoord"); m = self.node("Mapping"); self.link(c.outputs[which], m.inputs[0]); m.inputs["Scale"].default_value = scale; m.inputs["Location"].default_value = loc; m.inputs["Rotation"].default_value = rot; return m.outputs[0]
    def noise(self, scale=5., detail=4., rough=.5, at=None, distortion=0., out="Fac", kind=None):
        n = self.node("TexNoise"); n.inputs["Scale"].default_value = scale; n.inputs["Detail"].default_value = detail; n.inputs["Roughness"].default_value = rough; n.inputs["Distortion"].default_value = distortion
        if at is not None: self.link(at, n.inputs["Vector"])
        return n.outputs[0] if out == "Fac" else n.outputs[1]
    def voronoi(self, scale=5., at=None, feature="F1", out="Distance"):
        n = self.node("TexVoronoi", feature=feature); n.inputs["Scale"].default_value = scale
        if at is not None: self.link(at, n.inputs["Vector"])
        return n.outputs[out]
    def ramp(self, x, stops, mode="LINEAR"):
        n = self.node("ValToRGB"); e = n.color_ramp.elements; n.color_ramp.interpolation = mode
        while len(e) < len(stops): e.new(.5)
        for el, (p, c) in zip(e, stops): el.position = p; el.color = (*(c if hasattr(c, "__len__") else (c,) * 3), 1)
        self.link(x, n.inputs[0]); return n.outputs[0]
    def math(self, op, a, b=0., c=0., clamp=False):
        n = self.node("Math", operation=op, use_clamp=clamp)
        for i, v in enumerate((a, b, c)):
            if i < len(n.inputs): self.put(n.inputs[i], v)
        return n.outputs[0]
    def range(self, x, a, b, c, d):
        n = self.node("MapRange"); self.link(x, n.inputs[0])
        for i, v in enumerate((a, b, c, d)): self.put(n.inputs[i + 1], v)
        return n.outputs[0]
    def mix(self, f, a, b, blend="MIX"):
        n = self.node("Mix", data_type="RGBA", blend_type=blend); self.put(n.inputs[0], f); self.put(n.inputs[6], a); self.put(n.inputs[7], b); return n.outputs[2]
    def bump(self, h, strength=.2, dist=1., normal=None):
        n = self.node("Bump"); n.inputs["Strength"].default_value = strength; n.inputs["Distance"].default_value = dist; self.link(h, n.inputs["Height"])
        if normal is not None: self.link(normal, n.inputs["Normal"])
        self.link(n.outputs[0], self.b.inputs["Normal"]); return n.outputs[0]
    def image(self, file, at=None, data=False, proj="FLAT", blend=.2, ext="REPEAT"):
        im = bpy.data.images.load(file, check_existing=True)
        if data: im.colorspace_settings.name = "Non-Color"
        n = self.node("TexImage"); n.image = im; n.projection = proj; n.projection_blend = blend; n.extension = ext
        if at is not None: self.link(at, n.inputs[0])
        return n
    def absorb(self, color, density):
        "what a clear body swallows on the way through (glass, ruby, water)"
        n = self.node("VolumeAbsorption"); n.inputs[0].default_value = (*color, 1); n.inputs[1].default_value = density; self.link(n.outputs[0], self.out.inputs["Volume"]); return self

def surface_set(name, folder, at=None, scale=1., bump=1., tint=None, proj="FLAT", disp=0., **kw):
    "a Poly Haven surface (colour, roughness, normal, height) as a material"
    m = Mat(name, **kw); fs = {k: next((os.path.join(folder, f) for f in sorted(os.listdir(folder)) if any(x in f for x in keys)), None) for k, keys in dict(color=("_diff_", "_col", "_color"), rough=("_rough_",), normal=("_nor_gl_",), arm=("_arm_",), height=("_disp_",), metal=("_metal",)).items()}
    at = at if at is not None else m.coord("UV", (scale,) * 3)
    if fs["color"]:
        c = m.image(fs["color"], at, proj=proj).outputs[0]; m.set(color=c if tint is None else m.mix(1., c, tint, "MULTIPLY"))
    if fs["rough"]: m.set(rough=m.image(fs["rough"], at, True, proj).outputs[0])
    if fs["normal"] and bump and proj == "FLAT":
        n = m.node("NormalMap"); m.link(m.image(fs["normal"], at, True).outputs[0], n.inputs["Color"]); n.inputs["Strength"].default_value = bump; m.set(normal=n.outputs[0])
    m.files = fs; return m


# -- library models -----------------------------------------------------------------------------
def library(name, at=(0, 0, 0), turn=0., scale=1., parent=None, res=None):
    "a Poly Haven model by name (fetched by ph.py as .blend): its objects under one empty. No script of the file runs"
    d = os.path.join(ASSETS, "ph", name); f = next(os.path.join(d, x) for x in sorted(os.listdir(d)) if x.endswith(".blend")); root = empty(name, at, parent); root.rotation_euler = (0, 0, turn); root.scale = (scale,) * 3
    with bpy.data.libraries.load(f, link=False) as (src, dst): dst.objects = src.objects
    obs = [o for o in dst.objects if o is not None and o.type in ("MESH", "CURVE", "EMPTY", "ARMATURE")]
    for o in obs: link(o)
    for o in obs:
        if o.parent is None: o.parent = root
    root["parts"] = [o.name for o in obs]; return root, obs


# -- rendering ----------------------------------------------------------------------------------
def gpu():
    p = bpy.context.preferences.addons["cycles"].preferences
    for kind in ("OPTIX", "CUDA"):
        try: p.compute_device_type = kind; p.get_devices()
        except Exception: continue
        ds = [d for d in p.devices if d.type == kind]
        if ds:
            for d in p.devices: d.use = d.type == kind
            bpy.context.scene.cycles.device = "GPU"; return kind
    bpy.context.scene.cycles.device = "CPU"; return "CPU"

def render_setup(v, samples=256, scale=100, shutter=.5, bounces=12, denoise=True, exposure_hint=1., layers=("depth",)):
    s = bpy.context.scene; s.render.engine = "CYCLES"; c = s.cycles; kind = gpu(); print("device", kind)
    s.render.resolution_x, s.render.resolution_y, s.render.resolution_percentage = W, H, scale
    c.samples = samples; c.use_adaptive_sampling = True; c.adaptive_threshold = .01; c.adaptive_min_samples = min(64, samples); c.use_denoising = denoise
    if denoise: c.denoiser = "OPENIMAGEDENOISE"; c.denoising_input_passes = "RGB_ALBEDO_NORMAL"; c.denoising_prefilter = "ACCURATE"; c.denoising_use_gpu = kind != "CPU"
    c.max_bounces = bounces; c.diffuse_bounces = 6; c.glossy_bounces = 8; c.transmission_bounces = 12; c.volume_bounces = 2; c.transparent_max_bounces = 32
    c.sample_clamp_indirect = 20; c.blur_glossy = .3; c.caustics_reflective = False; c.caustics_refractive = False; c.light_sampling_threshold = .001; c.use_light_tree = True; c.seed = 1; c.use_animated_seed = True
    s.render.use_motion_blur = v.on("mblur"); s.render.motion_blur_shutter = shutter; s.render.motion_blur_position = "START"; s.render.film_transparent = False
    s.view_settings.view_transform = "Raw"; s.render.use_persistent_data = True; s.render.image_settings.media_type = "IMAGE"; s.render.image_settings.file_format = "OPEN_EXR"; s.render.image_settings.color_depth = "16"; s.render.image_settings.exr_codec = "DWAA"
    if not v.on("dof") and s.camera: s.camera.data.dof.use_dof = False
    if not v.on("bounce"): c.diffuse_bounces = 0
    if not v.on("mirror"):                                     # metal mirrors lamps and sky, never its neighbours
        for o in bpy.data.objects:
            if o.type == "MESH": o.visible_glossy = False
    if not v.on("shadow"):
        for l in bpy.data.lights: l.use_shadow = False
    if not v.on("soft"):
        for l in bpy.data.lights:
            if l.type == "AREA": l.size *= .02; l.size_y *= .02
            elif l.type == "SUN": l.angle = .0005
            else: l.shadow_soft_size *= .05
    if not v.on("sss"):
        for m in bpy.data.materials:
            if m.node_tree:
                for n in m.node_tree.nodes:
                    if n.type == "BSDF_PRINCIPLED":
                        i = n.inputs["Subsurface Weight"]
                        for l in list(i.links): m.node_tree.links.remove(l)
                        i.default_value = 0
    return s

def fill(color, strength, reach):
    "the engine's fill in place of bounces: an even light darkened by what is within `reach` (scene units)"
    s = bpy.context.scene; s.cycles.use_fast_gi = True; s.cycles.fast_gi_method = "ADD"; s.world.light_settings.distance = reach; s.world.light_settings.ao_factor = strength
    s.cycles.ao_bounces = 1; s.cycles.ao_bounces_render = 1; s.cycles.diffuse_bounces = 1

def sky3(top, horizon, ground, strength=1.):
    "the engine's sky: three colours by height, no picture"
    w = bpy.context.scene.world; w.use_nodes = True; nt = w.node_tree; nt.nodes.clear(); N_ = nt.nodes.new; L = nt.links.new
    t = N_("ShaderNodeTexCoord"); s = N_("ShaderNodeSeparateXYZ"); L(t.outputs["Generated"], s.inputs[0]); m = N_("ShaderNodeMapRange"); m.inputs[1].default_value = -1; L(s.outputs[2], m.inputs[0]); r = N_("ShaderNodeValToRGB"); L(m.outputs[0], r.inputs[0])
    e = r.color_ramp.elements; e.new(.5); e[0].position, e[1].position, e[2].position = 0., .5, 1.; e[0].color, e[1].color, e[2].color = (*ground, 1), (*horizon, 1), (*top, 1)
    b = N_("ShaderNodeBackground"); b.inputs[1].default_value = strength; L(r.outputs[0], b.inputs[0]); o = N_("ShaderNodeOutputWorld"); L(b.outputs[0], o.inputs[0]); return b

def planned(fill_strength=1., reach=1.):
    "the engine in 2 to 4 weeks (3d-light, 2026-12-24): direct light of every lamp with soft shadows, one mirrored step, an even fill darkened by what is within `reach`; call after render_setup"
    c = bpy.context.scene.cycles; fill(None, fill_strength, reach); c.glossy_bounces = 1; c.transmission_bounces = 4; c.volume_bounces = 0; c.max_bounces = 4

def end_fill(n, light, reach):
    "what metal shows after its n-th mirrored step: besides its lamps, an even light by its own colour, darkened by what is within `reach` (3d-light's rule for the light that isn't followed)"
    bpy.context.scene.cycles.glossy_bounces = n
    for m in bpy.data.materials:
        if not m.node_tree: continue
        for b in [x for x in m.node_tree.nodes if x.type == "BSDF_PRINCIPLED"]:
            if b.inputs["Metallic"].default_value < .5: continue
            nt = m.node_tree; N_, L = nt.nodes.new, nt.links.new; lp = N_("ShaderNodeLightPath"); g = N_("ShaderNodeMath"); g.operation = "GREATER_THAN"; g.inputs[1].default_value = n - .5; L(lp.outputs["Glossy Depth"], g.inputs[0])
            ao = N_("ShaderNodeAmbientOcclusion"); ao.inputs["Distance"].default_value = reach; ao.samples = 1; c = N_("ShaderNodeMix"); c.data_type = "RGBA"; c.blend_type = "MULTIPLY"; c.inputs[0].default_value = 1; bc = b.inputs["Base Color"]
            if bc.links: L(bc.links[0].from_socket, c.inputs[6])
            else: c.inputs[6].default_value = bc.default_value
            c.inputs[7].default_value = (*light, 1); L(c.outputs[2], ao.inputs["Color"]); e = N_("ShaderNodeEmission"); L(ao.outputs["Color"], e.inputs[0]); L(g.outputs[0], e.inputs[1])
            a = N_("ShaderNodeAddShader"); out = b.outputs[0].links[0].to_socket; L(b.outputs[0], a.inputs[0]); L(e.outputs[0], a.inputs[1]); L(a.outputs[0], out)

def render(frames, outdir, still=False, until=0):
    s = bpy.context.scene; os.makedirs(outdir, exist_ok=True)
    for f in frames:
        out = os.path.join(outdir, f"{f:04d}.exr")
        if os.path.exists(out) and not still: continue
        if until and (__import__("time").time() > until or os.path.exists(os.path.join(ROOT, "pause"))): print("BUDGET"); return
        s.frame_set(f); s.render.filepath = out[:-4] + ".part.exr"; import time; t = time.time(); bpy.ops.render.render(write_still=True); os.replace(out[:-4] + ".part.exr", out); print(f"FRAME {f} {time.time() - t:.1f}s", flush=True)
