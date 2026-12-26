"""Shot 4: the Earth turns under the sun. 1 unit = the Earth's radius, in the Earth's own frame (the sun goes round, west).
What moves is in shot4_plan.py, the air in shot4_air.py, the data from shot4_data.sh, shot4_prep.py and shot4_paths.py. Lines, threads
and stars are given anew for each frame by `Frame`, with widths in pixels of the picture; the air is laid over each EXR when it is written."""
import math, os, numpy as np, bpy
from kit import *
import kit, shot4_plan as P, shot4_air as Air
N, FPS = P.N, P.FPS
S4 = os.path.join(ASSETS, "s4") + "/"
RENDER = dict(samples=192, bounces=6)
VARIANTS = {
    "target": {}, "planned": {"light": "planned", "off": ["bounce", "thick"]}, "today": {"light": "today", "off": ["bounce", "thick", "shadow", "mblur", "glint", "relief", "air", "skylight"]},
    "no-air": {"off": ["air", "skylight"]}, "no-cloud-depth": {"off": ["thick"]}, "no-wind": {"off": ["wind"]}, "no-glint": {"off": ["glint", "relief"]}, "no-continuity": {"off": ["continuity"]},
    "no-order": {"off": ["order"]}, "no-type": {"off": ["type"]}, "no-mblur": {"off": ["mblur"]}, "no-lead": {"off": ["lead"]},
}
E_SUN = 3.7                                                 # white under the sun straight above is 1.24
TALL = 5.0                                                  # clouds stand this many times too high
GOLD, IVORY, PALE = A([1., .50, .085]), A([1., .90, .74]), A([.62, .80, 1.])
PXW = 1920

# -- small words for nodes ----------------------------------------------------------------------
class Net:
    def __init__(self, name):
        self.m = bpy.data.materials.new(name); self.m.use_nodes = True; self.nt = self.m.node_tree; self.nt.nodes.clear(); self.out = self.n("OutputMaterial"); self.m.cycles.emission_sampling = "NONE"; self.v = {}
    def n(self, kind, *inputs, **props):
        k = self.nt.nodes.new("ShaderNode" + kind)
        for a, b in props.items(): setattr(k, a, b)
        for i, v in enumerate(inputs): self.put(k.inputs[i], v)
        return k
    def put(self, i, v):
        if v is None: return
        if hasattr(v, "is_output"): self.nt.links.new(v, i)
        elif hasattr(v, "outputs"): self.nt.links.new(v.outputs[0], i)
        else:
            d = i.default_value
            if hasattr(d, "__len__"): v = (tuple(v) + (1.,) * 4)[:len(d)] if hasattr(v, "__len__") else (v,) * len(d)
            i.default_value = v
    def m2(self, op, a, b=0., c=0., clamp=False): return self.n("Math", a, b, c, operation=op, use_clamp=clamp).outputs[0]
    def vec(self, op, a, b=(0, 0, 0), out=0): return self.n("VectorMath", a, b, operation=op).outputs[out]
    def times(self, c, f): k = self.n("VectorMath", c, operation="SCALE"); self.put(k.inputs["Scale"], f); return k.outputs[0]
    def mix(self, f, a, b): k = self.n("Mix", data_type="RGBA"); self.put(k.inputs[0], f); self.put(k.inputs[6], a); self.put(k.inputs[7], b); return k.outputs[2]
    def fmix(self, f, a, b): k = self.n("Mix", data_type="FLOAT"); self.put(k.inputs[0], f); self.put(k.inputs[2], a); self.put(k.inputs[3], b); return k.outputs[0]
    def range(self, x, a, b, c=0., d=1., kind="LINEAR"): return self.n("MapRange", x, a, b, c, d, interpolation_type=kind).outputs[0]
    def ramp(self, x, stops):
        k = self.n("ValToRGB", x); e = k.color_ramp.elements
        while len(e) < len(stops): e.new(.5)
        for el, (p, c) in zip(e, stops): el.position = p; el.color = (*c, 1)
        return k.outputs[0]
    def image(self, file, at=None, data=True, ext="REPEAT"):
        im = bpy.data.images.load(S4 + file, check_existing=True)
        if data: im.colorspace_settings.name = "Non-Color"
        return self.n("TexImage", at, image=im, extension=ext, interpolation="Linear").outputs[0]
    def value(self, name): k = self.n("Value"); self.v[name] = k; return k.outputs[0]
    def sun(self):
        k = self.n("CombineXYZ"); self.v["sun"] = k; g = self.n("NewGeometry"); return self.vec("DOT_PRODUCT", self.vec("NORMALIZE", g.outputs["Position"]), k.outputs[0], "Value")
    def daylight(self, mu, warm=True):
        "what the air leaves of the sunlight for something at the ground, by the sun's height"
        ms = A([-.15, -.05, -.02, -.01, 0, .01, .02, .035, .055, .08, .11, .15, .2, .27, .36, .48, .64, .82, 1.]); c = np.minimum(Air.daylight(ms), 1.)
        if not warm: c = c.mean(1, keepdims=True).repeat(3, 1)
        return self.ramp(self.range(mu, -.15, 1.), [((m + .15) / 1.15, x) for m, x in zip(ms, c)])

