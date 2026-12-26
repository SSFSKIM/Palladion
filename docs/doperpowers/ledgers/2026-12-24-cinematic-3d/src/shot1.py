"""Shot 1, the storm. 8 s at 24. The great wave is there from the first frame and taken for the far sky's edge; lightning behind it shows what it is; then it comes."""
import os, math, sys
import numpy as np
import bpy, kit
from kit import *
import shot1_sea as S, shot1_ship as SH, shot1_spray as SP
N, FPS = 192, 24
PLAN = ["through", "refraction", "cloth", "drops", "simulated"]        # what bends in the engine bends by a formula: a sea of 40 waves and the great one, its small waves and its foam as still pictures; stiff sails; spray as soft balls only
VARIANTS = {"target": {}, "planned": dict(light="planned", off=PLAN), "today": dict(light="today", off=PLAN + ["spray", "haze", "dof", "mblur", "soft", "shadow", "mirror"]),
            "no-foam": dict(off=["foam"]), "no-spray": dict(off=["spray"]), "no-through": dict(off=["through"]), "no-detail": dict(off=["detail"]), "no-lightning": dict(off=["lightning"]), "no-air": dict(off=["cloud", "haze"]),
            "no-cloth": dict(off=["cloth"]), "no-weight": dict(off=["weight"]), "no-mblur": dict(off=["mblur"]), "no-lens": dict(off=["dof", "mblur", "camera"])}
RENDER = dict(samples=256, bounces=6)
A_CAM = math.radians(54); D = np.array([-math.cos(A_CAM), math.sin(A_CAM), 0.]); RIGHT = np.array([D[1], -D[0], 0.]); GLOW = math.atan2(D[1], D[0]) - math.radians(3.5)
F = np.float32; PUSH = 58.; SEAS = ((.9, .45), (3.05, .85), (5.45, .6), (7.35, 1.))

# -- light in time ---------------------------------------------------------------------------------
def pulse(t, t0, a, fall): return a * math.exp(-(t - t0) / fall) if t >= t0 else 0.
def sheet_flash(t): return pulse(t, 1.500, .55, .035) + pulse(t, 1.625, 1., .10) + pulse(t, 1.79, .45, .05) + pulse(t, 7.13, .5, .07)          # behind the wave
def cloud_flash(t): return pulse(t, 4.708, .5, .04) + pulse(t, 4.833, 1., .085) + pulse(t, 5.04, .75, .13) + pulse(t, .3, .10, .06)        # inside the cloud, over the ship

class Shot:
    def __init__(s, v, frames):
        s.v, s.D = v, D; s.sea = S.Sea(fine=v.on("detail"), foam=v.on("foam"), even=not v.on("weight"), few=0 if v.on("simulated") else 40); s.ride = SH.Ride(s.sea, start=(0., 0.), course=math.radians(14), speed=1.2, glued=not v.on("weight"), seas=SEAS if v.on("weight") else ()); s.sea.ship = s.ride.water; s.sea.behind = s.behind; s.k = None
        T = np.arange(-1, N / FPS + 1, 1 / FPS); p = np.array([s.ride.pose(t)[0] for t in T]); g = np.exp(-.5 * (np.arange(-30, 31) / 9) ** 2); g /= g.sum(); s.T, s.track = T, np.stack([np.convolve(np.pad(p[:, i], 30, mode="edge"), g, "valid") for i in range(3)], 1)
        base = s.track[24] - D * 240; w = SH.kept("cam", (tuple(base), PUSH, s.sea.giant.even), lambda: np.array([s.sea.height(*(base + RIGHT * 3 * (t / 8) + D * PUSH * smooth(-1.5, 9, t))[:2][:, None], t, 1)[0] for t in T[::4]])); w = np.interp(T, T[::4], w); s.w = np.convolve(np.pad(w, 30, mode="edge"), g, "valid"); s.base = base; s.near = w
    def behind(s, t):
        "the place along the crest that the camera sees behind the ship"
        p = s.ship_at(t); return p[1] + (p[0] - s.sea.giant.crest(t)) * math.tan(A_CAM - math.radians(4))
    def ship_at(s, t): return np.array([np.interp(t, s.T, s.track[:, i]) for i in range(3)])
    def cam(s, f):
        t = f / FPS; mv = float(s.v.on("camera")); at = s.base + (RIGHT * 3 * (t / 8) + D * PUSH * smooth(-1.5, 9, t)) * mv; at[2] = np.interp(t, s.T, s.w) + 5.2 + .25 * mv * noise1(t * .9, 2)
        sh = s.ship_at(t - .20); to = sh - RIGHT * float(path([(0, 20), (4, 22), (8, 15)], t)) + np.array([0, 0, float(path([(0, 15), (3, 19), (8, 10)], t))]); to = to + np.array([0, 0, .5 * mv * noise1(t * .8, 7)]) + RIGHT * .5 * mv * noise1(t * .7, 8)
        return dict(at=tuple(at), to=tuple(to), focal=68., focus_at=tuple(sh), aperture=.16 if s.v.on("dof") else 0, roll=math.radians(.8 * noise1(t * .5, 9) - 1.2))

