"""What the pinned release does with each authoring-grid cell (C3 composite, V10's grid in
tests/parity/authoring/), made offline with Manim CE 0.20.1.

Run with the pinned release's interpreter, never as a test:
    <manim venv>/bin/python -I tests/parity/generators/v10_authoring.py
For every animation class the release exports (an `Animation` subclass, less the wrappers the
grid excludes for taking no subject) and every subject kind of the grid, it plays the cell's
scene as the grid composes it (`authoring_cells.scene_for`: the same subjects, the same call by
the release's signature, the subject added first unless the class introduces it, a transform's
target apart from its source) and plays what the grid plays, the animation then a half-second
wait in one play (`Succession(animation, Wait(0.5))`), with the release's `dry_run`, which runs
every animation's begin, every frame's interpolation and the finish, and writes no frame. A case
records "ok" or the type of the exception the release raised, and for "ok", `changes`: whether
anything drawn (each member's points, fill, stroke and stroke width, over everything on screen)
differs between before the play, any frame of it, and after it. It writes
tests/parity/goldens/v10_authoring.json.

The subjects are the grid's, in the release's terms; a layout container, which the release has
none of, is its arrangement of the same two shapes (`VGroup(...).arrange`), and a surface is
its `Surface` over the same parameter square.
"""

import contextlib
import io
import pathlib
import sys
import tempfile

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tests/parity/generators")]

import manim  # noqa: E402
from manim import *  # noqa: E402,F401,F403
from manim import tempconfig  # noqa: E402

import _golden  # noqa: E402

assert manim.__version__ == "0.20.1", manim.__version__
GENERATOR = "tests/parity/generators/v10_authoring.py"

# authoring_cells.py's, which the grid's test holds this golden to: its classes, kinds, calls.
WRAPPERS = {"Animation", "AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession", "ChangeSpeed",
            "TransformAnimations", "TransformMatchingAbstractBase", "Wait"}
KINDS = ("arrow", "axes", "brace", "dashed", "equation", "graph", "group", "group with text", "layout", "letter",
         "number", "part", "shape", "surface", "table", "text")
TWO_SUBJECTS = {"ReplacementTransform", "Transform", "TransformFromCopy", "TransformMatchingTex",
                "TransformMatchingShapes", "FadeTransform", "FadeTransformPieces", "ClockwiseTransform",
                "CounterclockwiseTransform", "Swap", "CyclicReplace", "MaintainPositionRelativeTo"}
# Of those, the ones that act on two subjects both on screen (a transform's target is not).
BOTH_SHOWN = {"Swap", "CyclicReplace", "MaintainPositionRelativeTo"}
CALLS = {
    "GrowFromEdge": lambda c, s, s2: c(s, LEFT),
    "GrowFromPoint": lambda c, s, s2: c(s, ORIGIN),
    "MoveAlongPath": lambda c, s, s2: c(s, Line(LEFT, RIGHT)),
    "ChangeDecimalToValue": lambda c, s, s2: c(s, 5),
    "ChangingDecimal": lambda c, s, s2: c(s, lambda a: 5 * a),
    "UpdateFromAlphaFunc": lambda c, s, s2: c(s, lambda m, a: m.set_opacity(a)),
    "UpdateFromFunc": lambda c, s, s2: c(s, lambda m: m.shift(0.01 * RIGHT)),
    "ApplyFunction": lambda c, s, s2: c(lambda m: m.shift(RIGHT), s),
    "ApplyMatrix": lambda c, s, s2: c([[1, 1], [0, 1]], s),
    "ApplyMethod": lambda c, s, s2: c(s.shift, RIGHT),
    "ApplyPointwiseFunction": lambda c, s, s2: c(lambda p: p + RIGHT, s),
    "ApplyPointwiseFunctionToCenter": lambda c, s, s2: c(lambda p: p + RIGHT, s),
    "ApplyComplexFunction": lambda c, s, s2: c(lambda z: z * 1j, s),
    "Homotopy": lambda c, s, s2: c(lambda x, y, z, t: (x + t, y, z), s),
    "SmoothedVectorizedHomotopy": lambda c, s, s2: c(lambda x, y, z, t: (x + t, y, z), s),
    "ComplexHomotopy": lambda c, s, s2: c(lambda z, t: z + t, s),
    "PhaseFlow": lambda c, s, s2: c(lambda p: RIGHT, s),
    "FadeToColor": lambda c, s, s2: c(s, RED),
    "ScaleInPlace": lambda c, s, s2: c(s, 2),
    "TypeWithCursor": lambda c, s, s2: c(s, Rectangle(width=0.05, height=0.4)),
    "UntypeWithCursor": lambda c, s, s2: c(s, Rectangle(width=0.05, height=0.4)),
}


def classes() -> list[str]:
    return sorted(n for n in dir(manim) if not n.startswith("_") and isinstance(getattr(manim, n), type)
                  and issubclass(getattr(manim, n), manim.Animation) and n not in WRAPPERS)