def ball(name, lon, lat, r, uv=True):
    lo, la = np.meshgrid(lon, lat); return grid_mesh(name, P.geo(lo, la, r).reshape(len(lat), len(lon), 3), None, uv=np.stack([(lo + 180) / 360, (la + 90) / 180], -1))
def camera_only(o):
    for k in ("visible_diffuse", "visible_glossy", "visible_transmission", "visible_volume_scatter", "visible_shadow"): setattr(o, k, False)
    return o

def ground(v, F):
    m = Net("ground"); o = ball("ground", np.linspace(-180, 180, 1441), np.linspace(-90, 90, 721), 1.); o.data.materials.append(m.m); uv = m.n("TexCoord").outputs["UV"]; mu = m.sun(); T = m.daylight(mu, v.on("warm"))
    col = m.image("ground.jpg", uv, False); land = m.image("land.png", uv); wsp = m.image("windspeed.png", uv)
    if not v.on("warm"): col = m.mix(.75, col, m.n("RGBToBW", col).outputs[0])
    b = m.n("BsdfPrincipled"); lit = m.n("Mix", data_type="RGBA", blend_type="MULTIPLY"); m.put(lit.inputs[0], 1.); m.put(lit.inputs[6], col); m.put(lit.inputs[7], T); m.put(b.inputs["Base Color"], lit.outputs[2])
    # the sea's slope by the wind over it (Cox and Munk): mean square .003 + .00512 U; its root is the width of the mirror's spread
    mss = m.m2("MULTIPLY_ADD", wsp, 30 * .00512, .003); sea = m.m2("POWER", mss, .25); m.put(b.inputs["Roughness"], m.fmix(land, sea, .95)); b.inputs["IOR"].default_value = 1.333
    m.put(b.inputs["Specular IOR Level"], m.m2("MULTIPLY", m.m2("SUBTRACT", 1., land), .50 if v.on("glint") else 0.)); m.put(b.inputs["Specular Tint"], T)
    if v.on("relief"):
        u = m.n("Bump", 1., 8000 / 6.371e6 * 9); u.inputs["Distance"].default_value = 8000 / 6.371e6 * 9; u.inputs["Strength"].default_value = 1.; m.put(u.inputs["Height"], m.image("relief.png", uv)); m.put(b.inputs["Normal"], u.outputs[0])
    sky = m.ramp(m.range(mu, -.25, .75), [(0, (.0004, .0007, .0016)), (.15, (.0012, .003, .009)), (.27, (.012, .022, .05)), (.45, (.035, .055, .10)), (1, (.05, .075, .125))]) if v.on("skylight") else (.02, .02, .02)
    e = m.n("Emission", m.vec("MULTIPLY", col, sky), E_SUN); photo = m.n("AddShader", b, e)
    # the drawing: ink, land a little lighter, the coast as one thin line, day and night as they are
    cs = m.m2("MULTIPLY", m.m2("SUBTRACT", m.image("coast.png", uv), .5), 8.); w = m.value("line"); inside = m.range(cs, m.m2("MULTIPLY", w, -.5), m.m2("MULTIPLY", w, .5)); line = m.n("MapRange", m.m2("ABSOLUTE", cs), m.m2("MULTIPLY", w, .35), w, 1., 0.).outputs[0]
    day = m.range(mu, -.10, .42, .20, 1., "SMOOTHSTEP"); ink = m.mix(inside, (.0060, .0125, .0270), (.0165, .0290, .0520)); dr = m.vec("ADD", m.times(ink, m.m2("MULTIPLY", day, 1.75)), m.times((.42, .60, .85), m.m2("MULTIPLY", line, m.m2("MULTIPLY_ADD", day, .16, .035))))
    colat = m.m2("DIVIDE", m.m2("ARCCOSINE", m.n("SeparateXYZ", m.vec("NORMALIZE", m.n("NewGeometry").outputs["Position"])).outputs[2]), math.pi / 2); now = m.value("t")
    P.CUT = None if v.on("continuity") else 5.2; P.EVEN = not v.on("order")
    if v.on("order"): k = m.range(m.m2("SUBTRACT", now, m.m2("MULTIPLY_ADD", colat, P.D1, P.D0)), 0., P.D2, 0., 1., "SMOOTHSTEP")
    else: k = m.range(now, 2.6, 6.3)
    if not v.on("continuity"): k = m.range(now, 5.2 - 1 / 48, 5.2 - 1 / 96)
    k = m.m2("MULTIPLY", k, 1 - P.KEPT if v.on("continuity") else 1.)
    m.put(m.out.inputs[0], m.n("MixShader", k, photo, m.n("Emission", dr, 1.)))
    F.set(lambda t: (m.v["sun"], P.sun(t))); F.set(lambda t: (m.v["t"], t)); F.set(lambda t: (m.v["line"], 1.25 * F.px(1. if t < 5 else 7.5) * 57.3)); return o