# -- air ------------------------------------------------------------------------------------------
def sky_nodes(m, vec, blur=False):
    "the plates by direction: colour of the sky (still, flash, flash2) round the camera's view"
    sp = m.node("SeparateXYZ"); m.link(vec, sp.inputs[0]); az = m.math("ARCTAN2", sp.outputs[1], sp.outputs[0]); da = m.math("SUBTRACT", math.atan2(D[1], D[0]), az); el = m.math("ARCSINE", sp.outputs[2]); u = m.math("ADD", m.math("DIVIDE", da, math.radians(64)), .47); w = m.math("ADD", m.math("DIVIDE", el, math.radians(36)), .02); return u, w, da, el

class W:
    "enough of kit.Mat to wire the world with the same words"
    node, link, put, math, range, noise, mix, ramp = (getattr(Mat, k) for k in ("node", "link", "put", "math", "range", "noise", "mix", "ramp"))
    def __init__(s, nt): s.nt = nt; nt.nodes.clear()

def world(v, sh, frames):
    w = bpy.context.scene.world; w.use_nodes = True; m = W(w.node_tree); g = m.node("TexCoord").outputs["Generated"]; u, h, da, el = sky_nodes(m, g); sp = m.node("SeparateXYZ"); m.link(g, sp.inputs[0]); fs = np.arange(min(frames) - 1, max(frames) + 2)
    drift = m.node("Value"); curve_of(w.node_tree, f'nodes["{drift.name}"].outputs[0].default_value', 0, fs, fs / FPS); t = drift.outputs[0]; co = m.node("CombineXYZ"); m.link(m.math("MULTIPLY", u, 9.), co.inputs[0]); m.link(m.math("MULTIPLY", h, 9.), co.inputs[1]); m.link(m.math("MULTIPLY", t, .10), co.inputs[2])
    n = m.node("TexNoise"); n.inputs["Scale"].default_value = .6; n.inputs["Detail"].default_value = 3; m.link(co.outputs[0], n.inputs[0]); q = m.node("SeparateColor"); m.link(n.outputs[1], q.inputs[0])
    uv = m.node("CombineXYZ"); m.link(m.math("ADD", m.math("SUBTRACT", u, m.math("MULTIPLY", t, .0022)), m.math("MULTIPLY", m.math("SUBTRACT", q.outputs[0], .5), .035)), uv.inputs[0]); m.link(m.math("ADD", h, m.math("MULTIPLY", m.math("SUBTRACT", q.outputs[1], .5), .035)), uv.inputs[1])
    def plate(name):
        i = m.node("TexImage"); i.image = bpy.data.images.load(os.path.join(ASSETS, "s1", name)); i.extension = "EXTEND"; i.interpolation = "Cubic"; m.link(uv.outputs[0], i.inputs[0]); return i.outputs[0]
    side = m.math("SUBTRACT", 1., m.math("SMOOTHSTEP" if False else "MULTIPLY", m.range(m.math("ABSOLUTE", m.math("SUBTRACT", u, .5)), .5, 1.0, 0, 1), 1.)); up = m.range(h, .9, 1.5, 1., .85); dn = m.range(el, -.06, .0, 0, 1)
    col = plate("sky.exr"); dull = (.042, .068, .076)
    if not v.on("cloud"): col = m.ramp(h, [(0, (.55, .85, .72)), (.22, (.30, .52, .48)), (.5, (.035, .06, .07)), (1, (.012, .02, .026))])
    c = m.mix(side, dull, col); c = m.mix(1., c, (.72, .72, .72), "MULTIPLY"); tot = m.node("VectorMath", operation="SCALE"); m.link(c, tot.inputs[0]); tot.inputs["Scale"].default_value = 1.; tot = tot.outputs[0]
    if v.on("lightning"):
        for name, fn, gain, tint in (("flash.exr", cloud_flash, 9., (1.05, .95, 1.1)), ("flash2.exr", sheet_flash, 3., (.95, 1., 1.08))):
            k = m.node("Value"); curve_of(w.node_tree, f'nodes["{k.name}"].outputs[0].default_value', 0, fs, [gain * fn(f / FPS) for f in fs]); p = plate(name) if v.on("cloud") else m.ramp(h, [(0, .4), (.5, .2), (1, .02)])
            a = m.node("VectorMath", operation="SCALE"); m.link(m.mix(1., m.mix(side, (0, 0, 0), p), tint, "MULTIPLY"), a.inputs[0]); m.link(k.outputs[0], a.inputs["Scale"]); b = m.node("VectorMath", operation="ADD"); m.link(tot, b.inputs[0]); m.link(a.outputs[0], b.inputs[1]); tot = b.outputs[0]
    f = m.node("VectorMath", operation="SCALE"); m.link(tot, f.inputs[0]); m.link(m.math("MULTIPLY", up, dn), f.inputs["Scale"]); b = m.node("Background"); out = f.outputs[0]
    if v.light != "path":                                                          # the engine's sky: three colours by height for all but the eye, which sees the picture on a card behind
        k = m.node("Value"); curve_of(w.node_tree, f'nodes["{k.name}"].outputs[0].default_value', 0, fs, [1 + v.on("lightning") * (3 * sheet_flash(q / FPS) + 2 * cloud_flash(q / FPS)) for q in fs]); e3 = m.ramp(m.range(sp.outputs[2], -1, 1, 0, 1), [(0, (.004, .010, .012)), (.5, (.075, .125, .118)), (.62, (.030, .050, .058)), (1, (.020, .034, .042))]) if v.light == "planned" else m.mix(0., (.040, .066, .070), (0, 0, 0))
        a = m.node("VectorMath", operation="SCALE"); m.link(e3, a.inputs[0]); m.link(k.outputs[0], a.inputs["Scale"]); lp = m.node("LightPath"); out = m.mix(lp.outputs["Is Camera Ray"], a.outputs[0], out)
    m.link(out, b.inputs[0]); o = m.node("OutputWorld"); m.link(b.outputs[0], o.inputs[0]); w.cycles.sampling_method = "MANUAL"; w.cycles.sample_map_resolution = 1024

