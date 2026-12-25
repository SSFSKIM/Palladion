"""Models of the shots as .glb with their pictures inside, for whoever tries the engine with them. Runs in Blender; draws nothing but the baked pictures.
    blender -b --factory-startup --disable-autoexec -noaudio -t 16 -P src/shot1_engine_glb.py -- <out> ship | candle | plants
Every group is joined, given a second set of coordinates and its materials baked onto it (colour, roughness, normals); each keeps its own metalness. 1 unit = 1 m."""
import sys, os, time, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np, bpy, kit
from mathutils import Matrix, Vector
out, what = sys.argv[sys.argv.index("--") + 1:][:2]; os.makedirs(out, exist_ok=True); T0 = time.time(); F = np.float32; log = lambda *a: print("GLB", round(time.time() - T0), *a, flush=True)
kit.ASSETS = os.environ.get("ASSETS_AT", kit.ASSETS)
def principled(m): return next((n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None) if m and m.node_tree else None
def fresh(o, dg, M):
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg); me.transform(M @ o.matrix_world); q = bpy.data.objects.new(o.name + "~", me); bpy.context.scene.collection.objects.link(q)
    if (M @ o.matrix_world).determinant() < 0: me.flip_normals()
    if me.uv_layers: (me.uv_layers.get("UVMap") or me.uv_layers.active or me.uv_layers[0]).active_render = True; k = next(l for l in me.uv_layers if l.active_render); k.name = "UVMap"
    else: me.uv_layers.new(name="UVMap")
    for l in [l.name for l in me.uv_layers if l.name != "UVMap"]: me.uv_layers.remove(me.uv_layers[l])
    return q
def pick(obs):
    bpy.ops.object.select_all(action="DESELECT")
    for o in obs: o.select_set(True)
    bpy.context.view_layer.objects.active = obs[0]
def group(name, obs, size, M=Matrix(), torn=False):
    "obs joined into one object `name` with baked pictures of `size`"
    dg = bpy.context.evaluated_depsgraph_get(); Q = [fresh(o, dg, M) for o in obs if o.type in ("MESH", "CURVE")]; Q = [q for q in Q if len(q.data.polygons)]; pick(Q); bpy.ops.object.join() if len(Q) > 1 else None; o = bpy.context.view_layer.objects.active; o.name = o.data.name = name
    if torn and o.data.attributes.get("torn"):
        import bmesh; at = o.data.attributes["torn"]; b = np.empty(len(at.data), F); at.data.foreach_get("value", b); bm = bmesh.new(); bm.from_mesh(o.data); bm.verts.ensure_lookup_table(); bmesh.ops.delete(bm, geom=[f for f in bm.faces if max(b[v.index] for v in f.verts) > .5], context="FACES"); bm.to_mesh(o.data); bm.free()
    mats = [s.material for s in o.material_slots]; log(name, len(obs), "objects", sum(len(p.vertices) - 2 for p in o.data.polygons), "triangles", len(mats), "materials")
    uv = o.data.uv_layers.new(name="atlas"); o.data.uv_layers.active = uv; bpy.ops.object.mode_set(mode="EDIT"); bpy.ops.mesh.select_all(action="SELECT"); bpy.ops.uv.smart_project(angle_limit=math.radians(66), island_margin=2 / size, scale_to_bounds=False); bpy.ops.object.mode_set(mode="OBJECT"); log("unwrapped")
    o.data.uv_layers["UVMap"].active_render = True; s = bpy.context.scene; s.render.engine = "CYCLES"; s.cycles.device = "CPU"; s.cycles.samples = 4; s.render.bake.margin = 6; metal = []; glow = []
    for m in mats:
        b = principled(m); metal.append(0. if b is None or b.inputs["Metallic"].links else b.inputs["Metallic"].default_value); glow.append((0., 0., 0.) if b is None or b.inputs["Emission Color"].links else tuple(x * b.inputs["Emission Strength"].default_value for x in b.inputs["Emission Color"].default_value[:3]))
        if b is not None:
            for n, x in (("Metallic", 0.), ("Subsurface Weight", 0.), ("Transmission Weight", 0.), ("Coat Weight", 0.)):
                for l in list(b.inputs[n].links): m.node_tree.links.remove(l)
                b.inputs[n].default_value = x
    ims = {}
    for kind in ("DIFFUSE", "ROUGHNESS", "NORMAL"):
        im = ims[kind] = bpy.data.images.new(f"{name}-{kind.lower()}", size, size, float_buffer=False); im.colorspace_settings.name = "sRGB" if kind == "DIFFUSE" else "Non-Color"
        for m in mats:
            if m is None: continue
            n = m.node_tree.nodes.get("BAKE") or m.node_tree.nodes.new("ShaderNodeTexImage"); n.name = "BAKE"; n.image = im; m.node_tree.nodes.active = n
            for x in m.node_tree.nodes: x.select = x == n
        pick([o]); o.data.uv_layers.active = o.data.uv_layers["atlas"]; bpy.ops.object.bake(type=kind, uv_layer="atlas", use_clear=True, **({"pass_filter": {"COLOR"}} if kind == "DIFFUSE" else {})); im.pack(); log("baked", kind)
    for i, m in enumerate(mats):                                                 # plain materials of the pictures
        q = bpy.data.materials.new(f"{name}-{m.name if m else i}"); q.use_nodes = True; nt = q.node_tree; b = principled(q); t = lambda k: (lambda n: (setattr(n, "image", ims[k]), n)[1])(nt.nodes.new("ShaderNodeTexImage")); nt.links.new(t("DIFFUSE").outputs[0], b.inputs["Base Color"]); nm = nt.nodes.new("ShaderNodeNormalMap"); nt.links.new(t("NORMAL").outputs[0], nm.inputs["Color"]); nt.links.new(nm.outputs[0], b.inputs["Normal"]); sp = nt.nodes.new("ShaderNodeSeparateColor"); nt.links.new(t("ROUGHNESS").outputs[0], sp.inputs[0]); nt.links.new(sp.outputs[1], b.inputs["Roughness"]); b.inputs["Metallic"].default_value = metal[i]
        if max(glow[i]) > 0: g = max(glow[i]); b.inputs["Emission Color"].default_value = (*(x / g for x in glow[i]), 1); b.inputs["Emission Strength"].default_value = g
        o.material_slots[i].material = q
    o.data.uv_layers.remove(o.data.uv_layers["UVMap"])
    for a in [a.name for a in o.data.attributes if not a.is_internal and not a.is_required and a.domain == "POINT"]: o.data.attributes.remove(o.data.attributes[a]) if a in o.data.attributes and a not in ("position",) else None
    return o
