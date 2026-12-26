"""Shot 5, landfall. 7 s at 24: dawn, the storm's ship glides into a sheltered bay; the sun clears the shoulder of the headland and the light goes over the water,
the sails and the village. A painting with depth that moves.

How it is drawn. Blender holds the bay (shot5_world, shot5_ship: shape, what each thing is, which way a brush would go) and gives for each frame two sets of plain passes:
from the camera and from the camera mirrored in the water. The picture itself is painted from them by shot5_paint (colour script, light as few drawn shapes, brush marks that
sit on the surfaces, haze in layers, water in strokes). run.py is unchanged: `after` puts the painter in the place of kit.render, so exr/shot5/<variant>/NNNN.exr is the finished
painting as light. FINISH IT WITH THE KEYS IN shot5_finish.txt (look=vivid, whose curve the painter has undone beforehand, so that its colours arrive as chosen)."""
import os, math, sys, time, json
import numpy as np
import bpy, kit
from kit import *
import shot5_world as WD, shot5_ship as SP
N, FPS = 168, 24
VARIANTS = {"target": {}, "no-marks": dict(off=["marks"]), "no-shapes": dict(off=["shapes"]), "no-colour": dict(off=["shadowhue"]), "no-haze": dict(off=["haze"]), "no-scatter": dict(off=["scatter"]),
            "no-water": dict(off=["waterstrokes"]), "no-life": dict(off=["life", "twos"]), "no-edges": dict(off=["edges"]), "filter": dict(off=["marks", "shapes", "edges", "waterstrokes", "shadowhue"], filter=True),
            "no-dawn": dict(off=["dawn"]), "screen-marks": dict(screen=True), "no-twos": dict(off=["twos"]),
            "photo": dict(photo=True, off=["twos"]), "planned": dict(light="planned", photo=True, flat=True, off=["twos"]), "today": dict(light="today", photo=True, flat=True, off=["twos", "haze", "shadow", "mblur", "mirror", "soft"])}
RENDER = dict(samples=16, bounces=0, denoise=False)
FOCAL = 35.

def ease(t): return smoother(-1.2, 7.6, t)
def cam_at(t):
    "one long breath: it rises and moves to the right; never quite still"
    e = ease(t); at = A([-3.2 + 6.2 * e, -1. + 3.0 * e, 5.6 + 3.2 * e]); d = A([.012 - .010 * e, 1., .092]); return at, at + d * 170

class Plain:
    "a material that tells the painter what it is: its kind, its coordinates, the brush's way, the group's light; white, so that the light pass is only light"
    def __init__(s, name, kind, thin=False, albedo=None):
        m = s.k = kit.Mat(name); s.m = m.m; nt = m.nt; at = lambda n: m.node("Attribute", attribute_name=n); L = m.link; d = m.node("BsdfDiffuse"); d.inputs[0].default_value = (1, 1, 1, 1); sh = d
        if thin: t = m.node("BsdfTranslucent"); t.inputs[0].default_value = (1, 1, 1, 1); a = m.node("AddShader"); L(d.outputs[0], a.inputs[0]); L(t.outputs[0], a.inputs[1]); sh = a
        L(sh.outputs[0], m.out.inputs[0]); nt.nodes.remove(m.b); info = m.node("ObjectInfo"); c = m.node("SeparateColor"); L(info.outputs["Color"], c.inputs[0]); q = m.node("CombineXYZ"); q.inputs[0].default_value = kind; L(c.outputs[0], q.inputs[1]); L(c.outputs[1], q.inputs[2])
        for nm, src in (("what", q.outputs[0]), ("data", at("data").outputs["Vector"]), ("flow", at("flow").outputs["Vector"])): o = m.node("OutputAOV"); o.aov_name = nm; L(src, o.inputs["Color"])
        if albedo is not None:
            o = m.node("OutputAOV"); o.aov_name = "tint"; i = m.node("TexImage"); i.image = albedo; L(i.outputs[0], o.inputs["Color"])