def subjects(kind):
    """(subject, roots, roots shown whatever the class), as authoring_cells.subjects."""
    if kind == "shape":
        s = Square()
        return s, [s], []
    if kind == "group":
        s = VGroup(Square(), Circle().shift(2 * RIGHT))
        return s, [s], []
    if kind == "group with text":
        s = VGroup(MathTex("x^2"), Square().shift(2 * RIGHT))
        return s, [s], []
    if kind == "equation":
        s = MathTex("a^2", "+", "b^2")
        return s, [s], []
    if kind == "part":
        e = MathTex("a^2", "+", "b^2")
        return e[0], [e], []
    if kind == "text":
        s = Text("Hello")
        return s, [s], []
    if kind == "letter":
        t = Text("Hello")
        return t[0], [t], []
    if kind == "number":
        s = DecimalNumber(3.14)
        return s, [s], []
    if kind == "table":
        s = Table([["1", "2"], ["3", "4"]])
        return s, [s], []
    if kind == "brace":
        s = BraceLabel(Square(), "x")
        return s, [s], []
    if kind == "axes":
        s = Axes()
        return s, [s], []
    if kind == "graph":
        ax = Axes()
        g = ax.plot(lambda x: x ** 2 / 4)
        return g, [g], [ax]
    if kind == "arrow":
        s = Arrow(LEFT, RIGHT)
        return s, [s], []
    if kind == "dashed":
        s = DashedLine(LEFT, RIGHT)
        return s, [s], []
    if kind == "layout":
        s = VGroup(Square(), Circle()).arrange(RIGHT, buff=0.5)
        return s, [s], []
    if kind == "surface":
        s = Surface(lambda u, v: np.array([u, v, 0.0]), u_range=[-1, 1], v_range=[-1, 1], resolution=(4, 4))
        return s, [s], []
    raise KeyError(kind)


def animation(name, s, s2):
    cls = getattr(manim, name)
    if name in CALLS:
        return CALLS[name](cls, s, s2)
    if name in TWO_SUBJECTS:
        return cls(s, s2)
    if name == "MoveToTarget":
        s.generate_target()
        s.target.shift(RIGHT)
        return cls(s)
    if name == "Restore":
        s.save_state()
        s.shift(RIGHT)
        return cls(s)
    return cls(s)


def drawn(scene) -> tuple:
    """What the scene draws, as bytes per member with points: its points, fill and stroke colours
    with their opacities, and its stroke width, rounded to a millionth."""
    out = []
    for top in scene.mobjects:
        for m in top.family_members_with_points():
            parts = [np.round(np.asarray(m.points, dtype=float), 6).tobytes()]
            for attr in ("fill_rgbas", "stroke_rgbas", "rgbas"):
                v = getattr(m, attr, None)
                if v is not None:
                    parts.append(np.round(np.asarray(v, dtype=float), 6).tobytes())
            parts.append(repr(round(float(getattr(m, "stroke_width", 0.0) or 0.0), 6)).encode())
            out.append(b"|".join(parts))
    return tuple(out)


def outcome(name: str, kind: str, media: str) -> dict:
    states: list[tuple] = []

    class Cell(Scene):
        def construct(self):
            s, roots, shown = subjects(kind)
            s2, roots2, _ = subjects(kind)
            if name in TWO_SUBJECTS:
                for r in roots2:
                    r.shift(2 * UP)
            a = animation(name, s, s2)
            added = list(shown) + ([] if getattr(a, "introducer", False) else list(roots)) + (
                list(roots2) if name in BOTH_SHOWN else [])
            if added:
                self.add(*added)
            states.append(drawn(self))
            self.play(Succession(a, Wait(0.5)))
            states.append(drawn(self))

        def update_to_time(self, t):
            super().update_to_time(t)
            states.append(drawn(self))

    try:
        with tempconfig({"dry_run": True, "media_dir": media, "frame_rate": 30, "verbosity": "CRITICAL",
                         "progress_bar": "none"}), contextlib.redirect_stdout(io.StringIO()):
            Cell().render()
    except Exception as e:  # noqa: BLE001 - what the release raises, whatever it is
        return {"manim": type(e).__name__}
    return {"manim": "ok", "changes": len(set(states)) > 1}


def main() -> None:
    cases = []
    with tempfile.TemporaryDirectory(prefix="pld-v10-authoring-") as media:
        for name in classes():
            for kind in KINDS:
                cases.append({"class": name, "kind": kind, **outcome(name, kind, media)})
    path = _golden.write("v10_authoring", cases, GENERATOR)
    refused = [c for c in cases if c["manim"] != "ok"]
    still = [c for c in cases if c["manim"] == "ok" and not c["changes"]]
    print(f"{path.relative_to(ROOT)}: {len(cases)} cells, {len(refused)} the release refuses, "
          f"{len(still)} it plays with nothing drawn changing")


if __name__ == "__main__":
    main()