def haze(m, v, sh, frames, amount=1.):
    "the air in front of a surface, by its distance and height: light added and taken, without a volume. Put last into a material"
    if not v.on("haze"): return
    src = m.out.inputs["Surface"].links[0].from_socket; g = m.node("NewGeometry"); sp = m.node("SeparateXYZ"); m.link(g.outputs["Position"], sp.inputs[0]); z = sp.outputs[2]; d = m.node("CameraData").outputs["View Distance"]
    n = m.noise(.018, 4, .55, g.outputs["Position"]); low = m.math("EXPONENT", m.math("DIVIDE", m.math("SUBTRACT", -18., z), 13.)); low = m.math("MINIMUM", low, 1.6); sig = m.math("MULTIPLY", m.math("ADD", .00085, m.math("MULTIPLY", .0032, m.math("MULTIPLY", low, m.range(n, .32, .72, .1, 1.7)))), amount)
    sd = m.node("Value"); fz = np.arange(min(frames) - 1, max(frames) + 2); curve_of(m.nt, f'nodes["{sd.name}"].outputs[0].default_value', 0, fz, [float(np.linalg.norm(np.array(sh.cam(f)["focus_at"]) - sh.cam(f)["at"])) + 8 for f in fz])
    near, back = m.math("MULTIPLY", m.math("MAXIMUM", m.math("SUBTRACT", d, 60.), 0.), .06), m.math("MAXIMUM", m.math("SUBTRACT", d, sd.outputs[0]), 0.)     # most of it stands behind the ship
    k = m.math("SUBTRACT", 1., m.math("EXPONENT", m.math("MULTIPLY", m.math("MULTIPLY", m.math("ADD", near, back), sig), -1.))); lp = m.node("LightPath"); k = m.math("MULTIPLY", k, lp.outputs["Is Camera Ray"])
    neg = m.node("VectorMath", operation="SCALE"); m.link(g.outputs["Incoming"], neg.inputs[0]); neg.inputs["Scale"].default_value = -1.; _, h, da, el = sky_nodes(m, neg.outputs[0]); az = m.node("Value"); curve_of(m.nt, f'nodes["{az.name}"].outputs[0].default_value', 0, fz, [float(math.atan2(D[1], D[0]) - math.atan2(*(np.array(sh.cam(f)["focus_at"]) - sh.cam(f)["at"])[1::-1])) for f in fz])
    c = m.mix(m.math("EXPONENT", m.math("MULTIPLY", m.math("POWER", m.math("ABSOLUTE", m.math("DIVIDE", m.math("SUBTRACT", da, az.outputs[0]), .125)), 2.), -1.)), (.016, .034, .038), (.150, .245, .220))      # a paler patch of air stands behind the ship, the rest of the foot is dark
    fs = np.arange(min(frames) - 1, max(frames) + 2)
    e = m.node("Emission"); m.link(c, e.inputs[0]); i = e.inputs[1]; curve_of(m.nt, f'nodes["{e.name}"].inputs[1].default_value', 0, fs, [1 + (1.1 * sheet_flash(f / FPS) + .8 * cloud_flash(f / FPS)) * v.on("lightning") for f in fs]); x = m.node("MixShader"); m.link(k, x.inputs[0]); m.link(src, x.inputs[1]); m.link(e.outputs[0], x.inputs[2]); m.link(x.outputs[0], m.out.inputs["Surface"])