def materials(v):
    if v.spec.get("photo"): import shot5_photo; return shot5_photo.materials(v)
    return {k: Plain(k, i, k in ("frond", "sail", "leaf", "pennant", "flower")) for k, i in WD.KIND.items()}

def build(v, frames):
    global S; S = Shot(v, frames)

class Shot:
    def __init__(s, v, frames):
        s.v = v; pad = [min(frames), max(frames)]; s.frames = frames; s.M = M = materials(v); wind = 1.
        t = time.time(); WD.land(v, M); print(f"land {time.time() - t:.1f}s"); t = time.time(); WD.village(v, M); WD.boats(v, M, pad if len(frames) == 1 else frames); s.sway = WD.front(v, M, frames)
        t = time.time(); s.ship = SP.PaintShip(v, M, frames); print(f'ship {time.time() - t:.1f}s')
        t = time.time(); s.bend = WD.forest(v, M, wind); print(f'forest {time.time() - t:.1f}s')
        kit.camera(lambda f: dict(at=cam_at(f / 24)[0], to=cam_at(f / 24)[1], focal=FOCAL), frames)
        if v.spec.get("photo"): import shot5_photo; shot5_photo.light(v, s)
        else:
            l = kit.lamp("sun", WD.SUN, 7., 4 * math.pi ** 2 * 1e4); kit.world_color((0, 0, 0), 0.)
        s.at_frame(frames[0])
    def at_frame(s, f): t = WD.two(s.v, f); s.bend(t); s.sway(t); s.ship.at_frame(f)

# -- the passes and the painter --------------------------------------------------------------------
PASSES = ("what", "data", "flow", "tint")
def after(v):
    s = bpy.context.scene
    if v.spec.get("photo"):
        import shot5_photo; shot5_photo.after(v, S)
        old = kit.render
        def go(frames, out, still=False, until=0):
            for f in frames: S.at_frame(f); old([f], out, still, until)
        if kit.render.__name__ != "go": kit.render = go
        return
    s.render.use_motion_blur = False; s.camera.data.dof.use_dof = False; c = s.cycles; c.use_adaptive_sampling = False; c.use_denoising = False; c.pixel_filter_type = "GAUSSIAN"; c.filter_width = .01; s.render.film_transparent = True; c.max_bounces = 0; c.sample_clamp_direct = 0; c.transparent_max_bounces = 4; c.use_animated_seed = False
    l = s.view_layers[0]; l.use_pass_combined = True; l.use_pass_position = l.use_pass_normal = l.use_pass_diffuse_direct = l.use_pass_ambient_occlusion = True; s.world.light_settings.distance = 5.
    for n in PASSES: a = l.aovs.add(); a.name = n; a.type = "COLOR"
    s.render.image_settings.media_type = "MULTI_LAYER_IMAGE"; s.render.image_settings.file_format = "OPEN_EXR_MULTILAYER"; s.render.image_settings.color_depth = "32"; s.render.image_settings.exr_codec = "NONE"
    if kit.render.__name__ != "paint_frames": kit.render = paint_frames

def read(p):
    import OpenImageIO as oiio
    i = oiio.ImageInput.open(p); parts, names, k = [], [], 0
    while i.seek_subimage(k, 0): sp = i.spec(); parts.append(A(i.read_image(k, 0, 0, sp.nchannels, oiio.FLOAT)).reshape(sp.height, sp.width, sp.nchannels)); names += list(sp.channelnames); k += 1
    i.close(); a = np.concatenate(parts, -1); g = {}
    for k, n in enumerate(names): q = n.split("."); g.setdefault(q[-2] if len(q) > 1 else "Combined", {})[q[-1]] = k
    if not hasattr(read, 'said'): read.said = 1; print(sp.width, sp.height, sorted(names), flush=True)
    pick = lambda key, ch: np.stack([a[..., g[key][c]] for c in ch], -1); find = lambda s: next(k for k in g if s.lower() in k.lower().replace(" ", ""))
    out = {n: pick(n, "RGB") for n in PASSES}; out["P"] = pick(find("position"), "XYZ"); out["N"] = pick(find("normal"), "XYZ"); d = find("diffusedirect") if any("diffusedirect" in k.lower().replace(" ", "") for k in g) else find("diffdir"); out["light"] = pick(d, "R")[..., 0]
    ao = [k for k in g if "ambient" in k.lower() or k == "AO"]; out["ao"] = pick(ao[0], "R")[..., 0]; return out

