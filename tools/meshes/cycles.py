"""The room of room.py by Cycles, for the same views as ours.py:  blender -b --python cycles.py -- <out folder>      with SHOT and MESH, or MADE, as there.

Light comes out as our film look has it (`film`, the same curve in numpy), so that the two engines' pictures can lie side by side."""
import json
import math
import os
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

HERE = Path(os.environ.get("MC", Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from room import LAMPS, PRESS, placed  # noqa: E402

E = os.environ.get
out = Path(sys.argv[sys.argv.index("--") + 1]).resolve()
out.mkdir(parents=True, exist_ok=True)
shot = json.loads(E("SHOT") or (Path(__file__).resolve().parent / "shots.json").read_text())
shot = shot.get(E("SUBJECT", E("SCRIPT")), shot)
if (own := E("MESH") or (E("MADE") or "").replace("made/", "st/") + ".glb") and os.path.exists(aim := own.replace(".glb", ".aim.json")):
    shot["near"]["to"] = json.loads(open(aim).read())
FOV = math.radians(20)
wide, high = map(int, E("SIZE", "1600x900").split("x"))
views = [shot["near"], shot] + [shot | {"turn": float(t)} for t in E("TURNS", "0,60,120,180,240,300").split(",")]
some = [int(k) for k in E("ONLY").split(",")] if E("ONLY") else range(len(views))

bpy.ops.wm.read_factory_settings(use_empty=True)
s = bpy.context.scene
s.render.engine = "CYCLES"
s.cycles.samples, s.cycles.use_denoising, s.cycles.use_adaptive_sampling = int(E("SAMPLES", "160")), True, True
s.cycles.adaptive_threshold = .02
s.render.resolution_x, s.render.resolution_y = wide, high
if E("THREADS"):  # on processors
    s.cycles.device, s.render.threads_mode, s.render.threads = "CPU", "FIXED", int(E("THREADS"))
else:
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = "OPTIX"
    prefs.get_devices()
    for d in prefs.devices:
        d.use = d.type == "OPTIX"
    s.cycles.device = "GPU"
s.cycles.denoiser = "OPENIMAGEDENOISE"
s.render.image_settings.file_format, s.render.image_settings.color_depth = "OPEN_EXR", "32"
s.view_settings.view_transform = "Raw"

linear = lambda c: tuple(((v / 12.92) if v <= .04045 else ((v + .055) / 1.055) ** 2.4) for v in (int(c[k : k + 2], 16) / 255 for k in (1, 3, 5)))  # noqa: E731


def material(name, **sets):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    for k, v in sets.items():
        b.inputs[k.replace("_", " ")].default_value = v
    return m, b, m.node_tree


def picture(tree, path, colour=True, scale=None):
    i = tree.nodes.new("ShaderNodeTexImage")
    i.image = bpy.data.images.load(str(path))
    i.image.colorspace_settings.name = "sRGB" if colour else "Non-Color"
    if scale:
        c, m = tree.nodes.new("ShaderNodeTexCoord"), tree.nodes.new("ShaderNodeMapping")
        m.inputs["Scale"].default_value = (*scale, 1)
        tree.links.new(c.outputs["UV"], m.inputs["Vector"]), tree.links.new(m.outputs["Vector"], i.inputs["Vector"])
    return i


def plane(name, w, h, m):
    me = bpy.data.meshes.new(name)
    me.from_pydata([(-w / 2, -h / 2, 0), (w / 2, -h / 2, 0), (w / 2, h / 2, 0), (-w / 2, h / 2, 0)], [], [(0, 1, 2, 3)])
    me.uv_layers.new(name="UVMap").data.foreach_set("uv", (0, 0, 1, 0, 1, 1, 0, 1))
    me.materials.append(m)
    o = bpy.data.objects.new(name, me)
    s.collection.objects.link(o)
    return o


m, b, t = material("table", Roughness=.38)
t.links.new(picture(t, HERE / "room/wood.png", scale=(3, 1.7)).outputs["Color"], b.inputs["Base Color"])
plane("table", 9, 5, m)
back = placed(shot, FOV)["wall"]
m, b, t = material("wall", Base_Color=(0, 0, 0, 1), Roughness=1, Specular_IOR_Level=0, Emission_Strength=.8)
t.links.new(picture(t, HERE / "room/room.png").outputs["Color"], b.inputs["Emission Color"])
wall = plane("wall", back["wide"], back["wide"] * 9 / 16, m)
wall.matrix_world = Matrix.Translation(back["at"]) @ Matrix.Rotation(back["way"] - math.pi / 2, 4, "Z") @ Matrix.Rotation(math.pi / 2, 4, "X")
wall.visible_diffuse = wall.visible_shadow = False


def on_the_axis(w, h, d):
    a, b = w / 2 / d, h / 2 / d
    p, q = math.hypot(1, a), math.hypot(1, b)
    return 2 * (a / p * math.atan(b / p) + b / q * math.atan(a / q))


for where, size, colour, lux, shadows in LAMPS:
    l = bpy.data.lights.new("lamp", "AREA")
    l.shape, l.size, l.size_y = "RECTANGLE", *size
    to = Vector((0, 0, .4)) - Vector(where)
    l.color, l.energy = linear(colour), lux / on_the_axis(*size, to.length) * math.pi * size[0] * size[1]
    l.use_shadow = shadows
    o = bpy.data.objects.new("lamp", l)
    s.collection.objects.link(o)
    o.location, o.rotation_mode, o.rotation_quaternion = where, "QUATERNION", to.to_track_quat("-Z", "Y")
    o.visible_camera = False
s.world = bpy.data.worlds.new("dim")
s.world.use_nodes = True
s.world.node_tree.nodes["Background"].inputs[0].default_value = (*linear("#20242c"), 1)
s.world.node_tree.nodes["Background"].inputs[1].default_value = float(E("FILL", "1"))

it = bpy.data.objects.new("it", None)
s.collection.objects.link(it)
if E("MADE"):
    folder, tall = HERE / E("MADE"), float(E("HIGH", "1"))
    d = np.load(folder / "thing.npz")
    c = np.load(folder / "coat.npz") if E("COAT", "1") == "1" and (folder / "coat.npz").exists() else None
    P, F, N = (d if c is None else c)["points"] * tall, d["faces"], (d if c is None else c)["normals"]
    down = float(P[np.unique(F)][:, 2].min())
    me = bpy.data.meshes.new("skin")
    me.vertices.add(len(P)), me.vertices.foreach_set("co", P.astype(np.float32).ravel())
    me.loops.add(F.size), me.loops.foreach_set("vertex_index", F.astype(np.int32).ravel())
    me.polygons.add(len(F)), me.polygons.foreach_set("loop_start", np.arange(0, F.size, 3, dtype=np.int32))
    uv = np.stack([d["uv"][:, 0], 1 - d["uv"][:, 1]], 1)
    me.update()
    me.uv_layers.new(name="UVMap").data.foreach_set("uv", uv[F.ravel()].astype(np.float32).ravel())
    me.polygons.foreach_set("use_smooth", np.ones(len(F), bool))
    me.normals_split_custom_set_from_vertices(N.astype(np.float32))
    rough = float(E("ROUGH", ".62"))
    m, b, t = material("skin", Roughness=rough)
    colour = picture(t, folder / "texture.png")
    deep = t.nodes.new("ShaderNodeGamma")
    deep.inputs[1].default_value = 1.1
    t.links.new(colour.outputs["Color"], deep.inputs[0]), t.links.new(deep.outputs[0], b.inputs["Base Color"])
    parts = list(json.loads((folder / "parts.json").read_text())) if (folder / "parts.json").exists() else []
    shines = {"eyes": .06, "nose": .35, "claws": .35} | json.loads(E("SHINE", "{}"))
    r = None
    for k, w in enumerate(parts):
        for said, v in shines.items():
            if said in w and (folder / f"part-{k}.png").exists():
                mix = t.nodes.new("ShaderNodeMix")
                mix.inputs[2].default_value, mix.inputs[3].default_value = rough, v
                if r:
                    t.links.new(r, mix.inputs[2])
                t.links.new(picture(t, folder / f"part-{k}.png", False).outputs["Color"], mix.inputs[0])
                r = mix.outputs[0]
    if r:
        t.links.new(r, b.inputs["Roughness"])
    if E("METAL") and (k := next((k for k, w in enumerate(parts) if "metal" in w and (folder / f"part-{k}.png").exists()), None)) is not None:
        t.links.new(picture(t, folder / f"part-{k}.png", False).outputs["Color"], b.inputs["Metallic"])
    if c is None and (folder / "relief.png").exists():
        bump = t.nodes.new("ShaderNodeNormalMap")
        t.links.new(picture(t, folder / "relief.png", False).outputs["Color"], bump.inputs["Color"]), t.links.new(bump.outputs[0], b.inputs["Normal"])
    if E("INSIDE"):
        far = [float(v) * .15 * tall for v in E("INSIDE").split(",")]  # ours says how far round light reaches, Cycles how deep
        b.inputs["Subsurface Weight"].default_value, b.inputs["Subsurface Scale"].default_value = 1, max(far)
        b.inputs["Subsurface Radius"].default_value = [v / max(far) for v in far]
    me.materials.append(m)
    o = bpy.data.objects.new("skin", me)
    s.collection.objects.link(o)
    o.parent, o.location.z = it, -down
    if c is not None:  # each hair a curve, with its colours from root to tip
        long, n = c["size"] * tall, 6
        q = c["turn"]
        x, y, z, w = q[:, 0], q[:, 1], q[:, 2], q[:, 3]
        X = np.stack([1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)], 1)
        Z = np.stack([2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)], 1)
        k = np.linspace(0, 1, n)
        pts = c["place"][:, None] * tall + long[:, None, None] * (.55 * (k ** 2)[None, :, None] * X[:, None] + (k * (1 - .18 * .55 * k))[None, :, None] * Z[:, None])
        hc = bpy.data.hair_curves.new("coat")
        hc.add_curves([n] * len(pts))
        hc.points.foreach_set("position", pts.astype(np.float32).ravel())
        hc.points.foreach_set("radius", np.tile(.0004 * tall * np.maximum(1 - k ** 1.6, .06), len(pts)).astype(np.float32))
        col = c["root"][:, None] ** 1.1 * (1 - k)[None, :, None] + c["tip"][:, None] ** 1.1 * k[None, :, None]
        hc.attributes.new("own", "FLOAT_COLOR", "POINT").data.foreach_set("color", np.concatenate([col, np.ones((*col.shape[:2], 1))], 2).astype(np.float32).ravel())
        m = bpy.data.materials.new("hair")
        m.use_nodes = True
        t = m.node_tree
        t.nodes.clear()
        h, a, o2 = t.nodes.new("ShaderNodeBsdfHairPrincipled"), t.nodes.new("ShaderNodeAttribute"), t.nodes.new("ShaderNodeOutputMaterial")
        a.attribute_name = "own"
        h.parametrization = "COLOR"
        t.links.new(a.outputs["Color"], h.inputs["Color"]), t.links.new(h.outputs[0], o2.inputs[0])
        hc.materials.append(m)
        o = bpy.data.objects.new("coat", hc)
        s.collection.objects.link(o)
        o.parent, o.location.z = it, -down