def clouds(v, F):
    lon = np.unique(np.concatenate([np.linspace(-180, -112, 200), np.linspace(-112, 32, 3200), np.linspace(32, 180, 420)])); lat = np.unique(np.concatenate([np.linspace(-90, -14, 200), np.linspace(-14, 66, 1900), np.linspace(66, 89.9, 160)]))
    Z = np.load(S4 + "cloud_top.npz"); lo, la = np.meshgrid(lon, lat); f = lambda a, x0, x1, y0, y1: bilin(a, (y1 - la) / (y1 - y0) * a.shape[0] - .5, (lo - x0) / (x1 - x0) * a.shape[1] - .5)
    km = f(Z["all"].astype(np.float32), -180, 180, -90, 90); w = P.smooth(-110, -107, lo) * P.smooth(30, 27, lo) * P.smooth(-20, -17, la) * P.smooth(70, 67, la); hid = f(Z["hide_all"].astype(np.float32), -180, 180, -90, 90); k2 = f(Z["near"].astype(np.float32), -110, 30, -20, 70); h2 = f(Z["hide_near"].astype(np.float32), -110, 30, -20, 70); km = km * (1 - w) + k2 * w; hid = hid * (1 - w) + h2 * w
    # the cold tells the height of the top; within it, what is whiter is thicker and stands higher; at its edges a cloud comes down to nothing
    h = (np.maximum(km, .5) * (.25 + .75 * hid) + 1.9 * hid) * P.smooth(.2, .65, hid); r = 1.0006 + (h * TALL / 6371 if v.on("thick") else .0012)
    o = grid_mesh("clouds", P.geo(lo, la, r).reshape(len(lat), len(lon), 3), None, uv=np.stack([(lo + 180) / 360, (la + 90) / 180], -1)); m = Net("clouds"); o.data.materials.append(m.m)
    uv = m.n("TexCoord").outputs["UV"]; s = m.n("SeparateXYZ", uv); x, y = s.outputs[0], s.outputs[1]; nx, ny = m.range(x, 70 / 360, 210 / 360), m.range(y, 70 / 180, 160 / 180); near = m.image("cloud_near.png", m.n("CombineXYZ", nx, ny), ext="EXTEND"); far = m.image("cloud_all.png", uv)
    e = lambda q: m.range(m.m2("ABSOLUTE", m.m2("SUBTRACT", q, .5)), .48, .5, 1., 0.); hide = m.fmix(m.m2("MULTIPLY", e(nx), e(ny)), far, near)
    th = m.value("gone"); al = m.n("MapRange", hide, m.m2("ADD", th, .28), m.m2("ADD", th, .92), 0., .99, interpolation_type="SMOOTHSTEP").outputs[0]; al = m.m2("MULTIPLY", al, m.value("veil")); mu = m.sun(); T = m.daylight(mu, v.on("warm"))
    b = m.n("BsdfDiffuse", m.vec("MULTIPLY", T, (.60, .665, .76) if v.on("lead") else (.93,) * 3), 1.); u = m.n("Bump"); u.inputs["Distance"].default_value = .0022 if v.on("thick") else .0008; u.inputs["Strength"].default_value = .8; m.put(u.inputs["Height"], hide); m.put(b.inputs["Normal"], u.outputs[0]); sk = m.ramp(m.range(mu, -.25, .75), [(0, (.0010, .0015, .0030)), (.15, (.003, .006, .016)), (.27, (.022, .032, .06)), (.45, (.06, .08, .125)), (1, (.085, .11, .16))]) if v.on("skylight") else (.03, .03, .03)
    m.put(m.out.inputs[0], m.n("MixShader", al, m.n("BsdfTransparent"), m.n("AddShader", b, m.n("Emission", sk, E_SUN)))); F.set(lambda t: (m.v["sun"], P.sun(t))); F.set(lambda t: (m.v["gone"], 1.02 * (1 - float(P.cloud(t))))); F.set(lambda t: (m.v["veil"], P.veil(t))); F.show(o, lambda t: P.CUT is None or t < P.CUT); return o

