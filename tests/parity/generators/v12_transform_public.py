"""Manim CE 0.20.1: public Transform spellings on a planar arc.

Run with the pinned Python: python -I tests/parity/generators/v12_transform_public.py
For each one-second play record every rendered frame at 8 fps and the state
left by cleanup. The copy play draws the target backwards; the replacement
play switches from the source to the target at cleanup. The builder sets
path_arc on its built animation, not on the method called on the target.
"""

import math
import sys
import tempfile
from pathlib import Path

import manim as M
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from _v5 import f64, style_of, write  # noqa: E402

FPS = 8
ANGLES = (math.pi / 2, -math.pi / 2, math.pi / 3, -math.pi / 3)


def record(kind, angle):
    a = M.Square(side_length=1.2, fill_opacity=0.4).shift(2 * M.LEFT)
    b = M.Square(side_length=0.8, fill_opacity=0.9).shift(2 * M.RIGHT + M.UP).set_color(M.YELLOW)
    scene = M.Scene()
    scene.add(a)
    kwargs = dict(path_arc=angle, rate_func=M.linear)
    if kind == "move_to":
        play = a.animate(**kwargs).move_to(b.get_center()).set_color(M.YELLOW)
    elif kind == "become":
        play = a.animate(**kwargs).become(b)
    elif kind == "change_shape":
        play = a.animate(**kwargs).become(M.Circle(radius=0.75).shift(M.UP))
    elif kind in ("MoveToTarget", "Restore"):
        if kind == "MoveToTarget":
            a.generate_target()
            play, target = M.MoveToTarget(a, **kwargs), a.target
        else:
            a.save_state()
            play, target = M.Restore(a, **kwargs), a.saved_state
        # Neither animation snapshots the endpoint at construction.
        target.shift(3 * M.RIGHT).set_fill(opacity=0.8)
    else:
        play = getattr(M, kind)(a, b, **kwargs)

    animation = M.animation.animation.prepare_animation(play)
    scene.add_mobjects_from_animations([animation])
    animation._setup_scene(scene)
    animation.begin()
    points, paint = [], []

    def sample(mob):
        points.append(mob.points.copy())
        paint.append(style_of(mob))

    for k in range(FPS):
        dt = 1 / FPS if k else 0
        animation.update_mobjects(dt)
        animation.interpolate(k / FPS)
        scene.update_mobjects(dt)
        sample(animation.mobject)
    animation.finish()
    animation.clean_up_from_scene(scene)
    scene.update_mobjects(0)
    held = b if kind in ("TransformFromCopy", "ReplacementTransform") else a
    assert held in scene.mobjects
    sample(held)
    return dict(kind=kind, angle=angle, fps=FPS, points=f64(np.asarray(points)), paint=f64(paint))


def pose_replacements():
    """The handle left by clean-up is not observable in the points and paint rows."""
    def run(cls, remedy):
        scene, a = M.Scene(), M.Square()
        if cls is M.MoveToTarget:
            pose = a.generate_target().shift(M.RIGHT)
        else:
            a.save_state().shift(M.RIGHT)
            pose = a.saved_state
        scene.add(a)
        play = (M.ReplacementTransform(a, pose) if remedy else
                cls(a, replace_mobject_with_target_in_scene=True))
        play.begin()
        samples = []
        for k in range(FPS):
            play.interpolate(k / FPS)
            samples.append(a.points.copy())
        play.finish()
        play.clean_up_from_scene(scene)
        held, = scene.mobjects
        print(cls.__name__, "remedy" if remedy else "replace=True", "pose" if held is pose else "copy")
        assert held is play.target_mobject and held is not a
        assert (held is pose) == (remedy or cls is M.MoveToTarget)
        return [*samples, held.points.copy()]

    for cls in (M.MoveToTarget, M.Restore):
        np.testing.assert_allclose(run(cls, False), run(cls, True), atol=1e-9)


def default_target():
    """Probe the optional target separately; do not infer support from the signature."""
    a = M.Square()
    anim = M.Transform(a)
    try:
        anim.begin()
        anim.finish()
    except Exception as error:
        print("Transform(square):", type(error).__name__, str(error))
    else:
        print("Transform(square):", [m.points.shape for m in a.family_members_with_points()])


if __name__ == "__main__":
    assert M.__version__ == "0.20.1"
    with tempfile.TemporaryDirectory() as media, M.tempconfig(
            {"frame_rate": FPS, "media_dir": media, "dry_run": True, "verbosity": "ERROR"}):
        default_target()
        pose_replacements()
        cases = [record(kind, angle)
                 for kind in ("Transform", "ReplacementTransform", "TransformFromCopy", "become", "move_to")
                 for angle in ANGLES]
        cases.extend(record(kind, 0.0) for kind in ("change_shape", "Transform", "MoveToTarget", "Restore"))
        print(write("v12_transform_public", cases, __file__))