def water(v, sh, frames):
    m = Mat("water", ior=1.333, spec=.5); at = lambda n: m.node("Attribute", attribute_name=n).outputs["Fac"]; foam, air, thin, lace = at("foam"), at("air"), at("thin"), at("lace"); fs = np.arange(min(frames) - 1, max(frames) + 2)
    m.set(color=m.mix(m.math("POWER", air, 1.3), (.0016, .0085, .0105), (.040, .088, .086)), rough=m.math("ADD", m.math("ADD", .085, m.math("MULTIPLY", air, .25)), m.math("MULTIPLY", thin, .55)))
    if v.on("through"): m.set(spec=m.math("MULTIPLY", .5, m.math("SUBTRACT", 1., m.math("MULTIPLY", thin, .85), clamp=True)))
    else: m.set(color=m.mix(thin, m.mix(m.math("POWER", air, 1.3), (.0016, .0085, .0105), (.040, .088, .086)), (.30, .62, .50)))              # the best stand-in: the thin water painted a paler green
    if v.on("through"):                                                             # the light of the glow come through the thin top: how much was measured on the wave's section
        g = m.node("NewGeometry"); neg = m.node("VectorMath", operation="SCALE"); m.link(g.outputs["Incoming"], neg.inputs[0]); neg.inputs["Scale"].default_value = -1.; dot = m.node("VectorMath", operation="DOT_PRODUCT"); m.link(neg.outputs[0], dot.inputs[0]); dot.inputs[1].default_value = (math.cos(GLOW), math.sin(GLOW), 0)
        c = m.ramp(thin, [(0, (0, 0, 0)), (.18, (.003, .011, .011)), (.45, (.014, .056, .048)), (.75, (.080, .215, .168)), (1, (.36, .70, .53))]); lp = m.node("LightPath"); e = m.node("Emission"); m.link(m.mix(foam, c, m.mix(m.math("POWER", thin, .6), (0, 0, 0), m.mix(lace, (.07, .16, .13), (.36, .50, .45)))), e.inputs[0]); s_ = m.node("Value"); curve_of(m.nt, f'nodes["{s_.name}"].outputs[0].default_value', 0, fs, [1.9 + 1.2 * smooth(2.5, 7.5, f / FPS) + (4.5 * sheet_flash(f / FPS) + 1. * cloud_flash(f / FPS)) * v.on("lightning") for f in fs])
        m.link(m.math("MULTIPLY", s_.outputs[0], m.range(dot.outputs["Value"], .940, .9985, .26, 1.)), e.inputs[1])
    white = m.node("BsdfPrincipled"); m.link(m.mix(m.range(lace, .10, .75, 0, 1), (.22, .32, .32), (.86, .92, .92)), white.inputs["Base Color"]); white.inputs["Roughness"].default_value = .75; mx = m.node("MixShader"); m.link(foam, mx.inputs[0]); m.link(m.b.outputs[0], mx.inputs[1]); m.link(white.outputs[0], mx.inputs[2]); out = mx.outputs[0]
    b = m.node("Bump"); b.inputs["Strength"].default_value = .8; b.inputs["Distance"].default_value = .30; m.link(m.math("ADD", foam, lace), b.inputs["Height"]); m.link(b.outputs[0], white.inputs["Normal"])
    if v.on("through"): a = m.node("AddShader"); m.link(out, a.inputs[0]); m.link(e.outputs[0], a.inputs[1]); out = a.outputs[0]
    m.link(out, m.out.inputs[0]); haze(m, v, sh, frames); return m

