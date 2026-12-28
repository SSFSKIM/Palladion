"""What an arm changes in the pictures of every package: pictures.py PACKAGES OUT MSL ARM...  From the checkout's root, in tools/env.
One step by the quick preset, eight by a film's. An arm: a directory below MSL (texts), or `own` (the build as it is, for a build of its own against BASE_BIN)."""
import json, os, subprocess, sys, time
from pathlib import Path
import numpy as np
packages, out, msl, arms = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve(), sys.argv[4:]
out.mkdir(parents=True, exist_ok=True)
W, H = 1920, 1080
until = time.time() + 60 * float(os.getenv("MINUTES", "30"))
MINE = Path("build/release/bin/pld-sky-frames").resolve()
BASE = Path(os.getenv("BASE_BIN", MINE))
validated = bool(os.getenv("VALIDATE"))
only = set(filter(None, os.getenv("ONLY", "").split(",")))
shots = [(1, (.08, .31, .52, .77, .94)), (8, (.31, .77))]
if validated: W, H, shots = 640, 360, [(1, (.31, .77)), (2, (.52,))]
# Frames whose surfaces are lit from their pixels: with and without layers, air, suns, images.
LIT = {'unseen_hub_gear': (2400, 2420), 'unseen_reading_room': (1500, 1040), 'unseen_lens_aperture': (201, 781), 'unseen_after_rain': (201, 1060), 'street_lamps': (19, 74), 'ripple': (48, 186), 'noon': (38, 148), 'unseen_down_landscape': (273, 1060)}
rows_at = out / "rows.jsonl"
done = {(r["name"], r["steps"], r["arm"]) for r in map(json.loads, rows_at.read_text().splitlines())} if rows_at.exists() else set()
def draw(name, frames, steps, arm):
    env = {k: v for k, v in os.environ.items() if k == "PALLADION_GPU_ADAPTER" or not k.startswith(("MTL_", "PALLADION_GPU_"))} | {"PLD_OVERLAY": "coverage2d", "PLD_PRESET": "preview" if steps == 1 else "master-1080p"}
    if validated: env |= {"PLD_VALIDATION": "1", "MTL_DEBUG_LAYER": "1", "MTL_SHADER_VALIDATION": "1", "MTL_DEBUG_LAYER_ERROR_MODE": "assert"}
    if arm not in ("base", "own"): env["PALLADION_GPU_MSL_DIR"] = str(msl / arm)
    raw = out / "now.rgba"; raw.unlink(missing_ok=True)
    r = subprocess.run([str(BASE if arm == "base" else MINE), str(packages / f"{name}.pldn"), str(raw), str(W), str(H), str(steps), ",".join(map(str, frames))],
                       capture_output=True, text=True, env=env, timeout=600)
    if r.returncode: return None, (r.stderr or r.stdout)[-300:]
    px = np.fromfile(raw, np.uint8).reshape(len(frames), H, W, 4); raw.unlink()
    return px, None
bad = 0
for row in json.loads((packages / "list.json").read_text()):
    name, n = row["name"], row["frames"]
    if only and name not in only: continue
    if not n:  # a package that came later than the list's counts
        r = subprocess.run(["build/release/cpp/ir/pld-ir", "keys", str(packages / f"{name}.pldn"), "--steps", "1"], capture_output=True)
        n = len(r.stdout.splitlines())
        if not n: print(name, "has no frame count:", r.stderr[-200:]); bad = 1; continue
    for steps, places in shots:
        want = [a for a in arms if (name, steps, a) not in done]
        if not want: continue
        if time.time() > until: print("out of time before", name, steps); sys.exit(3)
        frames = sorted({min(n - 1, int(p * n)) for p in places})
        if validated and name in LIT: frames = [f for f in LIT[name]][:2 if steps == 1 else 1]
        base, why = draw(name, frames, steps, "base")
        with rows_at.open("a") as f:
            if base is None:
                print(name, steps, "not drawn:", why.strip().splitlines()[-1][:200] if why.strip() else "", flush=True)
                for a in want: f.write(json.dumps(dict(name=name, steps=steps, arm=a, refused=why)) + "\n")
                break
            for arm in want:
                px, why = draw(name, frames, steps, arm)
                if px is None:
                    bad = 1; print(name, steps, arm, "FAILED", why, flush=True); continue
                d = np.abs(px.astype(np.int16) - base).max(axis=3)
                hist = np.bincount(d.ravel(), minlength=2)
                worst = [[int(frames[k]), int(x), int(y), int(d[k, y, x]), base[k, y, x].tolist(), px[k, y, x].tolist()] for k, y, x in
                         zip(*np.unravel_index(np.argsort(d, axis=None)[::-1][:12], d.shape)) if d[k, y, x] > 1]
                got = dict(name=name, steps=steps, arm=arm, frames=frames, pixels=int(d.size), changed=int((d > 0).sum()), over1=int((d > 1).sum()),
                           most=int(d.max()), hist=hist[:80].tolist(), worst=worst)
                f.write(json.dumps(got) + "\n")
                if got["changed"]: print(f"{name:28} {steps} step {arm:12} changed {got['changed']:8} of {d.size}, over 1 code {got['over1']:6}, most {got['most']}", flush=True)
print("pictures done"); sys.exit(bad)
