"The workshop: bench, drum and movement, candle, window with a moon, shelves, haze and dust"
from kit import *
import kit, shot2_movement as mv, shot2_act as act_
from shot2_act import C
PH = os.path.join(ASSETS, "ph"); S = .00215; ZM = .098                # the movement's scale, and the height of its z = 0 on the bench
CANDLE = A([.262, -.545, 0.]); WARM = (1., .56, .23); MOON = (.40, .58, 1.)
def wood(name, folder, v, scale=1., tint=(1, 1, 1), rough=None, coord="UV", proj="FLAT", bump=1., **kw):
    if not v.on("texture"): return Mat(name, color=tuple(.16 * t * c for t, c in zip(tint, (1., .55, .30))), rough=.5)
    m = Mat(name, **kw); at = m.coord(coord, (scale,) * 3) if not hasattr(scale, "__len__") else m.coord(coord, scale); return surface_set(name, os.path.join(PH, folder), None, scale if not hasattr(scale, "__len__") else 1., bump, tint, **kw) if coord == "UV" and not hasattr(scale, "__len__") else _box(name, folder, scale, tint, bump, **kw)
def _box(name, folder, scale, tint, bump, **kw):
    m = Mat(name, **kw); d = os.path.join(PH, folder); f = lambda k: next(os.path.join(d, x) for x in sorted(os.listdir(d)) if k in x); at = m.coord("Object", scale if hasattr(scale, "__len__") else (scale,) * 3)
    c = m.image(f("_diff_"), at, proj="BOX").outputs[0]; m.set(color=m.mix(1., c, tint, "MULTIPLY"), rough=m.image(f("_rough_"), at, True, "BOX").outputs[0]); m.bump(m.image(f("_disp_"), at, True, "BOX").outputs[0], .5 * bump, .004); return m
def box(name, lo, hi, mat, bevel=.003, parent=None):
    bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1); [setattr(x, "co", Vector([(a + b) / 2 + c * (b - a) for a, b, c in zip(lo, hi, x.co)])) for x in bm.verts]
    if bevel: bmesh.ops.bevel(bm, geom=bm.edges, offset=bevel, segments=2, affect="EDGES")
    uv = bm.loops.layers.uv.new("UVMap")
    for f in bm.faces:
        n = f.normal; k = max(range(3), key=lambda i: abs(n[i])); a, b = [(1, 2), (0, 2), (0, 1)][k]
        for l in f.loops: l[uv].uv = (l.vert.co[a], l.vert.co[b])
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free(); return finish_mesh(name, me, mat, 30, parent, (0, 0, 0))

def brass(name, v, color=(.80, .53, .22), rough=.24, tarnish=.6):
    m = Mat(name, color=color, metallic=1, rough=rough)
    if v.on("texture"):
        o = m.coord("Object", (1, 1, 1)); n = m.noise(9, 7, .65, o, .4); f = m.noise(70, 5, .7, o); sm = m.noise(26, 3, .5, m.coord("Object", (1, 1, .3)), 1.2)
        m.set(rough=m.math("ADD", m.range(n, .3, .75, rough * .7, rough * 1.9), m.range(f, .4, .8, -.03, .10)), color=m.mix(m.range(m.math("ADD", n, m.math("MULTIPLY", sm, .35)), .62, .95, 0., tarnish), color, (.20, .095, .035))); m.bump(m.math("ADD", n, m.math("MULTIPLY", f, .15)), .25, .0015)
        if v.on("aniso"): m.set(aniso=.5); m.link(m.node("Tangent", direction_type="RADIAL", axis="Z").outputs[0], m.b.inputs["Tangent"])
    return m