# -- the sheet, made anew for every frame -------------------------------------------------------------
class Sheet:
    def __init__(s, sh, mat): s.sh, s.mat, s.o, s.f = sh, mat, None, None
    def at_frame(s, f, q):
        if s.f == f: return
        s.f = f; cols, rows = int(2250 * q), int(1900 * q); g = s.sh.sea.sheet(s.sh.cam(f), f / FPS, cols, rows, foam=s.sh.v.on("foam")); s.g = g; P = g["P"][::-1]
        if s.o is None: s.o = grid_mesh("sea", P, s.mat); [s.o.data.attributes.new(k, "FLOAT", "POINT") for k in ("foam", "air", "thin", "lace")]; s.o.data.attributes.new("velocity", "FLOAT_VECTOR", "POINT")
        me = s.o.data; me.vertices.foreach_set("co", P.astype(F).ravel()); at = me.attributes
        for k in ("foam", "air", "thin", "lace"): at[k].data.foreach_set("value", g[k][::-1].astype(F).ravel())
        at["velocity"].data.foreach_set("vector", g["V"][::-1].astype(F).ravel()); me.update()

def build(v, frames):
    sh = Shot(v, frames); sh.frames = frames; world(v, sh, frames); wat = water(v, sh, frames); ship = SH.Ship(v, frames, sh.ride, wind=(23., 11., 0.), lantern=1.7); done = set()
    for o in list(bpy.data.objects):
        for m in (o.data.materials if o.type == "MESH" else ()):
            if m and m.name not in done and m.name != "water":
                done.add(m.name); k = Mat.__new__(Mat); k.m, k.nt = m, m.node_tree; k.out = next(n for n in k.nt.nodes if n.type == "OUTPUT_MATERIAL"); haze(k, v, sh, frames)
    sheet = Sheet(sh, wat); spray = SP.Spray(v, sh, frames); camera(sh.cam, frames)
    lamp("afterglow", (0, 0, 0), math.radians(24), .9, (.55, 1., .84), "SUN", to=tuple(-np.array([math.cos(GLOW) * .97, math.sin(GLOW) * .97 , .24]))).visible_glossy = False       # the open sky behind the wave, for what rises into it
    if v.on("lightning"):
        l = lamp("bolt", (0, 0, 0), .12, 1., (.86, .84, 1.), "SUN", to=tuple(-(D * .55 + RIGHT * .62 + np.array([0, 0, .62])))); fs = np.arange(min(frames) - 1, max(frames) + 2); l.visible_glossy = False; curve_of(l.data, "energy", 0, fs, [2.2 * cloud_flash(f / FPS) for f in fs])
    s = bpy.context.scene
    def each(sc, *_):
        if sc.frame_subframe: return
        f = sc.frame_current
        if f == each.f or f not in each.ok: return
        each.f = f; import time; t0 = time.time(); q = min(max(sc.render.resolution_percentage / 100, .25), 1.); sheet.at_frame(f, q); t1 = time.time(); ship.at_frame(f); t2 = time.time(); spray.at_frame(f, sheet.g); print(f"DONE frame {f}: sea {t1 - t0:.1f}s ship {t2 - t1:.1f}s spray {time.time() - t2:.1f}s", flush=True)
    each.f = None; each.ok = set(frames); bpy.app.handlers.frame_change_pre.append(each)

def after(v):
    if v.light == "planned": kit.planned(.13, 12.)
    if v.light == "today":
        c = bpy.context.scene.cycles; c.diffuse_bounces = c.glossy_bounces = 1; bpy.data.objects["bolt"].visible_glossy = False
        for o in bpy.data.objects:
            if o.type == "LIGHT" and o.name.startswith("lantern"): o.data.animation_data_clear(); o.data.energy = 0
