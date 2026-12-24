"""variants.py STAGE_DIR OUT_DIR KIND: another light on a stage: `dusk` a twelfth of the sun, bluer, and a sky as weak; `sky` a daylight sky beside the sun."""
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
