"""Writes the meshes that a rig of a .blend bends, as data: places at rest, faces, weights, shape keys, and the stages after them.
    blender -b --factory-startup --disable-autoexec -P tools/figures/blend_skin.py -- rain.blend CH-rain out.skin.npz [GEO-prefix]

Half a mesh that a Mirror makes whole is made whole here, weights and keys with it, and what a Mask hides is left out. A stage that isn't
known stops the export."""
import json
import re
import sys

import bpy
import numpy as np

STAGES = {"MIRROR", "ARMATURE", "LATTICE", "CORRECTIVE_SMOOTH", "SOLIDIFY", "SUBSURF", "MASK"}


def other_side(name):
    return re.sub(r"([._])([LlRr])$", lambda m: m[1] + {"L": "R", "R": "L", "l": "r", "r": "l"}[m[2]], name)


def main(path, collection, out, prefix="GEO-"):
    with bpy.data.libraries.load(path, link=False) as (_, d):
        d.collections = [collection]
    c = bpy.data.collections[collection]
    bpy.context.scene.collection.children.link(c)
    bpy.context.view_layer.update()
    A, meta = {}, {}
    for o in c.all_objects:
        if o.type != "MESH" or not o.name.startswith(prefix) or o.hide_render:
            continue
        stack = [m for m in o.modifiers if m.show_render]
        if odd := [m.type for m in stack if m.type not in STAGES]:
            raise ValueError(f"{o.name}: a stage of the kind {odd}")
        me, n, a = o.data, len(o.data.vertices), {}
        get = lambda src, what, k, t=np.float32: (x := np.empty(len(src) * k, t), src.foreach_get(what, x))[0].reshape(-1, k) if k > 1 else (x := np.empty(len(src), t), src.foreach_get(what, x))[0]  # noqa: E731
        P = get(me.vertices, "co", 3).astype(np.float64)
        starts, verts = get(me.polygons, "loop_total", 1, np.int32), get(me.loops, "vertex_index", 1, np.int32)
        uv = get(me.uv_layers.active.data, "uv", 2) if me.uv_layers.active else np.zeros((len(verts), 2), np.float32)
        slot, smooth = get(me.polygons, "material_index", 1, np.int32), get(me.polygons, "use_smooth", 1, bool)
        edges = get(me.edges, "vertices", 2, np.int32)
        crease = me.attributes.get("crease_edge")
        crease = get(crease.data, "value", 1) if crease else np.zeros(len(edges), np.float32)
        sharp = get(me.edges, "use_edge_sharp", 1, bool)
        names = [g.name for g in o.vertex_groups]
        W = [(v.index, g.group, g.weight) for v in me.vertices for g in v.groups if g.weight]
        W = np.array(W, np.float64).reshape(-1, 3)
        K, keys = me.shape_keys, []
        if K:
            base = {k.name: get(k.data, "co", 3).astype(np.float64) for k in K.key_blocks}
            P = base[K.reference_key.name].copy()
            for k in K.key_blocks:
                if k == K.reference_key or k.mute:
                    continue
                D = base[k.name] - base[k.relative_key.name]
                w = np.ones(n)
                if k.vertex_group:
                    g, w = names.index(k.vertex_group), np.zeros(n)
                    at = W[W[:, 1] == g]
                    w[at[:, 0].astype(int)] = at[:, 2]
                keys.append((k.name, float(k.value), float(k.slider_min), float(k.slider_max), D * w[:, None]))
        # Whole from half.
        mirror = next((m for m in stack if m.type == "MIRROR"), None)
        if mirror:
            if list(mirror.use_axis) != [True, False, False] or mirror.mirror_object or stack[0] != mirror:
                raise ValueError(f"{o.name}: a mirror that isn't known")
            mid = np.abs(P[:, 0]) * 2 <= mirror.merge_threshold if mirror.use_mirror_merge else np.zeros(n, bool)
            # Blender takes the points in the middle out of the first half, so they are those of the mirrored one, weights too.
            m1 = int((~mid).sum())
            one, to = np.where(mid, m1 + np.arange(n), np.cumsum(~mid) - 1), m1 + np.arange(n)
            flip = lambda X: X * np.array([-1., 1, 1])  # noqa: E731
            if mirror.use_clip or mirror.use_mirror_merge:
                P[mid, 0] = 0
            P = np.concatenate([P[~mid], flip(P)])
            half = []
            for name, v, lo, hi, D in keys:
                half.append((name, v, lo, hi, np.concatenate([D[~mid], flip(D)])))
            keys = half
            swap = np.array([names.index(q) if (q := other_side(x)) in names else i for i, x in enumerate(names)] or [0])
            W2 = W.copy()
            W2[:, 0], W2[:, 1] = to[W2[:, 0].astype(int)], swap[W2[:, 1].astype(int)]
            W = W[~mid[W[:, 0].astype(int)]]
            W[:, 0] = one[W[:, 0].astype(int)]
            W = np.concatenate([W, W2])
            at = np.concatenate([[0], np.cumsum(starts)])
            back = np.concatenate([np.r_[at[i], np.arange(at[i + 1] - 1, at[i], -1)] for i in range(len(starts))])  # the same first corner, the other way round
            u2 = uv[back].copy()
            if mirror.use_mirror_u:
                u2[:, 0] = 1 - u2[:, 0]
            verts, uv = np.concatenate([one[verts], to[verts[back]]]), np.concatenate([uv, u2])
            starts, slot, smooth = np.tile(starts, 2), np.tile(slot, 2), np.tile(smooth, 2)
            e2 = to[edges]
            new = ~(mid[edges[:, 0]] & mid[edges[:, 1]])
            edges, crease, sharp = np.concatenate([one[edges], e2[new]]), np.concatenate([crease, crease[new]]), np.concatenate([sharp, sharp[new]])
            n = len(P)
        group = lambda name: (w := np.zeros(n), at := W[W[:, 1] == names.index(name)], w.__setitem__(at[:, 0].astype(int), at[:, 2]))[0]  # noqa: E731
        hidden = np.zeros(n, bool)
        stages = []
        for m in stack:
            if m.type == "MASK":
                w = group(m.vertex_group) if m.vertex_group in names else np.zeros(n)
                hidden |= (w > m.threshold) if m.invert_vertex_group else ~(w > m.threshold)
                stages.append(dict(kind="mask"))
            elif m.type == "ARMATURE":
                if m.use_bone_envelopes or m.vertex_group or m.use_multi_modifier:
                    raise ValueError(f"{o.name}: a way of skinning that isn't known")
                stages.append(dict(kind="skin", volume=m.use_deform_preserve_volume))
            elif m.type == "LATTICE":
                stages.append(dict(kind="lattice", lattice=m.object.name, strength=m.strength))
            elif m.type == "CORRECTIVE_SMOOTH":
                if m.smooth_type != "SIMPLE" or m.rest_source != "ORCO" or m.use_only_smooth or m.use_pin_boundary or m.invert_vertex_group:
                    raise ValueError(f"{o.name}: a corrective smooth that isn't known")
                if m.vertex_group:
                    a["smooth"] = group(m.vertex_group)
                stages.append(dict(kind="smooth", factor=m.factor, rounds=m.iterations, scale=m.scale))
            elif m.type == "SOLIDIFY":
                a["thick"] = group(m.vertex_group) if m.vertex_group else np.ones(n)
                stages.append(dict(kind="solidify", thickness=m.thickness, offset=m.offset, least=m.thickness_vertex_group, rim=m.use_rim, even=m.use_even_offset))
            elif m.type == "SUBSURF":
                stages.append(dict(kind="subdivide", levels=m.render_levels, limit=m.use_limit_surface, uv=m.uv_smooth, boundary=m.boundary_smooth, creases=m.use_creases))
        order = np.lexsort((W[:, 1], W[:, 0]))
        W = W[order]
        a |= dict(points=P, face_sizes=starts, corners=verts, uv=uv, slot=slot, smooth_faces=smooth, edges=edges, crease=crease, sharp=sharp, hidden=hidden, weight_point=W[:, 0].astype(np.int32),
                  weight_group=W[:, 1].astype(np.int32), weight=W[:, 2])
        for i, (_, _, _, _, D) in enumerate(keys):
            at = np.nonzero(np.abs(D).max(1) > 1e-9)[0]
            a[f"key{i}.at"], a[f"key{i}.by"] = at.astype(np.int32), D[at]
        meta[o.name] = dict(groups=names, stages=stages, keys=[k[:4] for k in keys], materials=[s.material.name if s.material else None for s in o.material_slots], matrix=[list(r) for r in o.matrix_world])
        A |= {f"{o.name}/{k}": v for k, v in a.items()}
        print("MESH", o.name, n, "points", len(starts), "faces", len(keys), "keys", int(hidden.sum()), "hidden", [s["kind"] for s in stages])
    for o in c.all_objects:
        if o.type == "LATTICE":
            l = o.data
            hooks = [dict(bone=m.subtarget, at=list(m.vertex_indices), falloff=m.falloff_type, radius=m.falloff_radius, strength=m.strength, uniform=m.use_falloff_uniform, center=list(m.center), inverse=[list(r) for r in m.matrix_inverse], group=m.vertex_group) for m in o.modifiers if m.type == "HOOK" and m.show_render]
            meta[o.name] = dict(counts=[l.points_u, l.points_v, l.points_w], ways=[l.interpolation_type_u, l.interpolation_type_v, l.interpolation_type_w], matrix=[list(r) for r in o.matrix_world], parent=o.parent_bone, inverse=[list(r) for r in o.matrix_parent_inverse], basis=[list(r) for r in o.matrix_basis], hooks=hooks)
            A[f"{o.name}/rest"], A[f"{o.name}/points"] = np.array([p.co[:] for p in l.points]), np.array([p.co_deform[:] for p in l.points])
    np.savez_compressed(out, meta=json.dumps(meta), **A)


main(*sys.argv[sys.argv.index("--") + 1:])
