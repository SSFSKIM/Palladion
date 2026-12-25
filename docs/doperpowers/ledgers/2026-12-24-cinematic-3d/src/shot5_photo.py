"""Shot 5 without its painter: the same bay as a plain render, three ways.
  photo    as shot 1 is made: real colours, bump, a sun where the sun is, a real sky, a mirror of water, air by distance
  planned  what the engine draws in a few weeks if an author aims at the painting: the painter's light colours as materials, one sun with soft shadows, a violet even fill, one mirrored step, mist as soft sheets, the painted sky as a picture
  today    the same colours under a sun and an even light, no shadow, no mist"""
import math, os
import numpy as np
import bpy, kit
from kit import Mat, A
import shot5_world as WD, shot5_paint as PT
lin = lambda h: tuple(((c + .055) / 1.055) ** 2.4 if c > .04045 else c / 12.92 for c in PT.hexc(h).tolist())
REAL = dict(ground=(.075, .10, .03), bush=(.030, .060, .014), frond=(.055, .10, .022), trunk=(.15, .115, .085), wall=(.55, .50, .42), roof=(.33, .11, .055), window=(0, 0, 0), wood=(.10, .07, .05), hull=(.1, .06, .04), spar=(.1, .06, .04), sail=(.62, .56, .46), pennant=(.35, .03, .03), boat=(.12, .09, .07), leaf=(.028, .085, .020), bark=(.17, .12, .085), flower=(.62, .03, .05), rock=(.19, .16, .14), far=(.05, .075, .035), crew=(.03, .03, .04))
PAINT = dict(ground=0x9fa055, bush=0x5a8c5c, frond=0x8fae5a, trunk=0x8f6262, wall=0xe8c4b0, roof=0xd87256, window=0, wood=0x7c4c50, hull=0x7c463c, spar=0x84503f, sail=0xffe3b0, pennant=0xd8505a, boat=0x7e5358, leaf=0x3f9470, bark=0xa8603c, flower=0xf0606a, rock=0xb07f80, far=0xa88aa8, crew=0x5a4048)

def materials(v):
    flat = v.spec.get("flat"); M = {}; hz = v.on("haze")
    for k in WD.KIND:
        c = lin(PAINT[k]) if flat else REAL[k]; m = Mat(k, color=c, rough=.75 if k not in ("leaf", "frond") else .42, spec=.3 if not flat else .1); at = m.node("Attribute", attribute_name="data"); sp = m.node("SeparateXYZ"); m.link(at.outputs["Vector"], sp.inputs[0])
        if not flat and k in PICS:
            pos = m.node("NewGeometry").outputs["Position"] if k != "bark" else m.node("TexCoord").outputs["Object"]; name, size, bump = PICS[k]; d = os.path.join(kit.ASSETS, "ph", name); mp = m.node("Mapping"); m.link(pos, mp.inputs[0]); mp.inputs["Scale"].default_value = (1 / size,) * 3; pic = lambda w, data: m.image(next(os.path.join(d, x) for x in sorted(os.listdir(d)) if w in x), mp.outputs[0], data, "BOX", .3).outputs[0]
            big = m.noise(1 / (size * 2.7), 4, .55, pos); m.set(color=m.mix(1., m.mix(.55 if k != "far" else .8, pic("_diff_", False), c), m.mix(m.range(big, .3, .7, 0, 1), (.65, .65, .68), (1.35, 1.3, 1.2)), "MULTIPLY")); m.bump(pic("_disp_", True), 1., bump)
        elif not flat and k not in ("window",):
            p = m.node("NewGeometry").outputs["Position"]; f = dict(ground=.25, bush=1.2, far=.05, rock=.8, bark=6, wall=1.5, roof=5, leaf=8, sail=1.2).get(k, 3); n = m.noise(f, 8, .62, p); m.set(color=m.mix(m.range(n, .3, .7, 0, 1), tuple(x * .5 for x in c), tuple(min(x * 1.5, .9) for x in c))); m.bump(m.noise(f * 2.5, 8, .65, p), .6, dict(ground=1.2, bush=.35, far=4., rock=.25, bark=.03, wall=.02, roof=.05).get(k, .01))
        if k == "ground" or k == "far":
            g = m.node("NewGeometry"); s = m.node("SeparateXYZ"); m.link(g.outputs["Normal"], s.inputs[0]); i = m.b.inputs["Base Color"]; old = i.links[0].from_socket if i.links else tuple(i.default_value)[:3]; m.set(color=m.mix(m.range(s.outputs[2], .55, .78, 0, 1), lin(PAINT["rock"]) if flat else cliff(m), old))
        if k == "window": m.set(emit=(1, .52, .16) if not flat else lin(0xffb45e), emit_power=m.math("MULTIPLY", sp.outputs[2], 3.2 if not flat else 1.)); m.set(color=(.02, .02, .03))
        if k in ("frond", "leaf", "sail", "pennant", "flower") and not flat: t = m.node("BsdfTranslucent"); m.put(t.inputs[0], tuple(min(1, x * (2.2 if k != "sail" else 1.2)) for x in c)); x = m.node("MixShader"); x.inputs[0].default_value = .4; m.link(m.b.outputs[0], x.inputs[1]); m.link(t.outputs[0], x.inputs[2]); m.link(x.outputs[0], m.out.inputs[0])
        if hz: air(m, flat)
        M[k] = m
    return M

