"""Head 2's registration (V10, local): the camera on S14_P14Solve, read from the pinned release's
frames by the registered measurement. Writes registration.json and prints its SHA-256.

Frames are named by the author's call (its ordinal among the scene's play and wait calls, a cue
counted as the wait it makes), the offset inside it, and the absolute index at 30 fps. Manim's
PNG sequence writes a still wait once, so PNG index != absolute index; both are kept."""
import glob, hashlib, json, sys
import numpy as np
from scipy import ndimage
sys.path.insert(0, sys.argv[1])  # tests/parity of a checkout
import measure as M

ORANGE = (255, 134, 47)
PX = M.PIXEL
pngs = sorted(glob.glob("media/images/scenes/S14_P14Solve*.png"))
tl = json.load(open("timeline.json"))
# author-level calls: a wait logs its inner play(Wait) first; keep the wait
calls = []
for e in tl:
    if e["kind"] == "play" and e.get("names") == ["Wait"]:
        continue
    calls.append(e)
png, absf = 0, 0
index = []  # (call, offset, absolute, png)
for c, e in enumerate(calls):
    n = round(e["dt"] * 30)
    for k in range(n):
        index.append((c, k, absf + k, png + (k if e["kind"] == "play" else 0)))
    png += n if e["kind"] == "play" else 1
    absf += n
assert png == len(pngs), (png, len(pngs))
ZOOM_IN = next(c for c, e in enumerate(calls) if e["kind"] == "play" and e["names"] == ["_AnimationBuilder"])
WAIT, ZOOM_OUT = ZOOM_IN + 1, ZOOM_IN + 2
assert calls[WAIT]["kind"] == "wait" and calls[ZOOM_OUT]["names"] == ["_AnimationBuilder"]
FRAMES = [f for f in index if f[0] in (ZOOM_IN, ZOOM_OUT)]
FRAMES += [f for f in index if f[0] == WAIT and f[1] in (0, round(calls[WAIT]["dt"] * 30) - 1)]
FRAMES += [max((f for f in index if f[0] == ZOOM_IN - 1), key=lambda f: f[1])]  # still, before
FRAMES += [next(f for f in index if f[0] == ZOOM_OUT + 1 and f[1] == 0)]  # still, after
FRAMES.sort(key=lambda f: f[2])


def blobs(frame):
    cov = M.coverage(frame, ORANGE) > M.FLOOR
    lab, n = ndimage.label(cov, structure=np.ones((3, 3)))
    out = []
    for i in range(1, n + 1):
        ys, xs = np.nonzero(lab == i)
        out.append((ys.min(), ys.max(), xs.min(), xs.max()))
    return cov, out


def window(b, grow):  # pixel bounds -> unit window, grown by `grow` pixels
    y0, y1, x0, x1 = b
    return ((x0 - grow - 960) / M.PER_UNIT, (540 - (y1 + 1 + grow)) / M.PER_UNIT,
            (x1 + 1 + grow - 960) / M.PER_UNIT, (540 - (y0 - grow)) / M.PER_UNIT)


def inside(b, grow):
    y0, y1, x0, x1 = b
    return y0 - grow >= 0 and x0 - grow >= 0 and y1 + grow < M.HEIGHT and x1 + grow < M.WIDTH


reg = []
for call, off, ab, p in FRAMES:
    frame = M.read_png(pngs[p])
    cov, bl = blobs(frame)
    qs = []
    if bl:
        top = min(bl, key=lambda b: b[0])  # the corner dot (0, 3) is the highest orange ink
        others = [b for b in bl if b is not top]
        clear = all(b[0] > top[1] + 12 or b[1] < top[0] - 12 or b[2] > top[3] + 12 or b[3] < top[2] - 12 for b in others)
        if inside(top, 12) and clear:
            w = window(top, 6)
            r = M.read(frame, ORANGE, window=w)
            if r is not None:
                qs.append({"name": "corner dot", "colour": ORANGE, "window": [round(v, 6) for v in w],
                           "manim": {k: round(float(r[k]), 6) for k in ("x", "y", "width", "height")}})
        if len(bl) == 3 and all(inside(b, 6) for b in bl):
            r = M.read(frame, ORANGE)
            qs.append({"name": "three dots", "colour": ORANGE, "window": None,
                       "manim": {k: round(float(r[k]), 6) for k in ("x", "y", "width", "height")}})
    reg.append({"call": call, "offset": off, "absolute": ab, "png": p, "quantities": qs})
doc = {"scene": "amc10-u2c08-functions-graphs/scenes.py:S14_P14Solve", "manim": "0.20.1", "fps": 30,
       "size": [1920, 1080], "calls": {"zoom in": ZOOM_IN, "wait": WAIT, "zoom out": ZOOM_OUT},
       "frames": reg}
data = json.dumps(doc, indent=1, sort_keys=True).encode()
open("registration.json", "wb").write(data)
n1 = sum(1 for f in reg for q in f["quantities"] if q["name"] == "corner dot")
n3 = sum(1 for f in reg for q in f["quantities"] if q["name"] == "three dots")
print(f"frames {len(reg)}; corner dot read in {n1}; three dots in {n3}; none in {sum(1 for f in reg if not f['quantities'])}")
print("sha256", hashlib.sha256(data).hexdigest())