def movement(v, frames):
    "shot 3's movement, its balance swinging by this shot's own time"
    for k in ("lights", "dust", "cam"): setattr(mv, k, lambda *a: None)
    w0 = mv.wheel; mv.clock = lambda t, timing=True: t; mv.balance = lambda c: act_.swing(c * FPS_); mv.wheel = lambda c: w0(max(0., c - act_.TICK / FPS_) * mv.TB / act_.PERIOD); mv.detent = lambda c: 0.; mv.passing = lambda c: 0.; mv.chain = lambda M: None
    had = set(bpy.data.objects); vv = Variant("m", {"off": ["dust", "hdri"] + [k for k in ("texture", "aniso") if not v.on(k)]}); mv.build(vv, frames); root = empty("movement"); root.scale = (S,) * 3; root.location = (C[0] - .004, C[1] + .002, ZM); root.rotation_euler = (0, 0, math.radians(TURN))
    for o in [o for o in bpy.data.objects if o not in had]:
        if o.name.startswith("box"): bpy.data.objects.remove(o); continue
        if o.parent is None and o is not root: o.parent = root
    dull = brass("ring-gilt", v, (.34, .19, .065), .55, .5)
    for n in ("ring-plate",): bpy.data.objects[n].data.materials[0] = dull.m
    return root
FPS_ = 24; TURN = 205.
def drum(v):
    B = brass("drum-brass", v); D = brass("drum-dark", v, (.62, .38, .15), .3, .8); at = (C[0], C[1], 0)
    lathe("drum", fillet([(0, .012), (.050, .012), (.056, .0), (.062, .0), (.064, .010), (.074, .018), (.092, .038), (.104, .062), (.1085, .078), (.1125, .080), (.1125, .086), (.1085, .088), (.1085, .104), (.1135, .106), (.1155, .110), (.1135, .114), (.1075, .115), (.1035, .1135), (.1025, .108), (.1025, .070), (0, .070)], .003, 4), 220, B, None, at, 35)
    # the lid stands open on the left, a dark dish that frames her
    h = empty("hinge", (C[0] - .116, C[1] + .012, .112)); h.rotation_euler = (0, 0, math.radians(14)); t = empty("lid-turn", (0, 0, 0), h); t.rotation_euler = (0, math.radians(-104), 0)
    lathe("lid", fillet([(0, .034), (.05, .032), (.085, .024), (.106, .010), (.113, .004), (.116, .0), (.113, -.004), (.106, -.002), (.100, .006), (.080, .018), (.045, .026), (0, .028)], .003, 4), 200, B, t, (.116, 0, 0), 35)
    for dy in (-.018, 0, .018): c = lathe("knuckle", fillet([(0, -.0085), (.0055, -.0085), (.0055, .0085), (0, .0085)], .001), 32, B, h, (0, dy, 0)); c.rotation_euler = (math.pi / 2, 0, 0)
    # a ring handle on the right
    a = math.radians(-38); p = Vector((C[0] + .115 * math.cos(a), C[1] + .115 * math.sin(a), .094)); k = empty("handle", p); k.rotation_euler = (0, 0, a); s = lathe("boss", fillet([(0, -.004), (.013, -.004), (.013, .002), (.008, .005), (.0065, .013), (.009, .016), (.009, .020), (.004, .024), (0, .024)], .001), 48, B, k, (0, 0, 0)); s.rotation_euler = (0, math.pi / 2, 0)
    tube("ring", [(.013 + .004 * math.sin(x * .5), .021 * math.sin(x), -.019 + .021 * math.cos(x)) for x in np.linspace(0, 2 * math.pi, 65)[:-1]], .0027, B, k, cyclic=True)
def tweezers(R, v):
    "two springs of steel joined at the head; the root is the tip, +Z runs up the tool"
    st = Mat("tool-steel", color=(.55, .54, .53), metallic=1, rough=.23); q = empty("tweezers"); q.parent = R.rig; q.parent_type = "BONE"; q.parent_bone = "DEF-Hand.R"; L_ = R.rig.data.bones["DEF-Hand.R"].length; q.rotation_mode = "QUATERNION"
    X = Vector((.19, .97, 0)); z = -act_.AX; x = (X - z * X.dot(z)).normalized(); y = z.cross(x); q.rotation_quaternion = Matrix((x, y, z)).transposed().to_quaternion(); q.location = act_.PIN + act_.AX * act_.REACH - Vector((0, L_, 0))
    for s in (-1, 1):
        n = 60; t = np.linspace(0, 1, n); Z = t * .125; off = s * (.0006 + .0052 * np.sin(np.clip(t / .55, 0, 1) * math.pi / 2) ** 1.3 * (1 - smooth_(t, .62, 1.) * .86)); wd = .0009 + .0036 * smooth_(t, 0, .42) + .0012 * smooth_(t, .4, .8)
        P = np.zeros((n, 5, 3)); 
        for j, u in enumerate((-1, -.6, 0, .6, 1)): P[:, j] = np.stack([off + s * .0006 * (1 - u * u), wd * u, Z], 1)
        o = grid_mesh(f"blade{s}", P, st, q); m = o.modifiers.new("t", "SOLIDIFY"); m.thickness = .0011; m = o.modifiers.new("b", "BEVEL"); m.width = .0003; m.segments = 2