PICS = dict(ground=("aerial_grass_rock", 22., 1.0), rock=("rock_face_03", 3.5, .4), bark=("palm_tree_bark", 1.6, .12), roof=("clay_roof_tiles_02", 2.6, .10), wall=("painted_plaster_wall", 3., .03), wood=("weathered_planks", 1.2, .02), boat=("weathered_planks", 1.6, .02))
def cliff(m):
    d = os.path.join(kit.ASSETS, "ph", "cliff_side"); mp = m.node("Mapping"); m.link(m.node("NewGeometry").outputs["Position"], mp.inputs[0]); mp.inputs["Scale"].default_value = (1 / 34.,) * 3; return m.image(next(os.path.join(d, x) for x in sorted(os.listdir(d)) if "_diff_" in x), mp.outputs[0], False, "BOX", .3).outputs[0]
def air(m, flat, amount=1.):
    "air by distance and height, mixed into the surface"
    src = m.out.inputs[0].links[0].from_socket; d = m.node("CameraData").outputs["View Distance"]; z = m.node("SeparateXYZ"); m.link(m.node("NewGeometry").outputs["Position"], z.inputs[0]); low = m.math("EXPONENT", m.math("DIVIDE", z.outputs[2], -70.)); f = m.math("SUBTRACT", 1., m.math("EXPONENT", m.math("MULTIPLY", m.math("MULTIPLY", d, -1 / 620. * amount), m.math("ADD", low, .25))), clamp=True)
    e = m.node("Emission"); e.inputs[0].default_value = (*lin(0xc9a0bc), 1); e.inputs[1].default_value = .9 if flat else 1.
    if not flat:
        q = PT.par(type("V", (), {"on": lambda s, w: True})(), 5., 1, 1920); dt = m.node("VectorMath", operation="DOT_PRODUCT"); m.link(m.node("NewGeometry").outputs["Incoming"], dt.inputs[0]); dt.inputs[1].default_value = (-math.sin(q.sunaz) * math.cos(q.sunel), -math.cos(q.sunaz) * math.cos(q.sunel), -math.sin(q.sunel)); g = m.math("POWER", m.math("MAXIMUM", dt.outputs["Value"], 0.), 14.); m.link(m.mix(g, (.20, .20, .24), (.95, .62, .36)), e.inputs[0])
    x = m.node("MixShader"); m.link(f, x.inputs[0]); m.link(src, x.inputs[1]); m.link(e.outputs[0], x.inputs[2]); m.link(x.outputs[0], m.out.inputs[0])

