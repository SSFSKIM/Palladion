"""variants.py STAGE_DIR OUT_DIR KIND: another light on a stage: `dusk` a twelfth of the sun, bluer, and a sky as weak; `sky` a daylight sky beside the sun;
`moves:BODY:X,Y,Z` that body slides by so much a second, from its place at the middle of the stretch; `pinhole`: the lens closed."""
import os, sys
import numpy as np
src, out, kind = sys.argv[1:]
os.makedirs(out, exist_ok=True)
for f in os.listdir(src):
    if f not in ("lamps.bin", "skies.bin") and not os.path.exists(f"{out}/{f}"): os.symlink(os.path.abspath(f"{src}/{f}"), f"{out}/{f}")
lamps, skies = np.fromfile(f"{src}/lamps.bin", np.float32).reshape(-1, 20), np.fromfile(f"{src}/skies.bin", np.float32).reshape(-1, 6, 4)
blue = np.array([.35, .55, 1.], np.float32)
if kind == "dusk":
    lamps[:, 12:15] *= np.array([1/14, 1/12, 1/8], np.float32)
    skies[:, 0, :3], skies[:, 1, :3], skies[:, 2, :3], skies[:, 3, :3] = .10*blue, .16*blue, .02, (.05, .08, .16)
elif kind == "sky":
    skies[:, 0, :3], skies[:, 1, :3], skies[:, 2, :3] = 1.6*blue, (2.2, 2.6, 3.2), (.5, .45, .4)
lamps.tofile(f"{out}/lamps.bin"), skies.tofile(f"{out}/skies.bin")

if kind.startswith("moves:"):
    _, body, by = kind.split(":")
    meta = dict(l.strip().split(" ", 1) for l in open(f"{src}/meta.txt"))
    bodies, moments, frames, fps, angle = (int(float(meta[k])) for k in ("bodies", "moments", "frames", "fps", "angle"))
    poses = np.fromfile(f"{src}/poses.bin", np.float32).reshape(frames, moments, bodies, 3, 4)
    at = (np.arange(frames)[:, None] + (np.arange(moments)[None]+.5)/moments*angle/360 - frames/2)/fps
    poses[:, :, int(body), :, 3] += at[:, :, None]*np.array([float(x) for x in by.split(",")], np.float32)
    os.path.lexists(f"{out}/poses.bin") and os.remove(f"{out}/poses.bin")
    poses.tofile(f"{out}/poses.bin")
if kind == "pinhole":
    c = np.fromfile(f"{src}/cameras.bin", np.float32).reshape(-1, 20); c[:, 15] = 0
    os.path.lexists(f"{out}/cameras.bin") and os.remove(f"{out}/cameras.bin")
    c.tofile(f"{out}/cameras.bin")
