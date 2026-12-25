"""Writes the rig of a .blend as data: bones, their constraints and drivers, the curves its action constraints play.
    blender -b --factory-startup --disable-autoexec -P tools/figures/blend_rig.py -- rain.blend CH-rain out.rig.json

Everything is copied as Blender states it; `rig_eval.py` gives it its meaning. What a kind has that isn't at its usual value and isn't
known here is written too, so that nothing is dropped silently."""
import json
import re
import sys

import bpy

SKIP = {"rna_type", "name", "type", "is_valid", "show_expanded", "active", "error_location", "error_rotation", "is_override_data", "target",
        "subtarget", "targets", "action_slot", "action_slot_handle", "last_slot_identifier", "enabled", "space_object", "space_subtarget", "pole_target"}


def fields(x):
    out = {}
    for p in x.bl_rna.properties:
        if p.identifier in SKIP or p.type == "COLLECTION":
            continue
        v = getattr(x, p.identifier)
        out[p.identifier] = v.name if hasattr(v, "name") else list(v) if hasattr(v, "__len__") and not isinstance(v, str) else v
    return out


def drivers(data, owner):
    out = []
    for f in data.drivers if data else ():
        d, V = f.driver, []
        for v in d.variables:
            V.append(dict(name=v.name, type=v.type, targets=[dict(id=t.id and t.id.name, path=t.data_path, bone=t.bone_target, channel=t.transform_type,
                                                                  space=t.transform_space, mode=t.rotation_mode) for t in v.targets]))
        mods = [(m.type, list(getattr(m, "coefficients", ()))) for m in f.modifiers if not m.mute]
        out.append(dict(owner=owner, path=f.data_path, index=f.array_index, type=d.type, expr=d.expression, vars=V, mute=f.mute, mods=mods,
                        keys=keys(f)))
    return out


def keys(f):
    return dict(extend=f.extrapolation, k=[(k.interpolation, *k.handle_left, *k.co, *k.handle_right) for k in f.keyframe_points])


def main(path, collection, out):
    with bpy.data.libraries.load(path, link=False) as (_, d):
        d.collections = [collection]
    c = bpy.data.collections[collection]
    bpy.context.scene.collection.children.link(c)
    rig = next(o for o in c.all_objects if o.type == "ARMATURE")
    bones, used = [], set()
    for b in rig.pose.bones:
        r, cons = b.bone, []
        for k in b.constraints:
            q = dict(type=k.type, name=k.name, **fields(k))
            q["targets"] = [(t.subtarget, t.weight, t.target == rig) for t in k.targets] if hasattr(k, "targets") else [(k.subtarget, 1.0, k.target == rig)] if hasattr(k, "subtarget") else []
            if k.type == "ACTION":
                used.add(k.action.name)
            cons.append(q)
        q = dict(name=b.name, parent=b.parent and b.parent.name, rest=[list(x) for x in r.matrix_local], length=r.length, deform=r.use_deform, inherit_rotation=r.use_inherit_rotation,
                 inherit_scale=r.inherit_scale, local_location=r.use_local_location, connected=r.use_connect, mode=b.rotation_mode, location=list(b.location), quaternion=list(b.rotation_quaternion),
                 euler=list(b.rotation_euler), axis_angle=list(b.rotation_axis_angle), scale=list(b.scale), lock_ik=[b.lock_ik_x, b.lock_ik_y, b.lock_ik_z], ik_stretch=b.ik_stretch,
                 ik_limit=[b.use_ik_limit_x, b.use_ik_limit_y, b.use_ik_limit_z], ik_stiff=[b.ik_stiffness_x, b.ik_stiffness_y, b.ik_stiffness_z],
                 constraints=cons, collections=[x.name for x in r.collections], widget=b.custom_shape.name if b.custom_shape else None,
                 props={k: v for k, v in b.items() if isinstance(v, (int, float, bool, str))})
        if r.bbone_segments > 1:
            name = lambda h: h.name if h else None  # noqa: E731
            q["curved"] = dict(segments=r.bbone_segments, start=(r.bbone_handle_type_start, name(r.bbone_custom_handle_start)), end=(r.bbone_handle_type_end, name(r.bbone_custom_handle_end)),
                               mapping=r.bbone_mapping_mode, use_scale_start=list(r.bbone_handle_use_scale_start), use_scale_end=list(r.bbone_handle_use_scale_end), use_ease_start=r.bbone_handle_use_ease_start,
                               use_ease_end=r.bbone_handle_use_ease_end, scale_easing=r.use_scale_easing, end_roll=r.use_endroll_as_inroll,
                               rest={k: (list(v) if hasattr(v := getattr(r, "bbone_" + k), "__len__") else v) for k in ("easein", "easeout", "rollin", "rollout", "curveinx", "curveinz", "curveoutx", "curveoutz", "scalein", "scaleout")},
                               pose={k: (list(v) if hasattr(v := getattr(b, "bbone_" + k), "__len__") else v) for k in ("easein", "easeout", "rollin", "rollout", "curveinx", "curveinz", "curveoutx", "curveoutz", "scalein", "scaleout")})
        bones.append(q)
    actions = {}
    for n in used:
        curves = {}
        for layer in bpy.data.actions[n].layers:
            for strip in layer.strips:
                for bag in strip.channelbags:
                    groups = {g.name for g in bag.groups}
                    for f in bag.fcurves:
                        if f.modifiers:
                            raise ValueError(f"{n}: a curve with modifiers, {f.data_path}")
                        m = re.fullmatch(r'pose\.bones\["(.+)"\]\.(\w+)', f.data_path)
                        # Where the action has a group that is called as the bone, Blender plays that group's curves and no others.
                        if m and not f.mute and (m[1] not in groups or f.group and f.group.name == m[1]):
                            curves.setdefault(m[1], []).append((m[2], f.array_index, keys(f)))
        actions[n] = curves
    D = drivers(rig.animation_data, "rig") + drivers(rig.data.animation_data, "armature")
    done, shapes = set(), {}
    for o in c.all_objects:
        if o.type == "MESH" and o.data.shape_keys and o.data.shape_keys.name not in done:
            done.add(o.data.shape_keys.name)
            D += drivers(o.data.shape_keys.animation_data, "keys:" + o.name)
            shapes[o.data.shape_keys.name] = [o.name, {k.name: k.value for k in o.data.shape_keys.key_blocks}]
        if o is not rig:
            D += drivers(o.animation_data, "object:" + o.name)
    json.dump(dict(name=rig.name, world=[list(x) for x in rig.matrix_world], bones=bones, actions=actions, drivers=D, shapes=shapes), open(out, "w"), default=str)
    print("WROTE", out, len(bones), "bones", len(D), "drivers", len(actions), "actions")


main(*sys.argv[sys.argv.index("--") + 1:])
