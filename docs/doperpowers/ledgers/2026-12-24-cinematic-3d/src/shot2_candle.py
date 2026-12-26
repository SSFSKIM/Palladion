"Shot 2 as one still scene for the light work of others: the frame asked for, plain material values, every deforming thing a plain mesh, no rig, no cache"
from kit import *
import shot2, shot2_set as set_
N, FPS = 216, 24; RENDER = dict(samples=1024, bounces=12); VARIANTS = {"target": {"off": ["texture", "skin", "haze", "hair", "aniso", "mblur"]}}
cam = shot2.cam
def build(v, frames):
    F = frames[0]; shot2.build(v, [F]); s = bpy.context.scene; s.frame_set(F)
    for o in list(bpy.data.objects):
        for m in o.modifiers:
            if m.type == "SUBSURF": m.levels = m.render_levels
    bpy.context.view_layer.update(); dg = bpy.context.evaluated_depsgraph_get(); keep = [o for o in bpy.data.objects if o.type in ("MESH", "LIGHT", "CAMERA") and not o.hide_render]; got = {}
    for o in keep: e = o.evaluated_get(dg); got[o] = (o.matrix_world.copy(), bpy.data.meshes.new_from_object(e, depsgraph=dg) if o.type == "MESH" and (o.modifiers or o.data.shape_keys) else None, (e.data.energy if o.type == "LIGHT" else None))
    cd = s.camera.evaluated_get(dg).data; lens = (cd.lens, cd.dof.focus_distance, cd.dof.aperture_fstop)
    for o, (M, me, en) in got.items():
        o.animation_data_clear(); o.constraints.clear(); o.modifiers.clear(); o.parent = None
        if o.data.animation_data: o.data.animation_data_clear()
        if me: o.data = me
        o.matrix_world = M
        if en is not None: o.data.energy = en
    c = s.camera.data; c.lens, c.dof.focus_distance, c.dof.aperture_fstop = lens
    for o in list(bpy.data.objects):
        if o not in got: bpy.data.objects.remove(o)
    s.frame_start = s.frame_end = F; bpy.ops.outliner.orphans_purge(do_recursive=True); print("NOTE frozen", len(got), "objects,", sum(len(o.data.polygons) for o in got if o.type == "MESH"), "faces")
