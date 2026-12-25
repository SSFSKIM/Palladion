"Rain's surfaces for a candle: skin with light in it, freckles, wet brown eyes, brows and lashes of hairs"
from kit import *
import shot2_rain
def attr(o, name, w):
    a = o.data.attributes.get(name) or o.data.attributes.new(name, "FLOAT", "POINT"); a.data.foreach_set("value", A(w, np.float32))
def coords(o): c = np.empty(len(o.data.vertices) * 3, np.float32); o.data.vertices.foreach_get("co", c); return c.reshape(-1, 3)
def bell(P, c, r, s=(1, 1, 1)): d = np.linalg.norm((P - A(c)) * A(s), axis=1) / r; return np.exp(-d * d)
def paint(R):
    "masks on the resting head: blush, freckles, where it shines"
    for n in ("head", "body"):
        o = R.g[n]; P = coords(o)
        if n == "body": z = np.zeros(len(P)); [attr(o, k, z) for k in ("blush", "freckle", "oil", "lips")]; continue
        m = P.copy(); m[:, 0] = np.abs(m[:, 0]); nose = bell(P, (0, -.165, 1.435), .017); cheek = bell(m, (.056, -.13, 1.428), .026); ear = np.clip((m[:, 0] - .100) / .012, 0, 1) * (P[:, 1] > -.05)
        attr(o, "blush", np.clip(nose * .75 + cheek * .8 + ear * .9 + .5 * bell(P, (0, -.14, 1.35), .02), 0, 1)); attr(o, "freckle", np.clip(bell(m, (.040, -.145, 1.442), .032) * 1.2 + nose * .6 + bell(P, (0, -.16, 1.455), .02) * .6, 0, 1))
        attr(o, "oil", np.clip(nose * 1.1 + .5 * cheek + .6 * bell(P, (0, -.15, 1.55), .05) + .5 * bell(P, (0, -.14, 1.36), .02), 0, 1)); attr(o, "lips", bell(P, (0, -.155, 1.389), .022, (1, 1, 1.7)))
def skin(R, v):
    m = bpy.data.materials["MAT-rain.body"]; nt = m.node_tree; b = nt.nodes["Principled BSDF"]; q = Mat.__new__(Mat); q.m, q.nt, q.b, q.out = m, nt, b, nt.nodes["Material Output"]
    col = nt.nodes["Image Texture.002"].outputs[0]; at = lambda n: q.node("Attribute", attribute_name=n).outputs["Fac"]; uv = q.node("UVMap", uv_map="UVMap").outputs[0]
    def sc(k): n = q.node("VectorMath", operation="SCALE"); q.link(uv, n.inputs[0]); n.inputs["Scale"].default_value = k; return n.outputs[0]
    c = q.mix(1., col, (.80, .66, .60), "MULTIPLY"); c = q.mix(1., c, q.ramp(q.noise(9., 5, .6, sc(1.)), [(.3, (.86, .82, .80)), (.7, (1.1, 1.08, 1.05))]), "MULTIPLY")
    c = q.mix(q.math("MULTIPLY", at("blush"), .42), c, (.46, .115, .065)); c = q.mix(q.math("MULTIPLY", at("lips"), .0), c, (.4, .1, .08))
    if v.on("skin"):
        vor = q.node("TexVoronoi", feature="F1"); q.link(sc(1.), vor.inputs["Vector"]); vor.inputs["Scale"].default_value = 150.; vor.inputs["Randomness"].default_value = 1.
        big = q.math("MULTIPLY", q.range(q.node("SeparateColor", i_0=vor.outputs["Color"]).outputs[0], .35, 1., 0., .36), 1.); f = q.math("MULTIPLY", q.range(vor.outputs["Distance"], .0, 1., 1., 0.), 1.); dot = q.math("LESS_THAN", vor.outputs["Distance"], big)
        soft = q.node("MapRange"); soft.interpolation_type = "SMOOTHSTEP"; q.link(q.math("SUBTRACT", big, vor.outputs["Distance"]), soft.inputs[0]); soft.inputs[1].default_value = -.05; soft.inputs[2].default_value = .22
        c = q.mix(q.math("MULTIPLY", q.math("MULTIPLY", soft.outputs[0], at("freckle")), .75), c, (.115, .038, .016))
    q.set(color=c); ro = q.math("ADD", q.math("MULTIPLY", nt.nodes["Image Texture.003"].outputs[0], .55), .20); ro = q.math("SUBTRACT", ro, q.math("MULTIPLY", at("oil"), .10)); 
    if v.on("skin"):
        por = q.voronoi(420., sc(1.), "SMOOTH_F1"); fine = q.noise(140., 4, .6, sc(1.)); ro = q.math("ADD", ro, q.range(fine, .3, .7, -.05, .06)); bn = q.node("Bump"); bn.inputs["Strength"].default_value = .16; bn.inputs["Distance"].default_value = .0006; q.link(q.math("ADD", por, q.math("MULTIPLY", fine, .8)), bn.inputs["Height"]); q.set(normal=bn.outputs[0])
    q.set(rough=ro); b.subsurface_method = "RANDOM_WALK"
    for n in ("Subsurface Weight", "Subsurface Scale"):
        for l in list(b.inputs[n].links): nt.links.remove(l)
    q.set(sss=1., sss_radius=(1., .37, .19), sss_scale=.0055, spec=.5, ior=1.42, coat=.10, coat_rough=.28)
    return m
