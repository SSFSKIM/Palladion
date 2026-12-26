"""Shot 1 as arrays for the SDK script shot1_engine.py. Runs in Blender, which builds the shot as the target does; nothing is drawn.
    blender -b --factory-startup --disable-autoexec -noaudio -t 12 -P src/shot1_engine_data.py -- <out> <frames 60,140 | 128-177> [cols rows] [spray scale %]
<out>/f####.npz  P (rows, cols, 3), V (m/s), foam air thin lace (uint8), spray (L, H, W, 4 uint8: encoded light over cover, cover), the cards' depths, camera, lights, ship pose
<out>/ship.npz   the ship's still parts in the hull's frame: <part>.v .n .f .uv, and its frames: sail-main.P (frames, r, c, 3), ..."""
import sys, os, json, math, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np, bpy, kit, shot1 as S1, to_palladion as TP
a = sys.argv[sys.argv.index("--") + 1:]; out = a[0]; fr = [k for p in a[1].split(",") for k in (range(int(p.split("-")[0]), int(p.split("-")[1]) + 1) if "-" in p else [int(p)])]; cols, rows = int(a[2]), int(a[3]); sp = int(a[4]) if len(a) > 4 else 50; F = np.float32
os.makedirs(out, exist_ok=True); v = kit.Variant("target", {}); kit.reset(S1.N, S1.FPS)
sh = S1.Shot(v, fr); ship = S1.SH.Ship(v, fr, sh.ride, wind=(23., 11., 0.), lantern=1.7); spray = S1.SP.Spray(v, sh, fr); scene = bpy.context.scene; hull = ship.hull; print("BUILT", flush=True)
from mathutils import Quaternion
J = dict(frames=fr, fps=24, materials={}, parts={}); arr = {}; grids = {k: [] for k in ("sail-main", "sail-fore", "pennant")}; ropes = {}
def light(c): return [float(x) for x in c]
for n, f in enumerate(fr):
    t0 = time.time(); t = f / 24; scene.frame_set(f); ship.at_frame(f); sh.sea._foam.clear(); g = sh.sea.sheet(sh.cam(f), t, cols, rows); t1 = time.time(); pc = scene.render.resolution_percentage = sp; q = sp / 100; W, H = int(1920 * q), int(1080 * q)
    im, dep, (at, X, Y, Z, k) = spray.layers(f, W, H, 16); cov = im[..., 3:]; col = im[..., :3] / np.maximum(cov, 1e-4); top = 4.; enc = lambda c: (np.clip(c / top, 0, 1) ** (1 / 2.2) * 255 + .5).astype(np.uint8)
    c = sh.cam(f); poses = [sh.ride.pose(t + d / 96) for d in (0, 1, 2, 3, 4)]
    np.savez(f"{out}/f{f:04d}.npz", P=g["P"].astype(F), V=g["V"].astype(np.float16), ax=g["ax"], ay=g["ay"], **{x: (np.clip(g[x], 0, 1) * 255 + .5).astype(np.uint8) for x in ("foam", "air", "thin", "lace")}, spray=np.concatenate([enc(col), (np.clip(cov, 0, 1) * 255 + .5).astype(np.uint8)], -1), dep=dep, axes=np.stack([X, Y, Z]), eye=at, k=k * 1920 / W, pad=16 / W * 1920,
             cam=np.array([[*q_["at"], *kit.look(q_["at"], q_["to"], roll=q_["roll"])[1:], kit.look(q_["at"], q_["to"], roll=q_["roll"])[0], q_["focal"], float(np.linalg.norm(np.array(q_["focus_at"]) - q_["at"]))] for q_ in [sh.cam(f + d / 4) for d in range(5)]]), ship=np.array([[*(np.array(sh.ride.pose(t + d / 96)[0])), *(lambda z: (z[1], z[2], z[3], z[0]))(sh.ride.quat(t + d / 96))] for d in range(5)]),
             flash=np.array([[S1.sheet_flash(t + d / 96), S1.cloud_flash(t + d / 96)] for d in range(5)]), focus=np.array(c["focus_at"]))
    for key in grids:
        o = ship.pen if key == "pennant" else ship.sail[key[5:]]; co = np.empty(len(o.data.vertices) * 3, F); o.data.vertices.foreach_get("co", co); vel = np.empty_like(co); o.data.attributes["velocity"].data.foreach_get("vector", vel); shape = ship.pU.shape if key == "pennant" else ship._up(ship.cloth[key[5:]][0]).shape[:2]; grids[key].append((co.reshape(*shape, 3), vel.reshape(*shape, 3)))
    dg = bpy.context.evaluated_depsgraph_get(); inv = hull.matrix_world.inverted()
    if n == 0: print("HULL FRAME", [list(r) for r in hull.matrix_world], ship.lamp_at, flush=True)
    for o in list(scene.objects):
        if o.type not in ("MESH", "CURVE") or o.name.startswith(("sea", "spray", "sail-", "pennant")): continue
        rope = o.name.startswith("sheet-") or o in (ship.obs["rig"], ship.obs["sails"])
        if n and not rope: continue
        ev = o.evaluated_get(dg); me = ev.to_mesh(); vi, co, no, uv, mi = TP.corners(me); M = np.array(inv @ o.matrix_world); co = co @ M[:3, :3].T + M[:3, 3]; no = no @ np.linalg.inv(M[:3, :3]); no /= np.linalg.norm(no, axis=1, keepdims=True) + 1e-9
        for m in np.unique(mi):
            sel = np.repeat(mi == m, 3); key = f"{o.name}/{m}"
            if n == 0:
                first, tri = TP.weld(vi[sel], no[sel], uv[sel] if uv is not None else None); ropes[key] = (sel, first); ms = o.material_slots[m].material if m < len(o.material_slots) else None; J["parts"][key] = dict(material=ms.name if ms else None, moves=rope); arr[key + ".f"] = tri; arr[key + ".uv"] = uv[sel][first] if uv is not None else np.zeros((0, 2), F)
                if ms and ms.name not in J["materials"]: J["materials"][ms.name] = TP.material(ms)
            sel, first = ropes[key]; ropes.setdefault(key + ".v", []).append(co[vi[sel][first]].astype(F)); ropes.setdefault(key + ".n", []).append(no[sel][first].astype(np.float16))
        ev.to_mesh_clear()
    print(f"DONE frame {f}: sea {t1 - t0:.1f}s all {time.time() - t0:.1f}s, tallest P {g['P'][..., 2].max():.1f} rest {[round(float(x), 2) for x in c['at']]}", flush=True)
for k_, L in ropes.items():
    if k_.endswith((".v", ".n")): arr[k_] = np.stack(L)
for k_, L in grids.items(): arr[k_ + ".P"], arr[k_ + ".V"] = np.stack([p for p, _ in L]), np.stack([w for _, w in L]).astype(np.float16)
for k_ in ("main", "fore"):
    at_ = ship.sail[k_].data.attributes["torn"]; b = np.empty(len(at_.data), F); at_.data.foreach_get("value", b); arr[f"sail-{k_}.torn"] = b.reshape(arr[f"sail-{k_}.P"].shape[1:3])
arr["glow"] = np.array([S1.GLOW, S1.A_CAM]); arr["D"], arr["RIGHT"] = S1.D, S1.RIGHT; arr["lamp"] = np.array(ship.lamp_at); arr["flick"] = np.array([1 + .10 * kit.noise1(f / 3.1, 3) + .06 * kit.noise1(f / 1.3, 4) for f in fr])
np.savez(f"{out}/ship.npz", **arr); json.dump(J, open(f"{out}/ship.json", "w"), indent=1); print("EXPORTED", len(J["parts"]), "parts", sum(x.nbytes for x in arr.values()) // 1000000, "MB", flush=True)