def save(file, obs, moves=False):
    pick(obs); bpy.ops.export_scene.gltf(filepath=os.path.join(out, file), use_selection=True, export_apply=False, export_animations=moves, export_image_format="JPEG", export_image_quality=88, export_yup=True, export_attributes=False, export_frame_range=True, export_force_sampling=True, export_animation_mode="SCENE" if moves else "ACTIONS", export_anim_scene_split_object=False); log("SAVED", file, os.path.getsize(os.path.join(out, file)) // 1000, "kB", sum(sum(len(p.vertices) - 2 for p in o.data.polygons) for o in obs), "triangles")
def flat(name, m):
    "a plain material of the same colour, roughness and metalness"
    import to_palladion as TP; j = TP.material(m); q = bpy.data.materials.new(name); q.use_nodes = True; b = principled(q); b.inputs["Base Color"].default_value = (*j["color"][:3], 1); b.inputs["Roughness"].default_value = j["roughness"]; b.inputs["Metallic"].default_value = j["metalness"]; return q

if what == "ship":
    import shot1 as S1; v = kit.Variant("target", {}); kit.reset(S1.N, S1.FPS); f = 176; sh = S1.Shot(v, [f]); ship = S1.SH.Ship(v, [f], sh.ride, wind=(23., 11., 0.), lantern=1.7); s = bpy.context.scene; s.frame_set(f); ship.at_frame(f); bpy.context.view_layer.update(); hull = ship.hull
    def under(o):
        while o: 
            if o == ship.root: return True
            o = o.parent
        return False
    obs = [o for o in s.objects if o.type in ("MESH", "CURVE") and under(o) and not o.hide_render]; log([o.name for o in obs]); M = hull.matrix_world.inverted(); wood = [o for o in obs if o in ship.obs.values() or "hull" in o.name]; rest = [o for o in obs if o not in wood]
    save("ship-of-the-storm.glb", [group("ship", wood, 4096, M), group("sails-and-ropes", rest, 2048, M, torn=True)])
elif what == "candle":
    import shot2 as S2; v = kit.Variant("target", {}); kit.reset(S2.N, S2.FPS); S2.build(v, list(range(0, 217))); s = bpy.context.scene; s.frame_set(126); bpy.context.view_layer.update(); P = lambda o: np.array([o.matrix_world @ Vector(c) for c in o.bound_box])
    obs = [o for o in s.objects if o.type in ("MESH", "CURVE") and not o.hide_render and not o.name.startswith(("GEO", "mote", "smoke", "sky", "shirt", "cuff", "apron", "strap", "buckle", "blade", "flame"))]
    def within(o, lo, hi): p = P(o); return (p.min(0) > np.array(lo)).all() and (p.max(0) < np.array(hi)).all()
    clock = [o for o in obs if within(o, (-.38, -.72, -.02), (.12, -.31, .44))]; stick = [o for o in obs if within(o, (.19, -.62, -.01), (.33, -.47, .20)) and o not in clock]; log("CLOCK", len(clock), "STICK", [o.name for o in stick])
    A0 = {o.name: np.array(o.matrix_world) for o in clock}; s.frame_set(133); moving = [o for o in clock if np.abs(np.array(o.matrix_world) - A0[o.name]).max() > 1e-6]; s.frame_set(126); log("MOVING", [o.name for o in moving]); M = Matrix.Translation((.089, .513, 0)); keys = {o.name: [] for o in moving}
    for f in range(217): s.frame_set(f); [keys[o.name].append((M @ o.matrix_world).decompose()) for o in moving]
    s.frame_set(126); parts = [group("clock", [o for o in clock if o not in moving], 4096, M), group("candle", stick, 2048, M)]; dg = bpy.context.evaluated_depsgraph_get(); known = {}
    for o in moving:
        me = bpy.data.meshes.new_from_object(o.evaluated_get(dg)); q = bpy.data.objects.new("turning-" + o.name, me); s.collection.objects.link(q); q.rotation_mode = "QUATERNION"; last = None
        for i, m in enumerate(list(me.materials)):
            if m is None: continue
            known.setdefault(m.name, flat("plain-" + m.name, m)); me.materials[i] = known[m.name]
        for f, (l, r, c) in enumerate(keys[o.name]):
            if last is not None and r.dot(last) < 0: r = -r
            last = r; q.location, q.rotation_quaternion, q.scale = l, r, c; q.keyframe_insert("location", frame=f); q.keyframe_insert("rotation_quaternion", frame=f); q.keyframe_insert("scale", frame=f) if f == 0 else None
        parts.append(q)
    fl = bpy.data.objects.get("flame")
    if fl:
        import bmesh; pr = [(0, 0), (.0022, .0010), (.0040, .0045), (.0050, .0095), (.0049, .0150), (.0040, .0215), (.0027, .0285), (.0013, .0350), (0, .0410)]; bm = bmesh.new(); rows = [[bm.verts.new((r * math.cos(a), r * math.sin(a), z)) for a in np.linspace(0, 2 * math.pi, 20, endpoint=False)] for r, z in pr[1:-1]]; lo, hi = bm.verts.new((0, 0, 0)), bm.verts.new((0, 0, .041))
        for a, b in zip(rows, rows[1:]): [bm.faces.new((a[i], a[(i + 1) % 20], b[(i + 1) % 20], b[i])) for i in range(20)]
        [bm.faces.new((lo, rows[0][(i + 1) % 20], rows[0][i])) for i in range(20)]; [bm.faces.new((rows[-1][i], rows[-1][(i + 1) % 20], hi)) for i in range(20)]; me = bpy.data.meshes.new("flame"); bm.to_mesh(me); bm.free(); me.polygons.foreach_set("use_smooth", [True] * len(me.polygons)); m = bpy.data.materials.new("flame"); m.use_nodes = True; b = principled(m); b.inputs["Base Color"].default_value = (0, 0, 0, 1); b.inputs["Emission Color"].default_value = (1, .55, .18, 1); b.inputs["Emission Strength"].default_value = 30; me.materials.append(m); q = bpy.data.objects.new("flame-of-the-candle", me); q.matrix_world = M @ fl.matrix_world; s.collection.objects.link(q); parts.append(q)
    s.frame_start, s.frame_end = 0, 216; save("clock-and-candle.glb", parts, moves=True)
else:
    import shot5 as S5, shot5_world as WD, shot5_photo as PH; v = kit.Variant("photo", dict(photo=True, off=["twos", "haze"])); kit.reset(1, 24); WD_M = PH.materials(v); parts = []
    for i, H in enumerate((9.5, 12.5, 11., 14.)):
        me = WD.palm_mesh(f"palm{i}", (WD_M["frond"], WD_M["trunk"] if "trunk" in WD_M else WD_M["bark"]), seed=i, H=H, teeth=6 if i != 1 else 5, L=(4.4, 4.9, 5.2, 4.7)[i]); o = bpy.data.objects.new(f"p{i}", me); bpy.context.scene.collection.objects.link(o); q = group(f"palm-{i + 1}", [o], 1024); bpy.data.objects.remove(o); q.location = (i * 11., 0, 0); parts.append(q)
    for i in range(4):
        me = WD.bush_mesh(f"bush{i}", WD_M["bush"], i, 4, 1500); o = bpy.data.objects.new(f"b{i}", me); o.scale = (2.8,) * 3; bpy.context.scene.collection.objects.link(o); bpy.context.view_layer.update(); q = group(f"bush-{i + 1}", [o], 1024); bpy.data.objects.remove(o); q.location = (i * 11., -10., 0); parts.append(q)
    save("palms-and-bushes.glb", parts)
log("ALL")