# -- lines, threads, stars: light alone ---------------------------------------------------------
def glow_material(name, color=True):
    m = Net(name); a = m.n("Attribute", attribute_name="light"); m.put(m.out.inputs[0], m.n("AddShader", m.n("BsdfTransparent"), m.n("Emission", a.outputs["Color"], 1.))); return m

class Lines:
    "n curves of m points; give(p (n, m, 3), width in pixels (n, m), light (n, m, 3)) each frame"
    def __init__(self, name, n, m):
        self.n, self.m = n, m; self.d = bpy.data.hair_curves.new(name); self.d.add_curves([m] * n); self.o = link(bpy.data.objects.new(name, self.d)); self.d.materials.append(glow_material(name).m); camera_only(self.o)
        for a, k in (("radius", "FLOAT"), ("light", "FLOAT_COLOR")):
            if a not in self.d.attributes: self.d.attributes.new(a, k, "POINT")
    def give(self, p, px, light, t):
        d = np.maximum(P.project(p, t)[1], 1e-3); r = px * d * F_PX(t) / 2; on = light.max(-1).max(-1) > 1e-4 if light.ndim == 3 else None
        if on is not None: r = r * on[:, None]
        self.d.attributes["position"].data.foreach_set("vector", p.astype(np.float32).ravel()); self.d.attributes["radius"].data.foreach_set("value", r.astype(np.float32).ravel()); c = np.concatenate([light, np.ones((*light.shape[:2], 1))], -1); self.d.attributes["light"].data.foreach_set("color", c.astype(np.float32).ravel()); self.d.update_tag()
def F_PX(t): return 36 / P.camera(t)[3] / PXW            # one pixel's width at distance 1

class Frame:
    "what is set anew at each whole frame"
    def __init__(self, frames): self.jobs = []; self.last = None
    def set(self, fn): self.jobs.append(lambda t: self._put(*fn(t)))
    def _put(self, node, val):
        if node.bl_idname == "ShaderNodeValue": node.outputs[0].default_value = float(val)
        else:
            for i, x in enumerate(val): node.inputs[i].default_value = float(x)
    def show(self, o, fn): self.jobs.append(lambda t: setattr(o, "hide_render", not fn(t)))
    def do(self, fn): self.jobs.append(fn)
    def px(self, d): return F_PX(self.t) * d
    def __call__(self, scene, dg=None):
        if self.last == scene.frame_current: return
        self.last = scene.frame_current; self.t = t = scene.frame_current / FPS
        for j in self.jobs: j(t)

def threads(v, F):
    Z = np.load(S4 + "paths.npz"); Q, V, top, born, life, luck, tail = [Z[k] for k in ("p", "v", "top", "born", "life", "luck", "tail")]; M = 20; L = Lines("wind", len(born), M); top = top.astype(np.float32); s = np.linspace(0, 1, M); steps = Q.shape[1]
    def job(t):
        w = float(P.wind(t)); L.o.hide_render = w < .002 or not v.on("wind")
        if L.o.hide_render: return
        age = t - born; live = (age > 0) & (age < life); a = np.maximum(age[:, None] - tail * (1 - s[None]), 0); k = np.clip(a * FPS, 0, steps - 1.001); i = k.astype(int); f = (k - i)[..., None]; r = np.arange(len(born))[:, None]
        p = P.unit(Q[r, i] * (1 - f) + Q[r, i + 1] * f); h = top[r, i] * (1 - f[..., 0]) + top[r, i + 1] * f[..., 0]; sp = V[r, i]; eye = P.camera(t)[0]
        env = P.smooth(0, .6, age) * P.smooth(0, .7, life - age) * live; keep = luck < w * 1.02 + .0; g = np.clip((sp - 2.5) / 11, .05, 2.) ** 1.5 if v.on("lead") else np.clip(sp / 14, .12, 2.2) ** 1.15; few = np.where(luck < .13, 1.9, .62)[:, None]           # the wind goes thread by thread
        z = P.project(p, t)[1]; dist = np.clip(.9 / np.maximum(z, .05), .35, 1.25); lit = env[:, None] * (keep * P.smooth(0, .12, w * 1.02 - luck + .02))[:, None] * (.05 + .95 * s[None] ** 2.2) * g * few * dist
        head = np.zeros(M); head[-2:] = (.6, 1.6); warm = np.clip((sp - 5) / 12, 0, 1)[..., None]; col = A([.70, .82, 1.]) * (1 - warm) + A([1., .86, .62]) * warm if v.on("lead") else np.ones((*sp.shape, 1)) * A([.93, .96, 1.]); light = col * (lit * (.95 + 1.8 * head[None]))[..., None]
        px = (.40 + .75 * s[None] ** .8) * (.75 + .5 * np.clip(sp / 16, 0, 1.5)) * np.where(luck < .13, 1.35, .9)[:, None] * np.clip(dist, .7, 1.15); px = px * (light.max(-1) > 1e-4); L.give(p * (1.0012 + (h * TALL + 2.) / 6371)[..., None], px, light, t)
    F.do(job); return L