def eyes(R, v):
    m = Mat("eye", rough=.18, sss=.25, sss_radius=(.6, .25, .15), sss_scale=.004); im = m.node("TexImage"); im.image = bpy.data.images["TEX-rain_eyes.png.000"]; m.link(m.node("UVMap", uv_map="UVMap").outputs[0], im.inputs[0]); s = m.node("SeparateColor"); m.link(im.outputs[0], s.inputs[0]); r, g, b = s.outputs
    iris = m.math("SUBTRACT", 1., m.range(m.math("SUBTRACT", r, m.math("SUBTRACT", b, r)), .55, .95, 0., 1.)); val = m.math("MAXIMUM", g, b); brown = m.ramp(val, [(0., (.002, .001, .001)), (.10, (.012, .005, .003)), (.35, (.085, .028, .008)), (.65, (.24, .095, .022)), (1., (.52, .27, .075))])
    P = coords(R.g["eyes"]); side = np.abs(P[:, 0]) - .047; attr(R.g["eyes"], "corner", np.clip(np.hypot(side, P[:, 2] - 1.474) / .034, 0, 1) ** 2.5)
    white = m.mix(m.node("Attribute", attribute_name="corner").outputs["Fac"], (.64, .60, .56), (.40, .19, .15)); m.set(color=m.mix(iris, white, brown)); R.g["eyes"].data.materials[0] = m.m
    c = R.g["eye_cornea"]
    if v.on("eyes") and not v.on("refraction"):                # a clear shell that mirrors but does not bend
        k = Mat("cornea"); t = k.node("BsdfTransparent"); gl = k.node("BsdfGlossy", i_Roughness=0.); fr_ = k.node("Fresnel"); lp = k.node("LightPath"); mx = k.node("MixShader"); k.link(k.math("MULTIPLY", fr_.outputs[0], lp.outputs["Is Camera Ray"]), mx.inputs[0]); k.link(t.outputs[0], mx.inputs[1]); k.link(gl.outputs[0], mx.inputs[2]); k.link(mx.outputs[0], k.out.inputs[0]); c.data.materials[0] = k.m
    elif v.on("eyes"):
        k = Mat("cornea", color=(1, 1, 1), trans=1., rough=0., ior=1.376); t = k.node("BsdfTransparent"); lp = k.node("LightPath"); mx = k.node("MixShader"); k.link(k.math("MAXIMUM", lp.outputs["Is Shadow Ray"], lp.outputs["Is Diffuse Ray"]), mx.inputs[0]); k.link(k.b.outputs[0], mx.inputs[1]); k.link(t.outputs[0], mx.inputs[2]); k.link(mx.outputs[0], k.out.inputs[0]); c.data.materials[0] = k.m
    else: c.hide_render = True; m.set(rough=.5, spec=.2)
def brows(R, v):
    d = Mat("lash", color=(.012, .007, .005), rough=.45); R.g["eyelashes"].data.materials[0] = d.m; o = R.g["eyebrows"]; b = Mat("brow", color=(.020, .010, .006), rough=.6); o.data.materials[0] = b.m
    for n, c in (("gums", (.35, .08, .07)), ("teeth", (.74, .66, .54)), ("tongue", (.42, .10, .09))): x = Mat(n, color=c, rough=.28, sss=.6, sss_radius=(1, .4, .3), sss_scale=.004); [setattr(s, "material", x.m) for g in ("gums_lower", "gums_upper", "tongue") for s in R.g[g].material_slots if s.material and n in s.material.name]