def light(v, S):
    flat = v.spec.get("flat"); q = PT.par(v, 5., 1, 1920)
    if flat:                                                                      # the painted sky as a picture round the scene
        W, H = 2048, 1024; aa = ((np.arange(W) + .5) / W - .5) * 2 * math.pi; az = np.arctan2(np.cos(aa), -np.sin(aa)); el = (np.arange(H) + .5) / H * math.pi - math.pi / 2; a, _ = PT.plate(); u = np.abs(q.skyu + az * q.skys); u = np.where(u > 1, 2 - u, u) % 1; w = np.clip(q.skyv - el * q.skys * q.pw / q.ph, 0, .999); im = a[(w[:, None] * a.shape[0]).astype(int), (u[None] * (a.shape[1] - 1)).astype(int)]; im = np.where(im <= .04045, im / 12.92, ((im + .055) / 1.055) ** 2.4); g = np.hypot(az[None] - q.sunaz, el[:, None] - q.sunel); im = im + np.exp(-(g / .05) ** 2)[..., None] * A(lin(0xffd890)) * .8
        im = np.roll(im, 0, 1); b = bpy.data.images.new("painted-sky", W, H, float_buffer=True); b.colorspace_settings.name = "Linear Rec.709"; b.pixels.foreach_set(np.concatenate([im, np.ones((H, W, 1))], -1).astype(np.float32).ravel())
        w = bpy.context.scene.world; w.use_nodes = True; nt = w.node_tree; nt.nodes.clear(); N, L = nt.nodes.new, nt.links.new; t = N("ShaderNodeTexCoord"); mp = N("ShaderNodeMapping");  L(t.outputs["Generated"], mp.inputs[0]); e = N("ShaderNodeTexEnvironment"); e.image = b; L(mp.outputs[0], e.inputs[0]); sx = N("ShaderNodeBackground"); L(e.outputs[0], sx.inputs[0]); lp = N("ShaderNodeLightPath"); fl = N("ShaderNodeBackground"); fl.inputs[0].default_value = (*lin(0xa7a0d8), 1); fl.inputs[1].default_value = .62; mx = N("ShaderNodeMixShader"); L(lp.outputs["Is Diffuse Ray"], mx.inputs[0]); L(sx.outputs[0], mx.inputs[1]); L(fl.outputs[0], mx.inputs[2]); o = N("ShaderNodeOutputWorld"); L(mx.outputs[0], o.inputs[0])
        sun = kit.lamp("sun", (0, 0, 0), .03, 7.5, lin(0xffc98c), "SUN")
        d = A(WD.SUN) - A([0, 170, 10.]); d = d / np.linalg.norm(d); fn = lambda f: {"quat": kit.look((0, 0, 0), tuple(-d))}
    else:
        kit.world_hdri(os.path.join(kit.ASSETS, "ph", "table_mountain_1_puresky", "table_mountain_1_puresky.hdr"), .55, -2.552, (1., .80, .62)); sun = None       # a real morning sky, its sun turned to where the shot has it
    if sun: kit.animate(sun, fn, S.frames)
    m = Mat("water", color=(.006, .022, .026) if not flat else lin(0x4a5f8a), rough=.03 if not flat else .06, ior=1.33, spec=.5); 
    if flat: m.set(metallic=.75, color=lin(0xc8bcd6))
    p = m.coord("Object", (.28, .75, 1.)); m.bump(m.noise(1., 5, .55, p), .10 if not flat else .05, .25 if not flat else .10)
    if v.on("haze"): air(m, flat, .6)
    bpy.ops.mesh.primitive_plane_add(size=1, location=(0, 1900, 0)); o = bpy.context.object; o.scale = (5000, 4000, 1); o.data.materials.append(m.m); m.nt.nodes["Mapping"].inputs["Scale"].default_value = (5000 * .28, 4000 * .75, 1.)
    if flat and v.on("haze"):                                                    # mist: soft sheets
        for i, r in enumerate(PT.MIST):
            y, x0, x1, fade, top, soft, sc, st, warm, low = r; fade = fade * 2.5; k = Mat(f"mist{i}"); g = k.node("NewGeometry").outputs["Position"]; s = k.node("SeparateXYZ"); k.link(g, s.inputs[0]); mp = k.node("Mapping"); k.link(g, mp.inputs[0]); mp.inputs["Scale"].default_value = (1 / sc, 1, 3 / sc); n = k.noise(1., 4, .5, mp.outputs[0]); h = k.math("ADD", k.math("DIVIDE", k.math("SUBTRACT", top, s.outputs[2]), soft), k.math("MULTIPLY", k.math("SUBTRACT", n, .5), 4.)); f = k.range(h, -.45, .75, 0, st); f = k.math("MULTIPLY", f, k.math("MULTIPLY", k.range(s.outputs[0], x0 - fade, x0 + fade, 0, 1), k.range(s.outputs[0], x1 + fade, x1 - fade, 0, 1)))
            e = k.node("Emission"); e.inputs[0].default_value = (*lin(0xe8bcb0 if warm > .35 else 0xcdb4dc), 1); t = k.node("BsdfTransparent"); x = k.node("MixShader"); k.link(f, x.inputs[0]); k.link(t.outputs[0], x.inputs[1]); k.link(e.outputs[0], x.inputs[2]); k.link(x.outputs[0], k.out.inputs[0]); z1 = top + soft * 3; o = WD.raw(f"mist{i}", [(x0 - fade, y, 0), (x1 + fade, y, 0), (x1 + fade, y, z1), (x0 - fade, y, z1)], [(0, 1, 2, 3)], k); o.visible_shadow = o.visible_diffuse = False

def after(v, S):
    s = bpy.context.scene; c = s.cycles; c.samples = max(c.samples, 24); c.use_denoising = True; c.denoiser = "OPENIMAGEDENOISE"; c.max_bounces = 6; c.diffuse_bounces = 3; c.glossy_bounces = 4; c.transparent_max_bounces = 24; s.camera.data.dof.use_dof = False
    if v.light == "planned": kit.fill(None, .0, 4.); c.glossy_bounces = 1; c.diffuse_bounces = 1; s.world.light_settings.ao_factor = 0.; c.use_fast_gi = False
    if v.light == "today": c.glossy_bounces = 0; c.diffuse_bounces = 0; c.use_fast_gi = False