def lines(v, F):
    M = 128; n = 24 + 4; L = Lines("lines", n, M); lat = np.linspace(0, 1, M)
    def job(t):
        p, w, c = np.zeros((n, M, 3)), np.zeros((n, M)), np.zeros((n, M, 3)); no = float(P.noon(t)); dr = float(P.flat(t))
        for k in range(24):
            lo = -15. * k; top = 88 - (11 if k % 6 else 6) * dr; la = lat * top; u = la / 88; st, cm = P.stands(t, lo, u), P.comes(t, lo, u); near = math.exp(-(((lo - no + 180) % 360 - 180) / 3.2) ** 2); passed = dr * P.smooth(0, 4, lo - no) * (lo <= 0) * (lo > KING)
            p[k] = P.geo(lo, la, 1 + .046 * st); w[k] = .95 + .15 * dr + .25 * passed; base = PALE * (.52 - .33 * dr); c[k] = cm[:, None] * (base + (GOLD * .62 - base) * passed) * (1 - near) * (1 - .45 * dr * (1 - la / 90))[:, None] * (1 - .72 * float(P.rush(t)) * (lo < -100 and lo > -260))
        # noon: from the pole out over the edge, where the sun stands
        long = 4. * dr; la = 89.99 - lat * (89.99 + long * 0); u = la / 88; cm = P.comes(t, 0., np.minimum(u, 1)); st = P.stands(t, 0., np.minimum(u, 1)); p[24] = P.geo(no, la, 1 + .052 * st + .053 * dr * P.smooth(.80, 1., lat)); w[24] = (2.6 + 1.6 * dr) * (1 - .0 * lat); c[24] = GOLD * 2.6 * cm[:, None] * P.smooth(0, .02 + .0 * dr, lat + .02)[:, None]
        # London keeps a hand when noon has left
        on = float(P.smooth(P.LEAVE - .05, P.LEAVE + .3, t)); p[25] = P.geo(0., la, 1 + .050 + .035 * dr * P.smooth(.80, 1., lat)); w[25] = 2.6; c[25] = IVORY * 1.15 * on
        # the track, brightest behind the ship
        x = np.linspace(0, float(P.sailed(t)), M); p[26] = P.track(x) * (1.0025 + .010 * np.sin(np.pi * x) + .036 * dr)[:, None]; fresh = np.exp(-(x[-1] - x) / .22); w[26] = 3.0 - .8 * dr; c[26] = GOLD * (1.5 + 2.0 * fresh[:, None] * (1 - dr)) * (1 - .6 * dr)
        # the measure outside the edge, from London to noon
        a = np.linspace(0, no if no < 0 else 0, M); q = float(P.smooth(P.LEAVE, P.LEAVE + .25, t)); p[27] = P.geo(a, 0., P.RIM) + A([0, 0, .0]); w[27] = 1.5; c[27] = IVORY * .75 * q
        L.give(p, w, c, t)
    F.do(job); return L
KING = P.KINGSTON

