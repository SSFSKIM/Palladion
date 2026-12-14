"""E6 release side (MacBook, CPU only): Manim CE 0.20.1's own raster (Cairo, 1920x1080) of Create(plot, linear) at
alpha = j/240, read by tests/parity/measure.py (A3's registered procedure): the white ink's box, whole and in the
window about the end that the engine side used.
    ~/.local/share/palladion-spikes/s2/venv/bin/python -I e6_release.py <tests/parity dir> <e6b_engine.json> <out.json>"""
import json, sys
import numpy as np
sys.path.insert(0, sys.argv[1])
import measure
import manim
from manim import Axes, Camera, Create, WHITE, config, linear
assert manim.__version__ == "0.20.1"
config.pixel_width, config.pixel_height, config.frame_height, config.frame_width = 1920, 1080, 8.0, 8.0 * 16 / 9
config.background_color = "#000000"
HALF_PI = float(np.pi / 2)

def foundation_axes():
    ax = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    return ax.shift((-3.6, -0.55, 0.0))

CASES = {
    "sin": (Axes, np.sin, dict(x_range=[-3.0, 3.0])),
    "x2": (foundation_axes, lambda x: x * x, dict(x_range=[0, 2])),
    "exp": (Axes, np.exp, dict(x_range=[-3.0, 1.3])),
    "sin_short": (Axes, np.sin, dict(x_range=[-3.0, 2.995])),
    "tan_breaks": (Axes, np.tan, dict(x_range=[-3.0, 3.0], discontinuities=[-HALF_PI, HALF_PI])),
    "tan_traced_only": (Axes, np.tan, dict(x_range=[-3.0, 3.0])),
    "inv_break": (Axes, lambda x: 1 / x, dict(x_range=[-3.0, 3.0], discontinuities=[0.0])),
}
engine = json.load(open(sys.argv[2]))
out = {}
def reading(frame, window=None):
    r = measure.read(frame, "white", window)
    return None if r is None else {k: r[k] for k in ("x", "y", "width", "height")}
for name, (mk, fn, kw) in CASES.items():
    ax = mk(); g = ax.plot(fn, color=WHITE, **kw)
    anim = Create(g, rate_func=linear); anim.begin()
    out[name] = {}
    for j, fr in engine[name]["frames"].items():
        anim.interpolate(fr["alpha"])
        cam = Camera(); cam.reset(); cam.capture_mobjects([g])
        img = np.asarray(cam.get_image().convert("RGB"), dtype=np.uint8)
        out[name][j] = dict(whole=reading(img), end=reading(img, tuple(fr["window"])) if fr["window"] else None,
                            ink=int((img.max(2) > 127).sum()))
    anim.finish()
    print(name, len(out[name]), "frames")
json.dump(out, open(sys.argv[3], "w"))
