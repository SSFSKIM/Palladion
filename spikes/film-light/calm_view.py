"""calm_view.py W H OUT NAME...: the denoiser over one sharp view's light (light.cpp's one=, files=1): what is mirrored, the rest, and the far part, each by itself, told the view's own clean colours and normals.
OUT/NAME/FRAME.view.* -> OUT/NAME+calm/FRAME.view.* (TO: another word than calm; QUALITY: denoise.py's; APART=1: the lamps' mirrored part, which has no noise (fours=1), goes round the denoiser); the picture is then read from it with one=exact,vrays=0,view=NAME+calm."""
import os, sys, time
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parent)); args = sys.argv[1:]
import denoise as d
w, h, out = int(args[0]), int(args[1]), Path(args[2])
for name in args[3:]:
    to = out/f"{name}+{os.environ.get('TO', 'calm')}"; to.mkdir(exist_ok=True); took = []
    for p in sorted((out/name).glob("*.view.near.f32")):
        f = p.name.split(".")[0]; read = lambda k: np.fromfile(out/name/f"{f}.view.{k}.f32", np.float32).reshape(h, w, 4)
        near, far, mirror, own, paint = (read(k) for k in ("near", "far", "mirror", "own", "paint")); a = np.maximum(near[..., 3:], 1e-6); normal = own[..., 1:].copy(); albedo = paint[..., :3].copy()
        m, r = mirror[..., :3]/a, np.maximum(near[..., :3]-mirror[..., :3], 0)/a
        lamps = 0
        if (out/name/f"{f}.view.lamps0.f32").exists():
            q4 = [read(f"lamps{k}") for k in range(4)]
            if os.environ.get("APART") == "1": lamps = sum(x[..., :3]*x[..., 3:] for x in q4)/np.maximum(sum(x[..., 3:] for x in q4), 1)
            for k in range(4):
                q = to/f"{f}.view.lamps{k}.f32"
                if not q.exists(): os.symlink(os.path.abspath(out/name/q.name), q)
        t = time.perf_counter(); m, r = d.denoised(np.maximum(m-lamps, 0), albedo, normal, True)+lamps, d.denoised(r, albedo, normal, True); back = d.denoised(far[..., :3], np.ones_like(albedo), np.zeros_like(normal), True); took.append(time.perf_counter()-t)
        near[..., :3], mirror[..., :3], far[..., :3] = (m+r)*a, m*a, back
        for k, v in (("near", near), ("far", far), ("mirror", mirror)): v.tofile(to/f"{f}.view.{k}.f32")
        q = to/f"{f}.view.discs.f32"
        if not q.exists(): os.symlink(os.path.abspath(out/name/f"{f}.view.discs.f32"), q)
    print(f"{to.name}: {len(took)} views, {1e3*np.median(took)/3:.1f} ms each of three on the card, copies and all")