def points(v, F):
    "stars where they stood, the ship, the sun at the end of the hand"
    Z = np.load(S4 + "stars.npz"); d0, mag = Z["d"], Z["mag"]; n = len(mag); cl = np.interp(Z["ci"], [-.2, .3, .8, 1.6], [0, 1, 2, 3]); C = A([(.70, .82, 1.), (.93, .96, 1.), (1., .92, .78), (1., .76, .5)]); i = np.minimum(cl.astype(int), 2); f = (cl - i)[:, None]; col = C[i] * (1 - f) + C[i + 1] * f; X = 3
    pc = bpy.data.pointclouds.new("points"); pc.resize(n + X); o = link(bpy.data.objects.new("points", pc)); pc.materials.append(glow_material("points").m); camera_only(o); pc.attributes.new("light", "FLOAT_COLOR", "POINT"); 
    if "radius" not in pc.attributes: pc.attributes.new("radius", "FLOAT", "POINT")
    def job(t):
        a = np.radians(15 * (P.GST0 + (P.gmt(t) - 12) * 1.0027)); c, s = math.cos(-a), math.sin(-a); d = np.stack([d0[:, 0] * c - d0[:, 1] * s, d0[:, 0] * s + d0[:, 1] * c, d0[:, 2]], 1); e, R, foc = P.axes(t); p = np.empty((n + X, 3)); r = np.empty(n + X); L = np.zeros((n + X, 3)); p[:n] = e + d * 300; px = F_PX(t)
        flux = np.minimum(10 ** (-.4 * (mag - 1.)), 4.); r[:n] = 300 * px * np.clip(.62 + .5 * flux ** .4, .6, 1.5); L[:n] = col * (1.1 * flux ** .62)[:, None]
        x = float(P.sailed(t)); dr = float(P.flat(t)); p[n] = P.track(x) * (1.0032 + .036 * dr); r[n] = P.project(p[n], t)[1] * px * (3.3 + .5 * dr); L[n] = A([1., .86, .62]) * (9 - 5 * dr)
        no = float(P.noon(t)); la = 0.; p[n + 1] = P.geo(no, 0., P.RIM); on = P.smooth(5.4, 6.0, t); r[n + 1] = P.project(p[n + 1], t)[1] * px * 8. * on; L[n + 1] = A([1., .66, .22]) * 7 * on
        p[n + 2] = (0, 0, 1.052); on = P.smooth(5.6, 6.2, t); r[n + 2] = P.project(p[n + 2], t)[1] * px * 4. * on; L[n + 2] = IVORY * 1.6 * on
        pc.attributes["position"].data.foreach_set("vector", p.astype(np.float32).ravel()); pc.attributes["radius"].data.foreach_set("value", r.astype(np.float32)); pc.attributes["light"].data.foreach_set("color", np.concatenate([L, np.ones((n + X, 1))], 1).astype(np.float32).ravel()); pc.update_tag()
    F.do(job); return o

def slices(v, F):
    "the angle as a sheet of light: each hour's slice comes on as noon crosses it"
    a = np.concatenate([np.linspace(-15. * k - .35, max(-15. * (k + 1) + .35, KING), 10) for k in range(6)]); la = np.linspace(86, 0, 30); lo, lt = np.meshgrid(a, la); o = grid_mesh("slices", P.geo(lo, lt, 1.047).reshape(len(la), len(a), 3)); m = glow_material("slices"); a_ = m.n("Attribute", attribute_name="tint"); m.put(next(n for n in m.nt.nodes if n.type == "BSDF_TRANSPARENT").inputs[0], a_.outputs["Color"]); o.data.materials.append(m.m); ti = o.data.attributes.new("tint", "FLOAT_COLOR", "POINT"); at = o.data.attributes.new("light", "FLOAT_COLOR", "POINT"); camera_only(o); k = np.repeat(np.arange(6), 10)
    def job(t):
        no = float(P.noon(t)); o.hide_render = no >= -.4
        if o.hide_render: return
        gap = np.zeros(len(a)); x = P.smooth(0, 1., (a - no) / 1.2); done = np.array([P.when(max(-15. * (q + 1), KING)) for q in range(6)]); since = t - done[k]; pop = np.where(since > 0, np.exp(-np.maximum(since, 0) / .16), 0.); trail = np.exp(-np.maximum(a - no, 0) / 9.) * (1 - P.smooth(P.REACH - .25, P.REACH + .3, t))
        edge = (1 - lt / 90); rim = .13 + .20 * edge + 1.9 * np.clip((edge - .80) / .20, 0, 1) ** 1.5; L = GOLD * (x * (.095 + .14 * pop + .16 * trail))[None, :, None] * rim[..., None]; T = 1 - (1 - A([.98, .93, .86])) * x[None, :, None] * np.ones_like(L); ti.data.foreach_set("color", np.concatenate([T, np.ones((*L.shape[:2], 1))], -1).astype(np.float32).ravel()); at.data.foreach_set("color", np.concatenate([L, np.ones((*L.shape[:2], 1))], -1).astype(np.float32).ravel()); o.data.update_tag()
    F.do(job); return o