def brow_hairs(R, v, m):
    """hairs that ride the brow: grown on the resting brow, bound to it by its picture coordinates (Blender's Deform Curves on
    Surface), so that every move of the rig's brow carries them"""
    import shot2_hair as hair_
    o = R.g["eyebrows"]; mi = next(x for x in o.modifiers if x.type == "MIRROR"); bpy.context.view_layer.update(); bpy.context.view_layer.objects.active = o; bpy.ops.object.modifier_apply(modifier=mi.name); me = o.data; P = coords(o); uv = me.uv_layers["UVMap"].data
    for f in me.polygons:
        if f.center.x < 0:
            for l in f.loop_indices: uv[l].uv.x += 1.
    me.calc_loop_triangles(); T = [t for t in me.loop_triangles]; uv = me.uv_layers["UVMap"].data; tri = A([[P[i] for i in t.vertices] for t in T]); tuv = A([[uv[l].uv[:] for l in t.loops] for t in T]); nr = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]); ar = np.linalg.norm(nr, axis=1) / 2; nr /= 2 * ar[:, None] + 1e-12
    mid = tri.mean(1); out = (nr[:, 1] < .25) & (mid[:, 0] > 0); ar = ar * out; rng = np.random.default_rng(2); n = 1500; k = 9; pick = rng.choice(len(T), n, p=ar / ar.sum()); w = rng.dirichlet((1, 1, 1), n); root = (tri[pick] * w[..., None]).sum(1); ruv = (tuv[pick] * w[..., None]).sum(1); N_ = nr[pick]
    P = P[P[:, 0] > 0]; x = (root[:, 0] - P[:, 0].min()) / np.ptp(P[:, 0]); mz = np.interp(root[:, 0], np.sort(P[:, 0]), P[np.argsort(P[:, 0]), 2]); below = np.clip((mz - root[:, 2]) / .006, -1, 1); d = np.stack([.35 + 1.1 * x, .25 + 0 * x, .95 * (1 - x) + .28 * below - .35 * x], 1); d += rng.normal(0, .13, d.shape); d /= np.linalg.norm(d, axis=1)[:, None]; d -= N_ * (d * N_).sum(1)[:, None] * .9; t = np.linspace(0, 1, k); L_ = rng.uniform(.006, .0125, n) * (1 - .35 * x)
    C_ = root[:, None] + d[:, None] * (t[None] * L_[:, None])[..., None] + N_[:, None] * (.0011 * np.sin(math.pi * t ** .8))[None, :, None] + np.stack([.5 * t ** 2, .3 * t ** 2, -.9 * t ** 2], -1)[None] * (L_ * .30)[:, None, None]
    H = hair_.hair_mat(v, "brow-hair", .93, .35, .34); g = bpy.data.node_groups.new("ride", "GeometryNodeTree"); g.interface.new_socket("Geometry", in_out="INPUT", socket_type="NodeSocketGeometry"); g.interface.new_socket("Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry"); a, b, c = g.nodes.new("NodeGroupInput"), g.nodes.new("NodeGroupOutput"), g.nodes.new("GeometryNodeDeformCurvesOnSurface"); g.links.new(a.outputs[0], c.inputs[0]); g.links.new(c.outputs[0], b.inputs[0]); o.add_rest_position_attribute = True
    for sd in (0, 1):
        Q, U = C_.copy(), ruv.copy()
        if sd: Q[..., 0] *= -1; U[:, 0] += 1.
        h = hair_.hair_object(f"brow{sd}", Q, .000075, .00002, H, None, 1.4); h.parent = o.parent; h.data.surface = o; h.data.surface_uv_map = "UVMap"; at = h.data.attributes.get("surface_uv_coordinate") or h.data.attributes.new("surface_uv_coordinate", "FLOAT2", "CURVE"); at.data.foreach_set("vector", U.astype(np.float32).ravel()); md = h.modifiers.new("ride", "NODES"); md.node_group = g
    o.hide_render = True
def dress(R, v):
    R.g["gums_lower"].hide_render = True               # her lower teeth would show in every parted breath; no small mouth shows them
    paint(R); skin(R, v); eyes(R, v); brows(R, v)
    if v.on("hair"): brow_hairs(R, v, None)
    sc = bpy.data.materials["MAT-rain.scarf"]; b = sc.node_tree.nodes["Principled BSDF"]; nt = sc.node_tree; l = b.inputs["Base Color"].links[0].from_socket; mx = nt.nodes.new("ShaderNodeMix"); mx.data_type = "RGBA"; mx.blend_type = "MULTIPLY"; mx.inputs[0].default_value = 1; nt.links.new(l, mx.inputs[6]); mx.inputs[7].default_value = (.38, .24, .42, 1) ; nt.links.new(mx.outputs[2], b.inputs["Base Color"]); b.inputs["Sheen Weight"].default_value = .3
