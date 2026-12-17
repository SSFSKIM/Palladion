"""The S09-like cloud through the pinned release (Manim CE 0.20.1), recording per drawn frame each dot's
(x, y, opacity) and the trackers, plus each wait's and play's frame count (#11's smoke): the golden of C3 V5's
M1b (`python/palladion/animation/tests/test_bake_served.py`, which skips while it is missing). The scene's state
and step are `cloud_common.py`'s, shared with the SDK's scene. Runs under the pinned release's venv, never in a
test: <venv>/bin/python -I tests/parity/generators/m1b_cloud.py [OUT.jsonl [EXTRA_WAIT]], by default
tests/parity/goldens/m1b_cloud.jsonl (whose first line, its provenance, is added by hand: the release, this path
and the run's sha256). With EXTRA_WAIT (seconds; m1b_cloud_wait065.jsonl is 0.65), one more wait of that length
closes the timeline: a length that is not a whole number of frames, whose count tells a played wait
(len(arange(0, d, 1/fps))) from a frozen one (int(d*fps)). The last line, the counts, also holds `plays`: what the
release played and called as it ran the scene, read off its own objects (tests/parity/generators/_ce_plays.py),
records the served-read admission is derived from."""

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "python" / "palladion" / "animation" / "tests" / "m1b"))

import cloud_common as K  # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parent))
from _ce_plays import recording  # noqa: E402
from manim import Dot, Scene, ValueTracker, VGroup, config  # noqa: E402

OUT = open(sys.argv[1] if len(sys.argv) > 1 else ROOT / "tests" / "parity" / "goldens" / "m1b_cloud.jsonl", "w")
EXTRA = float(sys.argv[2]) if len(sys.argv) > 2 else None


class Cloud(Scene):
    def construct(self):
        b, f = ValueTracker(K.B0), ValueTracker(K.F_START)
        dots = [Dot((K.X0, K.Y0 + K.DY * (i - (K.N - 1) / 2), 0.0)) for i in range(K.N)]
        for d in dots:
            d.set_opacity(0.0)
        cloud = VGroup(*dots)
        state = K.new_state()

        def emit(m, dt):
            for d, (x, y, o) in zip(m, K.step(state, b.get_value(), f.get_value(), dt), strict=True):
                d.move_to((x, y, 0.0))
                d.set_opacity(o)

        cloud.add_updater(emit)
        self.add(cloud)
        orig = self.renderer.render
        k = [0]

        def rec(scene, t, moving):
            OUT.write(json.dumps({"frame": k[0], "b": float(b.get_value()), "f": float(f.get_value()),
                                  "dots": [[float(d.get_x()), float(d.get_y()), float(d.get_fill_opacity())]
                                           for d in dots]}) + "\n")
            k[0] += 1
            return orig(scene, t, moving)

        self.renderer.render = rec
        marks = []
        for what, fn in (("wait1", lambda: self.wait(K.WAIT1)),
                         ("ramp_b", lambda: self.play(b.animate.set_value(K.B1), run_time=K.RAMP_B)),
                         ("ramp_f", lambda: self.play(f.animate.set_value(K.F_END), run_time=K.RAMP_F)),
                         ("wait2", lambda: self.wait(K.WAIT2)),
                         *((("extra", lambda: self.wait(EXTRA)),) if EXTRA is not None else ())):
            k0 = k[0]
            fn()
            marks.append({"item": what, "frames": k[0] - k0})
        OUT.write(json.dumps({"counts": marks, "plays": self.plays}) + "\n")


if __name__ == "__main__":
    config.dry_run = True
    config.disable_caching = True
    config.verbosity = "ERROR"
    config.progress_bar = "none"
    config.frame_rate = K.FPS
    scene = Cloud()
    with recording(scene) as scene.plays:
        scene.render()
    OUT.close()