def smooth_(x, a, b): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)

def flick(f): return 1 + .055 * noise1(f / 24 * 1.6, 91) + .03 * noise1(f / 24 * 5.1, 92)
def candle(v, frames):
    x, y, _ = CANDLE; B = brass("stick", v, (.78, .50, .21), .2, .5); at = (x, y, 0)
    lathe("stick", fillet([(0, .004), (.043, .0), (.047, .003), (.045, .008), (.030, .013), (.013, .018), (.010, .026), (.016, .033), (.010, .040), (.0085, .050), (.013, .056), (.013, .060), (.028, .066), (.031, .070), (.028, .0715), (.0165, .069), (.016, .062), (0, .062)], .0015, 4), 140, B, None, at, 40)
    w = Mat("wax", color=(.94, .70, .47), rough=.32, coat=.3, coat_rough=.15)
    w.set(sss=1., sss_radius=(1., .78, .52), sss_scale=.012) if v.on("sss") else w.set(emit=(1., .42, .11), emit_power=w.math("POWER", w.range(w.node("SeparateXYZ", i_0=w.coord("Object")).outputs[2], .07, .152, 0., 1.), 2.2))
    if v.on("sss"): w.set(emit=(1., .43, .13), emit_power=w.math("MULTIPLY", w.math("POWER", w.range(w.node("SeparateXYZ", i_0=w.coord("Object")).outputs[2], .035, .152, 0., 1.), 1.7), .34))      # a soft glow under the scattered light: the walk alone is blotchy at any affordable sample count
    rng = random.Random(4); n, m = 96, 60; zt = .152; P = np.zeros((m, n + 1, 3)); drips = [(rng.uniform(0, 6.28), rng.uniform(.10, .22), rng.uniform(.012, .06), rng.uniform(.0012, .0028)) for _ in range(9)]
    for i in range(m):
        t = i / (m - 1)
        for j in range(n + 1):
            a = 2 * math.pi * j / n; r = .0145 - .0012 * t; rim = .0026 * math.sin(a * 2 + 1) + .0018 * math.sin(a * 3 + .3)
            for da, wd, ln, th in drips:
                d = (a - da + math.pi) % (2 * math.pi) - math.pi; dz = (1 - t) * .088; r += th * math.exp(-(d / wd) ** 2) * (smooth(ln + .006, ln - .004, dz) * (.7 + .5 * math.exp(-((dz - ln + .004) / .005) ** 2)))
            P[i, j] = (r * math.cos(a), r * math.sin(a), .064 + t * (.088 + rim))
    top = []
    for k, (rr, dz) in enumerate(((.94, .0008), (.86, -.0002), (.75, -.0025), (.45, -.0040), (.15, -.0042), (0.0, -.0042))): top.append(np.stack([P[-1, :, 0] * rr, P[-1, :, 1] * rr, P[-1, :, 2] * (1 if k < 2 else 0) + (0 if k < 2 else zt) + dz], 1))
    grid_mesh("wax", np.concatenate([P, A(top)]), w).location = at
    tube("wick", [(0, 0, .147), (.0003, 0, .152), (.0010, 0, .156), (.0022, 0, .159)], .0007, Mat("wick", color=(.01, .008, .006), rough=.9)).location = at
    F = empty("flame", (x + .001, y, .1545)); prof = [(0, 0), (.0022, .0010), (.0040, .0045), (.0050, .0095), (.0049, .0150), (.0040, .0215), (.0027, .0285), (.0013, .0350), (.0004, .0395), (0, .0410)]; prof = fillet(prof, .004, 4); fl = lathe("flame-shape", prof, 48, None, F, smooth_angle=180)
    m = Mat("flame"); g = m.node("NewGeometry"); o = m.node("SeparateXYZ"); m.link(m.coord("Object"), o.inputs[0]); h = m.range(o.outputs[2], 0., .041, 0., 1.); col = m.ramp(h, [(0., (.10, .22, 1.)), (.10, (.35, .30, .55)), (.22, (1., .42, .10)), (.5, (1., .60, .22)), (.8, (1., .55, .17)), (1., (1., .36, .07))]); pw = m.ramp(h, [(0., .010), (.12, .02), (.30, .35), (.55, 1.), (.85, .8), (1., .35)])
    lw = m.node("LayerWeight"); lw.inputs[0].default_value = .5; edge = m.math("POWER", m.math("SUBTRACT", 1., lw.outputs["Facing"]), .8); e = m.node("Emission"); m.link(col, e.inputs[0]); m.link(m.math("MULTIPLY", m.math("MULTIPLY", pw, edge), 60.), e.inputs[1]); t = m.node("BsdfTransparent"); ad = m.node("AddShader"); m.link(e.outputs[0], ad.inputs[0]); m.link(t.outputs[0], ad.inputs[1]); m.link(ad.outputs[0], m.out.inputs[0]); fl.data.materials.append(m.m); fl.visible_shadow = False; fl.visible_diffuse = False
    animate(F, lambda f: dict(rot=(.07 * noise1(f / 24 * .9, 95) + .02 * noise1(f / 24 * 3, 96), .06 * noise1(f / 24 * .8, 97) + .03, 0), scale=(1, 1, 1 + .06 * noise1(f / 24 * 1.4, 98) + .03 * noise1(f / 24 * 5, 99))), frames)
    L_ = lamp("candle", (0, 0, .026), .007, 1., WARM); L_.parent = F; animate(L_, lambda f: dict(energy=KEY * flick(f)), frames); return F
