"""Render the persistent-display gate in Manim CE 0.20.1.

Run with the release's Python: python -I transform_display.py OUT.jsonl
Each line holds one Cairo RGB frame (row-major uint8, zlib then base64) and
the source's control points and paint at that instant. The final line holds
the frame count and the source as each play left it. The SDK runs the same
sequence through `plays`; in particular the second morph must start from
eight curves, not the three of a freshly constructed triangle.
"""

import base64
import json
import sys
import tempfile
import zlib
from pathlib import Path

FPS = 30
WIDTH, HEIGHT = 1920, 1080


def plays(api, source):
    yield api.Write(source, run_time=1)
    yield api.Transform(source, api.Triangle())
    yield api.Indicate(source)
    yield api.Transform(source, api.Square())


def record(path):
    import manim
    import numpy as np

    if manim.__version__ != "0.20.1":
        raise RuntimeError(f"expected Manim CE 0.20.1, found {manim.__version__}")

    def state(source):
        return [{"points": member.points.tolist(), "fill": member.fill_rgbas.tolist(),
                 "stroke": member.stroke_rgbas.tolist(), "width": float(member.stroke_width)}
                for member in source.family_members_with_points()]

    class Display(manim.Scene):
        def construct(self):
            source = manim.Circle()
            real = self.renderer.render
            count = 0
            held = []

            def render(scene, time, moving):
                nonlocal count
                real(scene, time, moving)
                rgb = np.asarray(self.renderer.get_frame())[:, :, :3]
                assert rgb.dtype == np.uint8 and rgb.shape == (HEIGHT, WIDTH, 3)
                row = {"frame": count, "source": state(source),
                       "rgb": base64.b64encode(zlib.compress(rgb.tobytes())).decode("ascii")}
                print(json.dumps(row, allow_nan=False), file=out)
                count += 1

            self.renderer.render = render
            try:
                for animation in plays(manim, source):
                    self.play(animation)
                    held.append({"end": count, "source": state(source)})
            finally:
                self.renderer.render = real
            assert [h["end"] for h in held] == [30, 60, 90, 120], held
            print(json.dumps({"manim": manim.__version__, "frames": count, "fps": FPS,
                              "width": WIDTH, "height": HEIGHT, "held": held}), file=out)

    with Path(path).open("w") as out, tempfile.TemporaryDirectory() as media, manim.tempconfig({
            "frame_rate": FPS, "pixel_width": WIDTH, "pixel_height": HEIGHT, "dry_run": True,
            "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        Display().render()


if __name__ == "__main__":
    record(sys.argv[1])
