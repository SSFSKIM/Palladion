"""Bakes how the meshes of a rig in a .blend look, as pictures over their own coordinates: colour and roughness.
    blender -b --factory-startup --disable-autoexec -P tools/figures/blend_look.py -- rain.blend CH-rain out.look.npz [size]

One mesh, one picture for all of its materials: `<mesh>/color` (sRGB, 8 bits, the first row at v = 0) and `<mesh>/rough`, and `meta`, which says for
each how many tiles wide and high the picture is, from which tile it begins, and each material's plain values. Coordinates that several materials share
can't be told apart in one picture: such a mesh keeps the plain values, `shared`."""
import json
import sys

import bpy
import numpy as np


def plain(m):
    b = next((n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None) if m and m.node_tree else None
    v = lambda n: b.inputs[n].default_value  # noqa: E731
    return dict(color=[.5, .5, .5], rough=.5) if b is None else dict(color=list(v("Base Color"))[:3], rough=v("Roughness"), metal=v("Metallic"), linked=[i.name for i in b.inputs if i.is_linked])


def main(path, collection, out, size=2048, *only):
    with bpy.data.libraries.load(path, link=False) as (_, d):
        d.collections = [collection]
    c, s = bpy.data.collections[collection], bpy.context.scene
    s.collection.children.link(c)
    bpy.context.view_layer.update()
    s.render.engine, s.cycles.device, s.cycles.samples, s.render.bake.margin = "CYCLES", "CPU", 2, 8
    looks, A = {}, {}
    for o in [o for o in c.all_objects if o.type == "MESH" and o.name.startswith("GEO-") and not o.hide_render and (not only or o.name in only)]:
        me, mats = o.data, [k.material for k in o.material_slots]
        look = looks[o.name] = dict(materials={m.name: plain(m) for m in mats if m}, both=any(not m.use_backface_culling for m in mats if m))
        if not me.uv_layers.active:
            continue
        for m in o.modifiers:
            m.show_render = m.show_viewport = False
        uv = np.empty(len(me.loops) * 2, np.float32)
        me.uv_layers.active.data.foreach_get("uv", uv)
        uv = uv.reshape(-1, 2)
        # Coordinates that two materials share: counted on a grid.
        slot, count = np.empty(len(me.polygons), np.int32), np.empty(len(me.polygons), np.int32)
        me.polygons.foreach_get("material_index", slot), me.polygons.foreach_get("loop_total", count)
        cells = {k: set(map(tuple, np.floor(uv[np.repeat(slot, count) == k] * 64).astype(int))) for k in np.unique(slot)}
        both = [len(a & b) / max(min(len(a), len(b)), 1) for i, a in enumerate(cells.values()) for b in list(cells.values())[i + 1:]]
        if both and max(both) > .3:
            look["shared"] = True
            continue
        low = np.floor(uv.min(0) + 1e-4)
        wide = np.maximum(np.ceil(uv.max(0) - 1e-4) - low, 1)
        look |= dict(low=low.tolist(), tiles=wide.tolist())
        layer = me.uv_layers.new(name="baked")
        layer.data.foreach_set("uv", ((uv - low) / wide).astype(np.float32).ravel())
        layer = me.uv_layers["baked"]
        for x in s.objects:
            x.select_set(False)
        o.hide_set(False)
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        for what, kind in (("color", "DIFFUSE"), ("rough", "ROUGHNESS")):
            im = bpy.data.images.new(f"{o.name}-{what}", int(int(size) * wide[0]), int(int(size) * wide[1]))
            im.colorspace_settings.name = "sRGB" if what == "color" else "Non-Color"
            put = []
            for m in {m for m in mats if m and m.node_tree}:
                t = m.node_tree
                n = t.nodes.new("ShaderNodeTexImage")
                n.image, t.nodes.active = im, n
                for x in t.nodes:
                    x.select = x == n
                put.append((t, n))
                for b in t.nodes:
                    if b.type == "BSDF_PRINCIPLED":  # metal and light inside have no diffuse colour to bake
                        for name in ("Metallic", "Subsurface Weight"):
                            for l in list(b.inputs[name].links):
                                t.links.remove(l)
                            b.inputs[name].default_value = 0
            try:
                bpy.ops.object.bake(type=kind, **({"pass_filter": {"COLOR"}} if kind == "DIFFUSE" else {}), uv_layer="baked", use_clear=True)
                px = np.empty(len(im.pixels), np.float32)
                im.pixels.foreach_get(px)
                px = (np.clip(px.reshape(im.size[1], im.size[0], -1), 0, 1) * 255 + .5).astype(np.uint8)
                A[f"{o.name}/{what}"] = px[..., :3] if what == "color" else px[..., 0]
            except RuntimeError as e:
                print("NOT BAKED", o.name, what, e)
            for t, n in put:
                t.nodes.remove(n)
        print("LOOK", o.name, look.get("tiles"), flush=True)
    np.savez_compressed(out, meta=json.dumps(looks), **A)


a = sys.argv[sys.argv.index("--") + 1:]
main(*a)