def words(v, F):
    fonts = {k: bpy.data.fonts.load(S4 + f) for k, f in dict(text="LibreCaslonText-Regular.ttf", italic="LibreCaslonText-Italic.ttf", display="LibreCaslonDisplay-Regular.ttf").items()}
    def put(s, x, y, size, kind, align, light, col=IVORY, z=0.):
        "words lying in the plane of the equator, seen from above the Pole with London up; x to the right, y up"
        c = bpy.data.curves.new(s, "FONT"); c.body = s; c.font = fonts[kind]; c.size = size; c.align_x = align; c.align_y = "BOTTOM_BASELINE"; c.resolution_u = 6; o = link(bpy.data.objects.new(s, c)); at = Vector((y, -x, z))
        o.matrix_world = Matrix(((0, 1, 0, at.x), (-1, 0, 0, at.y), (0, 0, 1, at.z), (0, 0, 0, 1))); m = Net(s); k = m.value("light"); m.put(m.out.inputs[0], m.n("AddShader", m.n("BsdfTransparent"), m.n("Emission", tuple(col), k))); c.materials.append(m.m); camera_only(o)
        def job(t): x = float(light(t)); o.hide_render = x < .002; m.v["light"].outputs[0].default_value = x
        F.do(job); return o
    on = lambda a, b=.3: (lambda t: P.smooth(a, a + b, t)); L0, L1 = P.LEAVE, P.REACH
    put("London", *P.LONDON, "text", "CENTER", lambda t: 1.0 * on(P.when(-14.))(t))
    put("Kingston, Jamaica", *P.SHIP, "text", "LEFT", lambda t: 1.0 * on(L1 - .12)(t))
    nn = put("noon", 0, 1.3, .088, "italic", "CENTER", lambda t: .9 * on(5.75)(t) * (1 - P.smooth(P.when(-28.), P.when(-42.), t)), GOLD * .5 + IVORY * .5)
    def ride(t): a = math.radians(float(P.noon(t))); r = P.RIM + .072; w = P.smooth(0, .9, -a); nn.matrix_world.translation = Vector((r * math.cos(a) - .030, r * math.sin(a) - .10 * w, 0)); nn.data.align_x = "CENTER"
    F.do(ride)
    # the hours step as the hand passes them, the degrees run with it: both are read off the hand itself, at each frame
    w_ = [(x, P.reading(x)[0]) for x in np.arange(L0, 9, 1 / 240)]; at = [b[0] for a, b in zip(w_, w_[1:]) if a[1] != b[1]]
    beat = lambda t: 1.3 * sum(math.exp(-(t - a) / .14) for a in at if t >= a)
    big = put("5 h 7 min", *P.COUNT, "display", "LEFT", lambda t: (.95 + beat(t)) * bool(P.reading(t)[0]), GOLD * .5 + IVORY * .5); deg = put("76.8\u00b0", *P.DEGREES, "text", "LEFT", lambda t: .8 * bool(P.reading(t)[1]))
    def read(t): big.data.body, deg.data.body = P.reading(t)
    F.do(read)

def caption(v, F):
    "instead of words in the world: a line over the bottom of the picture"
    c = bpy.data.curves.new("caption", "FONT"); c.body = "London \u2013 Kingston, Jamaica:  76.8\u00b0  =  5 h 7 min"; c.size = .085; c.align_x = "CENTER"; o = link(bpy.data.objects.new("caption", c)); o.matrix_world = Matrix(((0, 1, 0, -1.12), (-1, 0, 0, -.36), (0, 0, 1, 1.07), (0, 0, 0, 1))); m = Net("caption"); m.put(m.out.inputs[0], m.n("Emission", (1, 1, 1), 1.)); c.materials.append(m.m); camera_only(o); F.show(o, lambda t: t >= P.REACH - .04)

def build(v, frames):
    P.CUT = None if v.on("continuity") else 5.2; P.EVEN = not v.on("order")
    s = bpy.context.scene; world_color((0, 0, 0), 0.); F = Frame(frames); ground(v, F); clouds(v, F); threads(v, F); lines(v, F); points(v, F); slices(v, F)
    words(v, F) if v.on("type") else caption(v, F)
    fr = [f for f in range(min(frames), max(frames) + 1)]
    def cam(f): e, a, u, foc = P.camera(max(f / FPS, 0)); return dict(at=e, to=a, up=u, focal=foc, focus=1.)
    c = camera(cam, fr); c.data.dof.use_dof = False; c.data.clip_start = .001
    l = lamp("sun", (0, 0, 0), math.radians(.53), E_SUN, tuple(Air.SUN), "SUN", (-1, 0, 0)); animate(l, lambda f: {"quat": look(P.sun(f / FPS) * 10, (0, 0, 0))}, fr)
    bpy.app.handlers.frame_change_pre.append(F); F.last = None; s.frame_set(min(frames)); build.F = F

def after(v):
    s = bpy.context.scene; s.cycles_curves.shape = "RIBBONS"; s.cycles_curves.subdivisions = 2; s.cycles.transparent_max_bounces = 96; s.cycles.sample_clamp_indirect = 4; s.cycles.diffuse_bounces = 3 if v.on("bounce") else 0; s.cycles.glossy_bounces = 1; s.cycles.filter_width = 1.5
    if v.light in ("planned", "today"): s.cycles.diffuse_bounces = 0
    if v.on("air"):
        def write(scene, *_): lay_air(bpy.path.abspath(scene.render.filepath), scene, v)
        bpy.app.handlers.render_write.append(write)

