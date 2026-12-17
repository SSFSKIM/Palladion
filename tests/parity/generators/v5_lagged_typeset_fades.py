"""Golden: Manim CE 0.20.1's lagged fades of groups that hold texts and equations, member
by member and frame by frame (C3 V5).

    <pinned 0.20.1 venv>/bin/python -I tests/parity/generators/v5_lagged_typeset_fades.py [text]

Needs Pango (`Text`) and, for the cases with a `MathTex`, LaTeX and dvisvgm; `text` makes
only the cases without an equation (a check on a release without TeX: the golden is
written from all of them). The glyphs' outlines are the two typesetters' own and are not
compared; what the lag decides is. Each case records, for the play of `f` (a program of
`tests/parity/programs.py`; `subject`, what it fades), its run time, rate function and lag
ratio as executed, and:

- `owners`: for each of the subject's drawn members (`family_members_with_points()`, the
  units the release's lag staggers, animation.py:284 and transform.py:239), in its family's
  order, the name of the program's object it belongs to: a text or an equation for each of
  its glyph paths (the typeset itself has no points), else the shape itself;
- `x`: each member's centre's x before the play (a typeset's glyphs are matched by the
  order of their centres);
- `style`: (frames + 1) x members x 9, fill RGBA, stroke RGBA and stroke width as Manim
  holds them after the frame;
- `after`: whether each member is in the scene's family after the play's clean-up.

Frame k < frames is Manim's `interpolate(k / frames)` after `begin()`; frame `frames` is
what `finish()`, `clean_up_from_scene` and the scene's updaters leave (`add_after`: the
names added again after the clean-up, before it is recorded).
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

GREY = {"color": "#888888"}
BODY = [[0.0, 0.0, 0.0], [0.6, 0.0, 0.0], [0.6, 0.25, 0.0], [0.25, 0.25, 0.0], [0.25, 0.9, 0.0], [0.0, 0.9, 0.0]]
SHOE = [[0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [1.0, 0.25, 0.0], [0.6, 0.4, 0.0], [0.0, 0.5, 0.0]]


def icon(name: str, corners: list, word: str) -> list:
    """The owner's icon (S10_Inverse's `sock_icon`/`shoe_icon`): a filled polygon and its word below."""
    return [["new", f"{name}_body", "Polygon", *corners, {"fill_opacity": 0.6, "stroke_width": 3}],
            ["do", f"{name}_body", "set_fill", [GREY]],
            ["new", f"{name}_word", "Text", word, {"font_size": 24}],
            ["do", f"{name}_word", "next_to", ["$" + f"{name}_body", [0.0, -1.0, 0.0]], {"buff": 0.1}],
            ["new", name, "VGroup", f"${name}_body", f"${name}_word"]]


def group(*names) -> list:
    return [["new", "g", "VGroup", *[f"${n}" for n in names]], ["do", "g", "arrange", [[1.0, 0.0, 0.0]], {"buff": 0.3}]]


S10_TEXT = [["new", "on", "Text", "on:", {"font_size": 30}]] + icon("sock", BODY, "sock") + icon("shoe", SHOE, "shoe")
S10 = S10_TEXT + [["new", "to", "MathTex", r"\to"]]


def case(name, frames, steps, cls, subject, tex, add=False, add_after=False, **kw):
    """`tex`: whether the program typesets an equation (needs LaTeX)."""
    kw.setdefault("run_time", frames / FPS)
    return dict(name=name, frames=frames, subject=subject, tex=tex, add=add, add_after=add_after,
                steps=steps + [["new", "f", cls, f"${subject}", kw]])


CASES = [
    case("FadeIn of the owner's S10 group, lag 0.3: each letter a member", 42, S10 + group("on", "sock", "to", "shoe"),
         "FadeIn", "g", True, lag_ratio=0.3),
    case("FadeIn of S10's text and icons, lag 0.3", 42, S10_TEXT + group("on", "sock", "shoe"), "FadeIn", "g", False,
         lag_ratio=0.3),
    case("FadeIn of a text and an equation, lag 0.5", 30,
         [["new", "t", "Text", "on:"], ["new", "eq", "MathTex", "abc"]] + group("t", "eq"), "FadeIn", "g", True,
         lag_ratio=0.5),
    case("FadeIn of a text with spaces, lag 0.4: a space is no member", 30, [["new", "t", "Text", "a b  c"]],
         "FadeIn", "t", False, lag_ratio=0.4),
    case("FadeOut of S10's text and icons, lag 0.3, linear, reversed, added again", 42,
         S10_TEXT + group("on", "sock", "shoe") + [["new", "lin", "rate_linear"]], "FadeOut", "g", False, add=True,
         add_after=True, lag_ratio=0.3, rate_func="$lin", reverse_rate_function=True),
]


def owners_of(objs: dict, units: list) -> list:
    """The program's name each drawn member belongs to: a typeset's for its glyph paths, else its own."""
    out = {}
    for name, obj in objs.items():
        if isinstance(obj, (manim.Text, manim.MathTex)):
            for m in obj.family_members_with_points():
                out[id(m)] = name
    for name, obj in objs.items():
        if isinstance(obj, manim.VMobject) and not isinstance(obj, (manim.Text, manim.MathTex, manim.VGroup)):
            out.setdefault(id(obj), name)
    return [out[id(u)] for u in units]


def record(name: str, frames: int, steps: list, subject: str, tex: bool, add: bool, add_after: bool) -> dict:
    objs = run_program(steps, Namespace(), manim.ManimColor, lambda step, v: None)
    anim, mob = objs["f"], objs[subject]
    times = np.arange(0, anim.run_time, 1 / FPS)
    if len(times) != frames:
        sys.exit(f"{name}: {len(times)} frames, not {frames}")
    units = mob.family_members_with_points()
    owners = owners_of(objs, units)
    x = [float(u.get_center()[0]) for u in units]
    scene = manim.Scene()
    if add:
        scene.add(mob)
    scene.add_mobjects_from_animations([anim])
    anim._setup_scene(scene)
    anim.begin()
    style = []
    for t in times:
        anim.interpolate(t / anim.run_time)
        style.append([style_of(u) for u in units])
    anim.finish()
    anim.clean_up_from_scene(scene)
    if add_after:
        scene.add(mob)
    scene.update_mobjects(0)
    style.append([style_of(u) for u in units])
    family = {id(m) for m in scene.get_mobject_family_members()}
    return {"name": name, "steps": steps, "subject": subject, "tex": tex, "add": add, "add_after": add_after,
            "fps": FPS, "frames": frames, "run_time": float(anim.run_time), "rate_func": anim.rate_func.__name__,
            "lag_ratio": float(anim.lag_ratio), "owners": owners, "x": x, "style": f64(np.array(style)),
            "after": [id(u) in family for u in units]}


if __name__ == "__main__":
    text_only = sys.argv[1:] == ["text"]
    cases = [c for c in CASES if not (text_only and c["tex"])]
    with tempfile.TemporaryDirectory() as media:
        manim.config.media_dir = media
        if text_only:
            for c in cases:
                r = record(**c)
                print(r["name"], len(r["owners"]), r["owners"])
            sys.exit(0)
        out = write("v5_lagged_typeset_fades", [record(**c) for c in cases], __file__)
    print(f"{out.name}: {len(cases)} cases, {out.stat().st_size} bytes")
