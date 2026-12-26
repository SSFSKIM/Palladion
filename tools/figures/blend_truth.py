"""What Blender makes of a rig in some poses: every bone's matrix, the curved bones' pieces, the values of what is driven.
    blender -b --factory-startup --disable-autoexec -P tools/figures/blend_truth.py -- rain.blend CH-rain poses.json out.npz

poses.json: [{"bone|location": [..3], "bone|rotation_euler": [..3], "bone|rotation_quaternion": [..4], "bone|scale": [..3], "bone|prop:name": number}, ...];
what a pose doesn't name is as the file has it."""
import json
import sys

import bpy
import numpy as np


def main(path, collection, poses, out):
    with bpy.data.libraries.load(path, link=False) as (_, d):
        d.collections = [collection]
    c = bpy.data.collections[collection]
    bpy.context.scene.collection.children.link(c)
    rig = next(o for o in c.all_objects if o.type == "ARMATURE")
    names = [b.name for b in rig.pose.bones]
    curved = [b for b in rig.pose.bones if b.bone.bbone_segments > 1]
    first, M, S, I, K, X = {}, [], [], [], [], []
    keyed = [o for o in c.all_objects if o.type == "MESH" and o.data.shape_keys]

    def write(at, v):
        b, what = at.split("|")
        b = rig.pose.bones[b]
        if what.startswith("prop:"):
            b[what[5:]] = type(b[what[5:]])(v)
        else:
            setattr(b, what, v)

    def read(at):
        b, what = at.split("|")
        v = rig.pose.bones[b][what[5:]] if what.startswith("prop:") else getattr(rig.pose.bones[b], what)
        return list(v) if hasattr(v, "__len__") else v

    poses = json.load(open(poses))
    for i, pose in enumerate([poses[0], *poses]):  # the first twice: a hidden driver of a bone's way of turning shows one pose later
        for at, v in first.items():
            write(at, v)
        for at, v in pose.items():
            first.setdefault(at, read(at))
            write(at, v)
        rig.update_tag(refresh={"OBJECT", "DATA", "TIME"})
        for k in range(3):  # a driver that sets how a bone turns shows an evaluation later
            bpy.context.scene.frame_set(k)
        ev = rig.evaluated_get(bpy.context.evaluated_depsgraph_get())
        P = ev.pose.bones
        M.append([np.array(P[n].matrix) for n in names])
        S.append(np.concatenate([[np.array(P[b.name].bbone_segment_matrix(k)) for k in range(b.bone.bbone_segments + 1)] for b in curved]))
        I.append([k.influence for n in names for k in P[n].constraints])
        X.append([[*P[b.name].bbone_scalein, *P[b.name].bbone_scaleout, P[b.name].bbone_easein, P[b.name].bbone_easeout, P[b.name].bbone_rollin, P[b.name].bbone_rollout] for b in curved])
        K.append([k.value for o in keyed for k in o.evaluated_get(bpy.context.evaluated_depsgraph_get()).data.shape_keys.key_blocks])
        print("POSE", i, flush=True)
    M, S, I, X, K = (x[1:] for x in (M, S, I, X, K))
    np.savez_compressed(out, names=names, matrices=np.array(M, np.float32), curved=[b.name for b in curved], pieces=np.array(S, np.float32), influence=np.array(I, np.float32), ends=np.array(X, np.float32),
                        keys=np.array(K, np.float32), key_names=[f"{o.name}|{k.name}" for o in keyed for k in o.data.shape_keys.key_blocks], modes=[b.rotation_mode for b in rig.pose.bones])


main(*sys.argv[sys.argv.index("--") + 1:])
