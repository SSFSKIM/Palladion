"""Golden: Manim CE 0.20.1's reveals (`Create`, `Uncreate`, `Write`, `Unwrite`,
`DrawBorderThenFill`) of typeset subjects, frame by frame (C3 V5, task 14): an equation, a
part of one, a group of parts, a text, a letter of one.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_typeset_reveals.py

Needs LaTeX and dvisvgm (`MathTex`) and Pango (`Text`), as the pinned release uses them.
The glyphs' outlines are the two typesetters' own and are not compared; what a reveal
decides is. Each case records, for the play of `play` (a program of
`tests/parity/programs.py`, `subject` the mobject revealed), its run time, rate function
and lag ratio as executed, and for each of Manim's drawn members, in the family's order
before the play (`Write(reverse=True)` inverts the family at `begin()`, after this is
read: the order it reveals them in shows in `bounds`):

- `centre_x`: the member's centre's x before the play (which glyph it is, by position:
  the two typesetters' glyphs are matched by the order of their centres);
- `bounds`: frames x members x 2, the proportions `(a, b)` of Manim's last
  `pointwise_become_partial` of the member in that frame, `(0, 1)` where none was made
  (`DrawBorderThenFill`'s second half interpolates the whole outline);
- `style`: frames x members x 9, fill RGBA, stroke RGBA and stroke width as Manim holds
  them after the frame.

Frame k is Manim's `interpolate(k / frames)` after `begin()`.
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402
from _v5 import FPS, Namespace, style_of  # noqa: E402
from programs import run as run_program  # noqa: E402

RED = {"color": "#FC6255"}
EQ = [["new", "eq", "MathTex", "xy", "+", "z"]]
EQ3 = [["new", "eq", "MathTex", "x", "+", "y"]]
TEXT = [["new", "t", "Text", "abcdeghjkmnopqrstuvwx"]]  # 21 letters, no ligature, no space


def case(name, frames, steps, cls, subject, add=False, **kw):
    return dict(name=name, frames=frames, subject=subject, add=add,
                steps=steps + [["new", "w", cls, f"${subject}", kw]])


CASES = [
    case("Create an equation: one glyph after another", 30, EQ, "Create", "eq"),
    case("Uncreate an equation", 30, EQ, "Uncreate", "eq", add=True),
    case("Write an equation of three glyphs: 1 s, lag 0.2", 30, EQ3, "Write", "eq"),
    case("Write an equation reversed: the last glyph first", 30, EQ, "Write", "eq", add=True, reverse=True),
    case("Unwrite an equation", 30, EQ, "Unwrite", "eq", add=True),
    case("DrawBorderThenFill of an equation in red: outlined in its colour", 60,
         [["new", "eq", "MathTex", "x", "+", "y", {"color": RED}]], "DrawBorderThenFill", "eq"),
    case("DrawBorderThenFill of an equation filled red: outlined in its white stroke", 60,
         EQ3 + [["do", "eq", "set_fill", [RED]]], "DrawBorderThenFill", "eq"),
    case("Create a part of two glyphs", 30, EQ + [["let", "p", "eq", "__getitem__", [0]]], "Create", "p"),
    case("Write a group of two parts", 30,
         EQ + [["let", "p", "eq", "__getitem__", [0]], ["let", "q", "eq", "__getitem__", [2]],
               ["new", "g", "VGroup", "$p", "$q"]], "Write", "g"),
    case("Write a text of 21 letters: 2 s, lag 4/21", 60, TEXT, "Write", "t"),
    case("Create a letter of a text", 30, TEXT + [["let", "l", "t", "__getitem__", [3]]], "Create", "l"),
    case("DrawBorderThenFill of a text", 60, TEXT, "DrawBorderThenFill", "t"),
]


def record(name: str, frames: int, steps: list, subject: str, add: bool) -> dict:
    objs = run_program(steps, Namespace(), manim.ManimColor, lambda step, v: None)
    anim, mob = objs["w"], objs[subject]
    times = np.arange(0, anim.run_time, 1 / FPS)
    if len(times) != frames:
        sys.exit(f"{name}: {len(times)} frames, not {frames}")
    units = anim.mobject.family_members_with_points()
    index = {id(u): i for i, u in enumerate(units)}
    centre_x = [float(u.get_center()[0]) for u in units]
    calls: dict = {}
    partial = manim.VMobject.pointwise_become_partial

    def logged(self, vmobject, a, b):
        if id(self) in index:
            calls[id(self)] = (float(a), float(b))
        return partial(self, vmobject, a, b)

    manim.VMobject.pointwise_become_partial = logged
    try:
        scene = manim.Scene()
        if add:
            scene.add(mob)
        scene.add_mobjects_from_animations([anim])
        anim._setup_scene(scene)
        anim.begin()
        bounds, style = [], []
        for t in times:
            calls.clear()
            anim.interpolate(t / anim.run_time)
            bounds.append([calls.get(id(u), (0.0, 1.0)) for u in units])
            style.append([style_of(u) for u in units])
    finally:
        manim.VMobject.pointwise_become_partial = partial
    return {"name": name, "steps": steps, "subject": subject, "add": add, "fps": FPS, "frames": frames,
            "run_time": float(anim.run_time), "rate_func": anim.rate_func.__name__, "lag_ratio": float(anim.lag_ratio),
            "members": len(units), "centre_x": centre_x, "bounds": f64(np.array(bounds)), "style": f64(np.array(style))}


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        out = write("v5_typeset_reveals", [record(**c) for c in CASES], __file__)
    print(f"{out.name}: {len(CASES)} cases, {out.stat().st_size} bytes")
