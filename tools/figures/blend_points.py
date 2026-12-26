"""What Blender makes of the meshes in some poses, after the armature, before the subdivision and at the end.
    blender -b ... -P tools/figures/blend_points.py -- rain.blend CH-rain poses.json out.npz 0,6,18 [GEO-prefix]"""
import json
import sys

import bpy
import numpy as np


def main(path, collection, poses, out, which, prefix="GEO-"):
    with bpy.data.libraries.load(path, link=False) as (_, d):
        d.collections = [collection]
    c = bpy.data.collections[collection]
    bpy.context.scene.collection.children.link(c)
    rig, A = next(o for o in c.all_objects if o.type == "ARMATURE"), {}
    G = [o for o in c.all_objects if o.type == "MESH" and o.name.startswith(prefix) and not o.hide_render]
    poses = json.load(open(poses))
    for o in c.all_objects:  # the shapes as they are rendered, whatever the view shows
        for i, f in reversed(list(enumerate(o.animation_data.drivers if o.animation_data else ()))):
            if f.data_path.startswith("modifiers"):
                o.animation_data.drivers.remove(f)
    which = [int(i) for i in which.split(",")]
    for i in [which[0], *which]:  # the first twice, as in blend_truth.py
        for at, v in poses[i].items():
            b, what = at.split("|")
            if what.startswith("prop:"):
                rig.pose.bones[b][what[5:]] = type(rig.pose.bones[b][what[5:]])(v)
            else:
                setattr(rig.pose.bones[b], what, v)
        for stage in ("skin", "cage", "end"):
            for o in G:
                past = False
                for m in o.modifiers:
                    m.show_viewport = m.show_render and not (past and stage == "skin") and not (m.type == "SUBSURF" and stage != "end")
                    past |= m.type == "ARMATURE"
                    if m.type == "SUBSURF":
                        m.levels = m.render_levels
            rig.update_tag(refresh={"OBJECT", "DATA", "TIME"})
            for k in range(3):
                bpy.context.scene.frame_set(k)
            dg = bpy.context.evaluated_depsgraph_get()
            for o in G:
                me = o.evaluated_get(dg).to_mesh()
                P = np.empty(len(me.vertices) * 3, np.float32)
                me.vertices.foreach_get("co", P)
                A[f"{i}/{stage}/{o.name}"] = P.reshape(-1, 3)
                if stage == "end" and f"faces/{o.name}" not in A:
                    f = np.empty(len(me.loops), np.int32)
                    me.loops.foreach_get("vertex_index", f)
                    A[f"faces/{o.name}"], A[f"sizes/{o.name}"] = f, np.array([p.loop_total for p in me.polygons], np.int32)
                o.evaluated_get(dg).to_mesh_clear()
        print("POINTS", i, flush=True)
    np.savez(out, **A)


main(*sys.argv[sys.argv.index("--") + 1:])