elif E("BALLS"):
    for x, c, r, metal in ((-.36, "#808080", 1, 0), (0, "#c03020", .4, 0), (.36, "#d0a060", .3, 1)):
        bpy.ops.mesh.primitive_uv_sphere_add(segments=128, ring_count=64, radius=.16, location=(x, 0, .16))
        o = bpy.context.object
        o.data.polygons.foreach_set("use_smooth", np.ones(len(o.data.polygons), bool))
        o.data.materials.append(material("ball", Base_Color=(*linear(c), 1), Roughness=r, Metallic=metal)[0])
        o.parent = it
else:
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=str((HERE / E("MESH")).resolve()))
    for o in set(bpy.data.objects) - before:
        if o.parent is None:
            o.parent = it
it.location.z = -PRESS
cam = bpy.data.objects.new("eye", bpy.data.cameras.new("eye"))
s.collection.objects.link(cam)
s.camera, cam.data.angle, cam.data.clip_start = cam, 2 * math.atan(math.tan(FOV / 2) * 16 / 9), .01


def film(x):
    """The engine's look `film`, version 2, on a screen as bright as white: shaders/common/palladion/looks.slang, filmLook, in numpy. Scene light over sRGB's primaries to sRGB."""
    ease = lambda v: (u := np.clip(v, 0, 1)) * u * (3 - 2 * u)  # noqa: E731
    a = np.array([[.6274039, .32928303, .043313066], [.06909729, .9195404, .011362316], [.016391439, .08801331, .89559525]])
    i = np.array([[.85662715, .09512124, .048251606], [.13731897, .761242, .10143904], [.11189821, .07679942, .81130237]])
    c = np.maximum(x, 0)
    m = np.maximum(c.max(-1, keepdims=True), 1e-10)
    t = np.clip((np.log2(np.maximum(np.concatenate([np.maximum(x @ a.T, 0) @ i.T, m], -1), 1e-10)) + 12.969008) / 16.499999, 0, 1)
    v = np.maximum(.002857 + t * (-.1718 + t * (4.361 + t * (-28.72 + t * (92.06 + t * (-126.7 + t * (78.01 + t * -17.86)))))), 0) ** 1.2
    o = np.maximum(v[..., :3] @ np.array([[1.2917107, -.25925184, -.032458848], [-.20503712, 1.237496, -.032458848], [-.20503712, -.25925184, 1.464289]]).T, 0) ** 2.2
    was = np.clip(o @ np.array([[1.660491, -.58764114, -.07284986], [-.12455047, 1.1328999, -.0083494226], [-.018150763, -.1005789, 1.1187297]]).T, 0, 1)
    top, far = np.maximum(v[..., 3:] ** 2.2, was.max(-1, keepdims=True)), np.maximum(m - 1, 0)
    share, q, pale = (.75 - .25 * ease(far)) * ease((top - .12) / .43), c / m, 1 / (1 + .06 * far)
    r, g, b = (np.sqrt(q[..., k : k + 1]) for k in range(3))
    hue = np.where((g > r) & (r - b > 0), 2 - (r - b) / np.maximum(g - b, 1e-9), (g - b) / np.maximum(r - b, 1e-9))
    skin = ease((hue - .06) / .3) * ease((1.3 - hue) / .8) * ease(b * 5)
    o = np.clip(was + share * (1 - skin) * (top * (1 + (q - 1) * pale) - was), 0, 1)
    return np.where(o <= .0031308, o * 12.92, 1.055 * o ** (1 / 2.4) - .055)


