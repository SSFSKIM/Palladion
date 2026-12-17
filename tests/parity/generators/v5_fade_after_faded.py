"""Golden: Manim CE 0.20.1's FadeIn after a FadeOut that left its subject faded (C3 V5).

    <pinned 0.20.1 venv>/bin/python -I tests/parity/generators/v5_fade_after_faded.py

A subject on the scene plays a reversed linear FadeOut (its clean-up's `interpolate(0)`
leaves it faded, fading.py:190-192), then a FadeIn, each of 30 frames. Each case records each
drawn member's fill alpha after the FadeOut's clean-up and after the FadeIn's, and whether
the subject is on the scene then.
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _golden import write  # noqa: E402
from manim.utils import rate_functions as rf  # noqa: E402

FRAMES = 30


def play(scene, anim) -> None:
    scene.add_mobjects_from_animations([anim])
    anim._setup_scene(scene)
    anim.begin()
    for k in range(FRAMES):
        anim.interpolate(k / FRAMES)
    anim.finish()
    anim.clean_up_from_scene(scene)
    scene.update_mobjects(0)


def record(kind: str, lag: float) -> dict:
    scene = manim.Scene()
    m = manim.Square(fill_opacity=1.0) if kind == "Square" else manim.Text("ab")
    scene.add(m)

    def alphas():
        return [float(u.get_fill_opacity()) for u in m.family_members_with_points()]

    play(scene, manim.FadeOut(m, lag_ratio=lag, rate_func=rf.linear, reverse_rate_function=True))
    out, out_on = alphas(), m in scene.mobjects
    play(scene, manim.FadeIn(m, lag_ratio=lag))
    return {"name": f"{kind}, lag {lag}", "subject": kind, "lag_ratio": lag, "frames": FRAMES,
            "after_fade_out": out, "on_after_fade_out": out_on, "after_fade_in": alphas(),
            "on_after_fade_in": m in scene.mobjects}


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        cases = [record(k, lag) for k in ("Square", "Text") for lag in (0.0, 0.5)]
        out = write("v5_fade_after_faded", cases, __file__)
    for c in cases:
        print(c["name"], c["after_fade_out"], c["after_fade_in"], c["on_after_fade_in"])