KEY = 5.2

def room(v, frames):
    W_ = _box("bench", "wood_table_worn", (.8, .8, .8), (.52, .36, .26), 1., spec=.5) if v.on("texture") else Mat("bench", color=(.06, .028, .014), rough=.45)
    box("bench", (-1.3, -1.06, -.055), (1.3, -.02, 0), W_, .006); dk = _box("panel", "dark_wooden_planks", (.7, .7, .7), (.42, .30, .22), 1.) if v.on("texture") else Mat("panel", color=(.03, .016, .009), rough=.6); pl = _box("plaster", "worn_plaster_wall", (.5, .5, .5), (.30, .25, .20), 1.) if v.on("texture") else Mat("plaster", color=(.055, .040, .030), rough=.9)
    # back wall with the window's hole; the rest of the room closes the light in
    y0 = 2.0; wx0, wx1, wz0, wz1 = -1.13, -.50, .02, 1.75
    for n, a, b, m in (("wl", (-3, y0, -.9), (wx0, y0 + .22, 2.2), pl), ("wr", (wx1, y0, -.9), (3, y0 + .22, 2.2), pl), ("wb", (wx0, y0, -.9), (wx1, y0 + .22, wz0), pl), ("wt", (wx0, y0, wz1), (wx1, y0 + .22, 2.2), pl), ("left", (-2.0, -3, -.9), (-1.8, y0, 2.2), dk), ("right", (2.0, -3, -.9), (2.2, y0, 2.2), dk), ("ceil", (-3, -3, 2.2), (3, y0 + .3, 2.3), dk), ("floor", (-3, -3, -.95), (3, y0 + .3, -.85), dk), ("front", (-3, -3.2, -.9), (3, -3, 2.2), dk)): box(n, a, b, m, 0)
    fr = Mat("frame", color=(.030, .018, .011), rough=.42)
    for x in (wx0, wx1): box("jamb", (x - .035, y0 - .03, wz0 - .03), (x + .035, y0 + .12, wz1), fr)
    box("sill", (wx0 - .08, y0 - .13, wz0 - .05), (wx1 + .08, y0 + .1, wz0), fr)
    for i in range(1, 3): x = lerp(wx0, wx1, i / 3); box("mull", (x - .010, y0 + .05, wz0), (x + .010, y0 + .08, wz1), fr, .002)
    for i in range(1, 7): z = lerp(wz0, wz1, i / 7); box("bar", (wx0, y0 + .05, z - .009), (wx1, y0 + .08, z + .009), fr, .002)
    # outside: a night of three blues, a moon, roofs
    sky = Mat("sky", color=(0, 0, 0), rough=1); o = sky.node("SeparateXYZ"); sky.link(sky.coord("Object"), o.inputs[0]); cl = sky.noise(.32, 6, .6, sky.coord("Object", (1, 1, 2.2)), .8); c = sky.ramp(sky.range(o.outputs[2], -1., 7., 0, 1), [(0, (.050, .105, .23)), (.4, (.026, .062, .165)), (1, (.012, .030, .095))]); c = sky.mix(sky.range(cl, .48, .72, 0, .8), c, (.115, .185, .33)); sky.set(emit=c, emit_power=.95); mesh("sky", [(-14, 14, -3), (8, 14, -3), (8, 14, 12), (-14, 14, 12)], [(0, 1, 2, 3)], sky).visible_shadow = False
    mo = lathe("moon", [(0, 0), (.28, 0)], 64, Mat("moon", color=(0, 0, 0), emit=(.86, .93, 1.), emit_power=5.), None, (-4.45, 13.6, 7.4)); mo.rotation_euler = (math.pi / 2, 0, 0); mo.visible_shadow = False
    rf = Mat("roof", color=(.008, .011, .02), rough=.8); wn = Mat("lit", color=(0, 0, 0), emit=(1., .50, .16), emit_power=2.2); rng = random.Random(7)
    for i in range(9):
        x = -7.6 + i * .95 + rng.uniform(-.2, .2); h = rng.uniform(-.35, .55); w_ = rng.uniform(.5, .8); yy = 11.5 + rng.uniform(-1, 1); mesh("house", [(x - w_, yy, -3), (x + w_, yy, -3), (x + w_, yy, h), (x, yy, h + .75), (x - w_, yy, h)], [(0, 1, 2, 3, 4)], rf).visible_shadow = False; box("chim", (x + .25, yy - .02, h), (x + .45, yy, h + .95), rf, 0).visible_shadow = False
        if i % 3 == 1: box("litw", (x + .16, yy - .05, h - .26), (x + .36, yy - .04, h + .06), wn, 0)
    if v.on("moon"):
        lamp("moonlight", (-3, 9, 5), .010, 2.4, MOON, "SUN", to=(-3 + .30, 9 - 2.25, 5 - 1.02)); area("skylight", (-.815, y0 + .10, .9), (-.3, 0, .1), (.6, 1.7), 4., (.36, .52, 1.)).data.volume_factor = .15
    # shelves on the right and what stands on them
    for z in (-.10, .36, .80, 1.24): box("shelf", (.18, y0 - .30, z - .025), (1.8, y0, z), dk, .003)
    for x in (.18, 1.8): box("post", (x - .03, y0 - .32, -.9), (x + .03, y0, 2.2), dk, .004)
    def put(n, x, y, z, s=1., turn=0., tint=None):
        r, obs = library(n, (x, y, z), turn, s)
        for o in obs:
            if o.type == "MESH" and o.name.startswith("wdg"): bpy.data.objects.remove(o)
        return r, obs
    if v.on("detail"):
        put("mantel_clock_01", .80, y0 - .17, .36, 1.05, -.22); put("brass_goblets", 1.22, y0 - .16, .36, .8, .4); put("brass_pot_01", .46, y0 - .16, .36, .75); put("vintage_grandfather_clock_01", -.16, y0 - .28, -.86, .86, .1); put("brass_vase_02", 1.30, y0 - .15, .80, .62, 2.4); put("ceramic_vase_01", .33, y0 - .15, .80, .55); put("wicker_basket_01", 1.05, y0 - .16, 1.24, 1.)
        rng = random.Random(12); 
        for x0, x1, z in ((.30, .92, 1.24), (.62, 1.10, .80)  ):
            x = x0
            while x < x1:
                t, h, d = rng.uniform(.022, .050), rng.uniform(.17, .27), .15; c = rng.choice(((.10, .025, .015), (.07, .035, .015), (.035, .045, .03), (.12, .07, .03), (.05, .02, .018))); b = box("book", (x, y0 - .06 - d, z), (x + t, y0 - .06, z + h), Mat("bk", color=c, rough=.55), .006); 
                for q in (.2, .8): box("band", (x - .0008, y0 - .0615 - d, z + h * q), (x + t + .0008, y0 - .05 - d, z + h * q + .006), Mat("gilt", color=(.7, .45, .16), metallic=1, rough=.35), 0)
                x += t + .002
        # by the clock: spare wheels, an oil cup, shavings, her drawing under a glass
        tools(v)