for k in some:
    v = views[k]
    far, az, el = v["wide"] / 2 / (math.tan(FOV / 2) * 16 / 9), math.radians(-90 + v["side"]), math.radians(v["up"])
    to = Vector(v["to"])
    cam.location = to + far * Vector((math.cos(el) * math.cos(az), math.cos(el) * math.sin(az), math.sin(el)))
    cam.rotation_mode, cam.rotation_quaternion = "QUATERNION", (to - cam.location).to_track_quat("-Z", "Y")
    it.rotation_euler.z = math.radians(v.get("turn", 0))
    s.render.filepath = str(out / f"{k}.exr")
    bpy.ops.render.render(write_still=True)
    im = bpy.data.images.load(str(out / f"{k}.exr"))
    im.colorspace_settings.name = "Non-Color"
    x = np.empty(wide * high * 4, np.float32)
    im.pixels.foreach_get(x)
    x = film(x.reshape(high, wide, 4)[..., :3].astype(float) * float(E("EXPOSED", "1")))
    done = bpy.data.images.new("done", wide, high)
    done.colorspace_settings.name = "Non-Color"
    done.pixels.foreach_set(np.concatenate([x, np.ones((high, wide, 1))], 2).astype(np.float32).ravel())
    done.file_format, done.filepath_raw = "PNG", str(out / f"{k}.png")
    done.save()
    bpy.data.images.remove(im), bpy.data.images.remove(done)
    (out / f"{k}.exr").unlink()
    print("drawn", k, flush=True)
