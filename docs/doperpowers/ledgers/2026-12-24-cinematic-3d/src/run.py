"""blender -b --factory-startup --disable-autoexec -noaudio -P run.py -- <shot> [--v target] [--f 0,40 | 0-167 | all] [--scale 50] [--samples 64] [--part 0/3] [--blend out.blend] [--raw]"""
import sys, os, importlib, argparse, time
T0 = time.time()
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
ap = argparse.ArgumentParser(); ap.add_argument("shot"); ap.add_argument("--v", default="target"); ap.add_argument("--f", default="all"); ap.add_argument("--scale", type=int, default=100); ap.add_argument("--samples", type=int, default=0)
ap.add_argument("--budget", type=float, default=0, help="start no frame after this many seconds"); ap.add_argument("--cam", help="ax,ay,az,tx,ty,tz,focal: a plain camera instead of the shot's"); ap.add_argument("--part", default="0/1"); ap.add_argument("--blend"); ap.add_argument("--raw", action="store_true"); ap.add_argument("--out"); ap.add_argument("--still", action="store_true"); ap.add_argument("--no-render", action="store_true"); ap.add_argument("--export", help="write the shot as data for an SDK script into this folder (to_palladion.py), and draw nothing"); ap.add_argument("--per", type=int, default=8, help="--export: samples a frame")
a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:]); import kit, bpy
sh = importlib.import_module(a.shot)
if a.f == "all": fr = list(range(sh.N))
elif "-" in a.f: x, y = a.f.split("-"); st = 1; y, *r = y.split(":"); st = int(r[0]) if r else 1; fr = list(range(int(x), int(y) + 1, st))
else: fr = [int(x) for x in a.f.split(",")]
i, n = map(int, a.part.split("/")); fr = fr[i::n]
for name in a.v.split(","):
    t = time.time(); v = kit.Variant(name, sh.VARIANTS[name]); kit.reset(sh.N, sh.FPS); sh.build(v, fr)
    kw = dict(getattr(sh, "RENDER", {})); kw.update(v.spec.get("render", {}))
    if a.samples: kw["samples"] = a.samples
    if a.raw: kw["denoise"] = False
    kit.render_setup(v, scale=a.scale, **kw)
    if a.raw: bpy.context.scene.cycles.use_adaptive_sampling = False
    if hasattr(sh, "after"): sh.after(v)
    if a.cam:
        q = [float(x) for x in a.cam.split(",")]; o = bpy.context.scene.camera; o.animation_data_clear(); o.data.animation_data_clear(); o.location = q[:3]; o.rotation_mode = "QUATERNION"; o.rotation_quaternion = kit.look(q[:3], q[3:6]); o.data.lens = q[6]; o.data.dof.use_dof = False; bpy.context.scene.render.use_motion_blur = False
    print(f"BUILT {name} in {time.time() - t:.1f}s: {sum(len(o.data.polygons) for o in bpy.data.objects if o.type == 'MESH')} faces, {len(bpy.data.objects)} objects", flush=True)
    if a.blend: bpy.ops.file.pack_all(); bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(a.blend), compress=True)
    if a.export: import to_palladion; to_palladion.export(a.export, a.shot, v, fr, a.per)
    elif not a.no_render: kit.render(fr, a.out or os.path.join(kit.ROOT, "exr", a.shot, name + (f"-{a.scale}" if a.scale != 100 else "")), a.still, T0 + a.budget if a.budget else 0)
print("DONE", flush=True)
