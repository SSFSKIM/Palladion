"""Golden: Manim CE 0.20.1's reveals (`Create`, `Uncreate`, `Write`, `Unwrite`,
`DrawBorderThenFill`) of typeset subjects, frame by frame (C3 V5, task 14): an equation, a
part of one, a group of parts, a text, a letter of one.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_typeset_reveals.py

Needs LaTeX and dvisvgm (`MathTex`) and Pango (`Text`), as the pinned release uses them.
The glyphs' outlines are the two typesetters' own and are not compared; what a reveal
decides is. Each case records, for the play of `play` (a program of
`tests/parity/programs.py`, `subject` the mobject revealed), its run time, rate function
and lag ratio as executed, and:

- `owner_x`: the centre's x, before the play, of each drawn member of the whole
  equation or text the subject is taken from (`owner`, the program's first name), in its
  family's order: which glyph each is, by position (the two typesetters' glyphs are
  matched by the order of their centres);
- `units`: for each of the subject's drawn members, in its family's order before the
  play, its index in the owner's (`Write(reverse=True)` inverts the family at `begin()`,
  after this is read: the order it reveals them in shows in `bounds`);
- `bounds`: (frames + 1) x units x 2, the proportions `(a, b)` of Manim's last
  `pointwise_become_partial` of the member in that frame, `(0, 1)` where none was made
  (`DrawBorderThenFill`'s second half interpolates the whole outline);
- `style`: (frames + 1) x units x 9, fill RGBA, stroke RGBA and stroke width as Manim
  holds them after the frame;
- `present`: for each of the owner's drawn members, whether it is in the scene's family
  `before` the play, `during` it (frames x members, after each frame) and `after` it.

Frame k < frames is Manim's `interpolate(k / frames)` after `begin()`; frame `frames` is
what `finish()`, `clean_up_from_scene` and the scene's updaters leave.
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


def case(name, frames, steps, cls, subject, add=False, add_owner=False, **kw):
    """`add`: the subject on the scene before the play; `add_owner`: the whole equation
    or text."""
    return dict(name=name, frames=frames, subject=subject, add=add, add_owner=add_owner,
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
    case("Create a part of two glyphs, the equation on screen", 30, EQ + [["let", "p", "eq", "__getitem__", [0]]],
         "Create", "p", add_owner=True),
    case("Write a group of two parts", 30,
         EQ + [["let", "p", "eq", "__getitem__", [0]], ["let", "q", "eq", "__getitem__", [2]],
               ["new", "g", "VGroup", "$p", "$q"]], "Write", "g"),
    case("Write a text of 21 letters: 2 s, lag 4/21", 60, TEXT, "Write", "t"),
    case("Create a letter of a text", 30, TEXT + [["let", "l", "t", "__getitem__", [3]]], "Create", "l"),
    case("DrawBorderThenFill of a text", 60, TEXT, "DrawBorderThenFill", "t"),
    # Manim's recursive invert reverses a shared part's list once per visit: twice here.
    case("Write reversed of a part shared by two groups: inverted twice, as it began", 30,
         [["new", "eq", "MathTex", "xy"], ["let", "p", "eq", "__getitem__", [0]], ["new", "a", "VGroup", "$p"],
          ["new", "b", "VGroup", "$p"], ["new", "g", "VGroup", "$a", "$b"]], "Write", "g", add_owner=True,
         reverse=True, remover=False),
]


def record(name: str, frames: int, steps: list, subject: str, add: bool, add_owner: bool) -> dict:
    objs = run_program(steps, Namespace(), manim.ManimColor, lambda step, v: None)
    anim, mob, owner = objs["w"], objs[subject], objs[steps[0][1]]
    times = np.arange(0, anim.run_time, 1 / FPS)
    if len(times) != frames:
        sys.exit(f"{name}: {len(times)} frames, not {frames}")
    glyphs = owner.family_members_with_points()
    where = {id(u): i for i, u in enumerate(glyphs)}
    units = anim.mobject.family_members_with_points()
    calls: dict = {}
    partial = manim.VMobject.pointwise_become_partial

    def logged(self, vmobject, a, b):
        calls[id(self)] = (float(a), float(b))
        return partial(self, vmobject, a, b)

    scene = manim.Scene()

    def present() -> list:
        family = {id(x) for x in scene.get_mobject_family_members()}
        return [id(u) in family for u in glyphs]

    def sample() -> None:
        bounds.append([calls.get(id(u), (0.0, 1.0)) for u in units])
        style.append([style_of(u) for u in units])

    manim.VMobject.pointwise_become_partial = logged
    try:
        if add_owner:
            scene.add(owner)
        if add:
            scene.add(mob)
        before = present()
        owner_x = [float(u.get_center()[0]) for u in glyphs]  # where they stand before the play edits them
        scene.add_mobjects_from_animations([anim])
        anim._setup_scene(scene)
        anim.begin()
        bounds, style, during = [], [], []
        for t in times:
            calls.clear()
            anim.interpolate(t / anim.run_time)
            sample()
            during.append(present())
        calls.clear()
        anim.finish()
        anim.clean_up_from_scene(scene)
        scene.update_mobjects(0)
        sample()
        after = present()
    finally:
        manim.VMobject.pointwise_become_partial = partial
    return {"name": name, "steps": steps, "subject": subject, "add": add, "add_owner": add_owner, "fps": FPS,
            "frames": frames, "run_time": float(anim.run_time), "rate_func": anim.rate_func.__name__,
            "lag_ratio": float(anim.lag_ratio), "owner_x": owner_x,
            "units": [where[id(u)] for u in units], "bounds": f64(np.array(bounds)), "style": f64(np.array(style)),
            "present": {"before": before, "during": during, "after": after}}


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        out = write("v5_typeset_reveals", [record(**c) for c in CASES], __file__)
    print(f"{out.name}: {len(CASES)} cases, {out.stat().st_size} bytes")