def helpers(v, frames, her):
    "light the pictures of this kind always have: brass throwing the candle back under her face, embers somewhere on the right, and the balance's glint"
    y0 = 2.0
    if v.light != "today":                                # lamps set by hand, not thrown light: every variant that has soft lamps keeps them
        area("brass-back", (C[0] + .05, C[1] - .01, .125), (.03, -.27, .25), (.13, .09), .48, (1., .60, .28), "ELLIPSE").light_linking.receiver_collection = her; area("embers", (1.7, .3, .1), (.8, 1.9, .55), (.5, .3), 9., (1., .42, .14)); lamp("shelf-lamp", (.95, y0 - .62, .74), .02, .55, (1., .50, .18), "SPOT", angle=1.0, blend=1., to=(.82, y0 - .1, .44))
    if v.on("moon"): area("moon-rim", (-.62, .62, .86), (-.02, -.12, .33), (.35, .35), 7., MOON).light_linking.receiver_collection = her
    h = lamp("hand-edge", (.10, -.86, .30), .02, 1.5, (1., .60, .28), "SPOT", angle=.30, blend=1., to=(-.17, -.47, .205)); h.light_linking.receiver_collection = her      # the candle on the fingers that hold the tool
    if not v.on("glint"): return
    l = lamp("glint", (C[0] + .02, C[1], .121), .0015, 1., (1., .60, .24), "SPOT", angle=math.radians(17), blend=.7, to=(0, 0, 1)); l.scale = (.30, 1., 1.); T = act_.TICK      # a rim's glint is a thin crescent
    def g(f):
        u = max(0., f - T) / FPS_; ph = 2 * math.pi * u / act_.PERIOD; x = math.sin(ph); on = smooth(2, 9, f - T) * (.35 + .65 * abs(math.cos(ph)) ** 1.5); hold = 1 - .45 * smooth(150, 200, f); to = A([.055 - .085 * x, -.28, .245 + .030 * math.cos(ph * .5 + .6)]); return dict(quat=look(tuple(l.location), to), energy=GL * on * hold)
    animate(l, g, frames, .5)
