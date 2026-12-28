"""What a rig in a .blend is made of: bones, constraints, drivers, modifiers, counted and as JSON.
    blender -b --factory-startup --disable-autoexec -P tools/figures/probe_blend.py -- rain.blend rig.json"""
import bpy, json, collections as C, re, sys
CH = sys.argv[sys.argv.index("--") + 1]
with bpy.data.libraries.load(CH, link=False) as (s,d):
    print("COLLS", list(s.collections)); print("OBJS", len(s.objects)); print("ACTIONS", list(s.actions)); d.collections=["CH-rain"]
c=bpy.data.collections["CH-rain"]; bpy.context.scene.collection.children.link(c)
for o in c.all_objects: print("OBJ", o.type, o.name, (len(o.data.vertices),len(o.data.polygons)) if o.type=="MESH" else "", "hideR" if o.hide_render else "", [ (m.type, getattr(getattr(m,"object",None),"name",None), m.show_render, getattr(m,"use_deform_preserve_volume",None), getattr(m,"render_levels",None)) for m in o.modifiers], "parent", o.parent and o.parent.name, "keys", len(o.data.shape_keys.key_blocks) if getattr(o.data,"shape_keys",None) else 0, "vg", len(o.vertex_groups), "constraints", [k.type for k in o.constraints])
rigs=[o for o in c.all_objects if o.type=="ARMATURE"]
def drv(ad, name):
    r=[]
    if not ad: return r
    for f in ad.drivers:
        d=f.driver; r.append(dict(owner=name, path=f.data_path, idx=f.array_index, type=d.type, expr=d.expression, simple=d.is_simple_expression, mods=[(m.type, getattr(m,"coefficients",None) and list(m.coefficients)) for m in f.modifiers], nkeys=len(f.keyframe_points),
          vars=[dict(n=v.name,t=v.type,targets=[(t.id and t.id.name, t.data_path, t.bone_target, t.transform_type, t.transform_space, t.rotation_mode) for t in v.targets]) for v in d.variables]))
    return r
D=[]; seen=set()
for o in c.all_objects:
    D+=drv(o.animation_data,o.name)
    if o.data and o.data.name not in seen:
        seen.add(o.data.name); D+=drv(o.data.animation_data,"DATA:"+o.data.name)
        if getattr(o.data,"shape_keys",None): D+=drv(o.data.shape_keys.animation_data,"KEYS:"+o.data.name)
B=[]
P=lambda x: {p.identifier:(lambda v: v.name if hasattr(v,"name") else (list(v) if hasattr(v,"__len__") and not isinstance(v,str) else v))(getattr(x,p.identifier)) for p in x.bl_rna.properties if p.identifier not in("rna_type","targets","error_location","error_rotation") and p.type!="COLLECTION"}
for r in rigs:
    for b in r.pose.bones:
        bb=b.bone
        cons=[]
        for k in b.constraints:
            q=P(k); q["_targets"]=[(t.target and t.target.name,t.subtarget,t.weight) for t in k.targets] if hasattr(k,"targets") else None; cons.append(q)
        B.append(dict(rig=r.name,name=b.name,parent=b.parent and b.parent.name,deform=bb.use_deform,seg=bb.bbone_segments,inh_rot=bb.use_inherit_rotation,inh_scale=bb.inherit_scale,local_loc=bb.use_local_location,rotmode=b.rotation_mode,length=bb.length,
          bb=dict(h0=bb.bbone_handle_type_start,h1=bb.bbone_handle_type_end,s=bb.bbone_custom_handle_start and bb.bbone_custom_handle_start.name,e=bb.bbone_custom_handle_end and bb.bbone_custom_handle_end.name,map=getattr(bb,"bbone_mapping_mode",None), ein=b.bbone_easein, eout=b.bbone_easeout) if bb.bbone_segments>1 else None,
          colls=[x.name for x in bb.collections], shape=b.custom_shape and b.custom_shape.name, props={k:(b[k] if isinstance(b[k],(int,float,str)) else str(type(b[k]))) for k in b.keys()}, cons=cons, lock=[list(b.lock_location),list(b.lock_rotation),list(b.lock_scale)], hidden=bb.hide, rest=[list(x) for x in bb.matrix_local]))
json.dump(dict(bones=B,drivers=D),open(sys.argv[-1],"w"),default=str)
print("DRIVERS",len(D),C.Counter(d["type"] for d in D), "BONES",len(B),"deform",sum(b["deform"] for b in B),"bbones",sum(b["seg"]>1 for b in B))
print("CONS",C.Counter(k["type"] for b in B for k in b["cons"]), "muted",sum(k["mute"] for b in B for k in b["cons"]))
print("DVARS",C.Counter((v["t"], v["targets"][0][3] if v["t"]=="TRANSFORMS" else "", v["targets"][0][4] if v["t"]=="TRANSFORMS" else "") for d in D for v in d["vars"]))
print("DPATH",C.Counter(re.sub(r'\["[^"]*"\]','[]',d["path"]) for d in D).most_common(60))