def passes(f, scale, tmp, samples=16, mirror=False):
    "one set of plain passes: frame f at `scale` percent, from the camera or from its image under the water"
    s = bpy.context.scene; c = s.camera; at, to = cam_at(f / 24)
    if mirror: at, to = at * A([1, 1, -1]), to * A([1, 1, -1])
    c.animation_data_clear(); c.rotation_mode = "QUATERNION"; c.location = at; c.rotation_quaternion = kit.look(at, to); s.render.resolution_percentage = scale; s.cycles.samples = samples; s.cycles.ao_bounces_render = 0
    s.render.filepath = tmp; bpy.ops.render.render(write_still=True); q = read(tmp); os.remove(tmp); return q, cam_of(f, mirror)

def cam_of(f, mirror=False):
    at, to = cam_at(f / 24); at, to = (at * A([1, 1, -1]), to * A([1, 1, -1])) if mirror else (at, to); fw = to - at; fw /= np.linalg.norm(fw); r = np.cross(fw, [0, 0, 1.]); r /= np.linalg.norm(r); u = np.cross(r, fw)
    return np.concatenate([at, r, u, fw, [FOCAL / 36.]]).astype(np.float32)

SS = float(os.environ.get("SS", 2))                                # the passes and the painting are this much finer than the picture
def paint_frames(frames, outdir, still=False, until=0):
    import shot5_paint as PT, tempfile
    s = bpy.context.scene; os.makedirs(outdir, exist_ok=True); scale = s.render.resolution_percentage; v = S.v; tmp = os.path.join("/dev/shm" if os.path.isdir("/dev/shm") else tempfile.gettempdir(), "s5pass"); big = int(round(scale * SS)); keep = os.environ.get("KEEP");
    s.render.resolution_x, s.render.resolution_y = kit.W, kit.H
    def grab(f, scale, samples, mirror): s.frame_set(int(f)); S.at_frame(f); return passes(f, scale, f"{tmp}-{os.getpid()}.exr", samples, mirror)
    marks = PT.marks(v, lambda f: grab(f, 50, 1, False), S.ship.matrix, cache=os.path.join(kit.ROOT, "sim"))
    s.render.use_persistent_data = True
    for f in frames:
        out = os.path.join(outdir, f"{f:04d}.exr")
        if os.path.exists(out) and not still: continue
        if until and (time.time() > until or os.path.exists(os.path.join(kit.ROOT, "pause"))): print("BUDGET"); return
        t = time.time(); g, cam = grab(f, big, 12, False); r, cam2 = grab(f, max(scale, 50) if scale >= 50 else scale, 8, True); t1 = time.time()
        if keep: os.makedirs(keep, exist_ok=True); np.savez(os.path.join(keep, f"{f:04d}.npz"), cam=cam, cam2=cam2, ship=S.ship.matrix(f), **{"g_" + k: x.astype(np.float32) for k, x in g.items()}, **{"r_" + k: x.astype(np.float32) for k, x in r.items()}); np.savez(os.path.join(keep, "lines.npz"), **S.ship.lines()); np.savez(os.path.join(keep, "marks.npz"), **marks)
        pic = PT.paint(v, f, g, cam, r, cam2, marks, S.ship.matrix(f), S.ship.lines(), (kit.W * scale // 100, kit.H * scale // 100)); PT.save(out, pic); print(f"FRAME {f} {time.time() - t:.1f}s (passes {t1 - t:.1f}s)", flush=True)