GL = 2.4
def tools(v):
    st = Mat("t-steel", color=(.45, .44, .43), metallic=1, rough=.32); wd = Mat("t-wood", color=(.16, .062, .024), rough=.38, coat=.4, coat_rough=.2); br = brass("t-brass", v); 
    for i, (x, y, a, ln) in enumerate(((.075, -.70, .35, .085), (.115, -.735, .22, .07))):
        e = empty("file", (x, y, .007)); e.rotation_euler = (0, math.pi / 2, a); lathe("handle", fillet([(0, 0), (.005, .001), (.0072, .012), (.0055, .03), (.0068, .05), (.0045, .058), (0, .058)], .002), 40, wd, e); lathe("ferrule", [(.0046, .055), (.0052, .055), (.0048, .066), (0, .066)], 32, br, e); lathe("blade", [(0, .06), (.0022, .06), (.0019, .06 + ln * .8), (.0003, .06 + ln), (0, .06 + ln)], 24, st, e)
    for i, (x, y, r, n) in enumerate(((.165, -.665, .019, 48), (.128, -.655, .012, 36))): o = plate(f"spare{i}", [mv.gear(n, r * 1000, .5, .6), circle(1.2, 24)] + mv.crossing(5, 3., r * 1000 - 2.4, 1.1, .8), 0, 1.1, .08, br); o.scale = (.001,) * 3; o.location = (x, y, .001 + .0012 * i)
    lathe("oil", fillet([(0, 0), (.017, 0), (.019, .004), (.019, .013), (.021, .015), (.0195, .016), (.0165, .014), (.0165, .006), (0, .006)], .001), 64, br, None, (.345, -.40, 0))
    put = lambda n, *a, **k: library(n, *a, **k); put("round_spectacles", (.40, -.52, .023), 2.6, .8); put("seadogs_compass", (-.40, -.33, .0), .6, 1.)