def lay_air(file, scene, v, sun_power=E_SUN):
    "light through the air, on the written picture: exact at the edge of the ball, coarser within, where it changes slowly"
    import OpenImageIO as oiio, time; from concurrent.futures import ThreadPoolExecutor; t0 = time.time(); inp = oiio.ImageInput.open(file); spec = inp.spec(); im = inp.read_image("half"); inp.close(); h, w = im.shape[:2]; o = scene.camera; t = (scene.frame_current + .25) / FPS
    if o.animation_data: e, a, u, foc = P.camera(t); q = look(e, a, u); k = float(P.air(t))
    else: e = A(o.matrix_world.translation); q = tuple(o.matrix_world.to_quaternion()); foc = o.data.lens; k = 1.
    if P.CUT is not None and t >= P.CUT: return
    fy = 2 * math.atan(18 / foc * h / w); sun = P.sun(t); ST = 4; lw, lh = w // ST + 2, h // ST + 2; Air.sun_table()
    def low(rows): return Air.air(e, Air.rays(q, 2 * math.atan(math.tan(fy / 2) * lh * ST / h), lw, lh, rows=rows), sun, k, power=sun_power)
    big = lambda a: np.stack([cubic(a[..., i], h, w, ST) for i in range(3)], -1)
    with ThreadPoolExecutor(4) as ex: parts = list(ex.map(low, np.array_split(np.arange(lh), 8)))
    L, T = [big(np.concatenate([p[i] for p in parts])) for i in (0, 1)]
    d = Air.rays(q, fy, w, h); b = d @ e; imp = np.sqrt(np.maximum(e @ e - b * b, 0)); band = (imp > 1 - .012 - 2.5 * ST * F_PXf(foc, w) * np.linalg.norm(e)) & (imp < Air.TOP + 6 * ST * F_PXf(foc, w) * np.linalg.norm(e)); ys, xs = np.nonzero(band)
    if len(ys):
        X, Y = 18 / foc, 18 / foc * h / w; R = A(Quaternion(q).to_matrix())
        def fine(ix):
            l, th = 0, 0
            for dx, dy in ((.12, .38), (.38, .88), (.62, .12), (.88, .62)): r = np.stack([((xs[ix] + dx) / w * 2 - 1) * X, (1 - (ys[ix] + dy) / h * 2) * Y, -np.ones(len(ix))], -1); r /= np.linalg.norm(r, axis=1)[:, None]; x, y = Air.air(e, r @ R.T, sun, k, power=sun_power); l, th = l + x / 4, th + y / 4
            return l, th
        with ThreadPoolExecutor(4) as ex: res = list(ex.map(fine, np.array_split(np.arange(len(ys)), 16)))
        L[ys, xs] = np.concatenate([r[0] for r in res]); T[ys, xs] = np.concatenate([r[1] for r in res])
    im = im.astype(np.float32); im[..., :3] = im[..., :3] * T + np.maximum(L, 0); out = oiio.ImageOutput.create(file); sp = oiio.ImageSpec(w, h, im.shape[2], "half"); sp.channelnames = spec.channelnames; sp.attribute("compression", "dwaa"); out.open(file, sp); out.write_image(im.astype(np.float32)); out.close(); print(f"AIR {time.time() - t0:.1f}s")
def F_PXf(foc, w): return 36 / foc / w
def bilin(a, y, x):
    y, x = np.clip(y, 0, a.shape[0] - 1.001), np.clip(x, 0, a.shape[1] - 1.001); i, j = y.astype(np.int32), x.astype(np.int32); u, w = (y - i).astype(np.float32), (x - j).astype(np.float32); return (a[i, j] * (1 - w) + a[i, j + 1] * w) * (1 - u) + (a[i + 1, j] * (1 - w) + a[i + 1, j + 1] * w) * u
def cubic(a, h, w, s):
    "a picture of one value for each s x s block, brought to h x w (Catmull-Rom)"
    def ax(n, m, size): x = np.clip((np.arange(size) + .5) / s - .5 + (n * s - size) / 2 / s, 0, n - 1); i = np.minimum(x.astype(int), n - 2); u = (x - i).astype(np.float32); return [np.clip(i + k, 0, n - 1) for k in (-1, 0, 1, 2)], [(-u + 2 * u ** 2 - u ** 3) / 2, (2 - 5 * u ** 2 + 3 * u ** 3) / 2, (u + 4 * u ** 2 - 3 * u ** 3) / 2, (-u ** 2 + u ** 3) / 2]
    i, c = ax(a.shape[1], 0, w); b = sum(a[:, k] * q[None] for k, q in zip(i, c)); i, c = ax(a.shape[0], 0, h); return sum(b[k] * q[:, None] for k, q in zip(i, c)).astype(np.float32)