def haze(v, frames):
    "the shaft: thin smoke that only fills the room behind her, lit by the moon through the panes"
    if not v.on("haze"): return
    if v.light == "path":
        m = Mat("smoke"); n = m.node("VolumePrincipled"); n.inputs["Color"].default_value = (.9, .93, 1, 1); n.inputs["Anisotropy"].default_value = .35; no = m.noise(2.2, 4, .55, m.coord("Object", (1, 1, .6)), .6); m.link(m.range(no, .3, .75, HAZE * .5, HAZE * 1.6), n.inputs["Density"]); m.link(n.outputs[0], m.out.inputs["Volume"]); m.nt.nodes.remove(m.b); b = box("smoke", (-1.75, .30, -.6), (1.2, 1.99, 2.15), m, 0);
    else:
        d = Vector((.30, -2.25, -1.02)).normalized()
        for i in range(3):
            m = Mat("beam"); u = m.node("SeparateXYZ"); m.link(m.coord("UV"), u.inputs[0]); x, y = u.outputs[0], u.outputs[1]; e = m.node("Emission"); e.inputs[0].default_value = (*MOON, 1); m.link(m.math("MULTIPLY", m.math("MULTIPLY", m.math("POWER", m.math("SINE", m.math("MULTIPLY", x, math.pi)), 1.6), m.math("POWER", m.math("SUBTRACT", 1., y), 1.3)), .050), e.inputs[1]); t = m.node("BsdfTransparent"); ad = m.node("AddShader"); m.link(e.outputs[0], ad.inputs[0]); m.link(t.outputs[0], ad.inputs[1]); m.link(ad.outputs[0], m.out.inputs[0])
            w0, w1 = -1.13 + .21 * i, -.92 + .21 * i; P = A([[A([x_, 1.99, .9]) + A(d) * q * 2.4 for x_ in np.linspace(w0 - .04 * q, w1 + .04 * q, 9)] for q in np.linspace(0, 1, 9)]); up = .55
            P[..., 2] += up * 0; o = grid_mesh("beam", P, m, uv=A([[(a, b) for a in np.linspace(0, 1, 9)] for b in np.linspace(0, 1, 9)])); [setattr(o, k, False) for k in ("visible_diffuse", "visible_glossy", "visible_shadow")]
HAZE = .10
def motes(v, frames):
    if not v.on("haze"): return
    m = Mat("mote", color=(.8, .75, .7), rough=.9); rng = random.Random(21); me = lathe("mote", [(0, -1), (.8, -.5), (1, 0), (.8, .5), (0, 1)], 7, m, smooth_angle=180); me.hide_render = True
    for i in range(150):
        sh = i < 80; p = A([rng.uniform(-.9, .1), rng.uniform(.0, 1.6), rng.uniform(-.0, .9)]) if sh else A([rng.uniform(-.45, .5), rng.uniform(-.75, -.1), rng.uniform(.04, .46)]); o = copy(me); o.hide_render = False; r = rng.uniform(.0004, .0011) * (1 if sh else .55); o.scale = (r, r * rng.uniform(.5, 1), r); s = i * 7 + 500; vz = rng.uniform(-.006, .008)
        animate(o, lambda f, p=p, s=s, vz=vz: dict(loc=tuple(p + A([.035 * noise1(f / 24 * .22, s), .03 * noise1(f / 24 * .2, s + 1), .03 * noise1(f / 24 * .25, s + 2) + vz * f / 24]))), frames, 4.)
