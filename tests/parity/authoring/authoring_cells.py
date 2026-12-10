"""The authoring grid's cells (C3 composite, V10): each animation class applied to each kind
of subject an author gives it, as the minimal scene an author writes. Composed here for the
mechanism; nothing in it comes from anyone's scene.

`scene_for(name, kind)` builds the scene: the subject's roots are added first unless the class
introduces its subject (Manim's `play` adds what such an animation reveals), a transform's
target is never added (and stands apart from its source, two units up; the second subject of
`BOTH_SHOWN` is added as the first is), and the play is
`Sequential(animation, Wait(0.5))` at 30 fps. The release's own run of each cell is
tests/parity/generators/v10_authoring.py's golden.
`control_for(kind)` is the same subjects held for as long with no animation: a cell that builds
must carry more clips than its control, so a class that builds and does nothing is told apart.
"""
from __future__ import annotations

from palladion import *  # noqa: F401,F403
import palladion

# One subject per way the SDK represents what an animation acts on: each node kind a drawn
# handle wraps (a path, a group node, an equation, a text, a glyph, a plotted curve, a surface,
# a layout container), each collection (of paths; of paths and typeset), each selection (a part
# of an equation, a letter of a text), and each composite whose members an animation reaches
# otherwise than a plain collection's (a path with a tip, a dashed path, a brace with its label,
# a table, axes, a number).
KINDS = ("arrow", "axes", "brace", "dashed", "equation", "graph", "group", "group with text", "layout", "letter",
         "number", "part", "shape", "surface", "table", "text")

# Excluded because they take no subject: they hold other animations (`AnimationGroup`,
# `LaggedStart`, `LaggedStartMap`, `Succession`, `ChangeSpeed`, `TransformAnimations`), are an
# abstract base (`Animation`, `TransformMatchingAbstractBase`), or hold nothing (`Wait`).
WRAPPERS = {"Animation", "AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession", "ChangeSpeed",
            "TransformAnimations", "TransformMatchingAbstractBase", "Wait"}


def _classes() -> tuple[str, ...]:
    """Every animation class of Manim CE 0.20.1 that takes a subject: the coverage table's
    animations, which it generates from the pinned release's public names, less the wrappers."""
    from palladion.compat.table import ROWS

    return tuple(sorted({r.name for r in ROWS if r.section == "animations" and r.receiver == "top"} - WRAPPERS))


CLASSES = _classes()

# The pinned release's animations that introduce their subject (`introducer=True` in their own
# or a base class's constructor): their scenes add nothing first. Write's reverse, Unwrite, does not.
INTRODUCES = {"Add", "AddTextLetterByLetter", "Create", "DrawBorderThenFill", "FadeIn", "GrowArrow", "GrowFromCenter",
              "GrowFromEdge", "GrowFromPoint", "ShowPassingFlash", "SpinInFromNothing", "SpiralIn", "TypeWithCursor",
              "Write"}
# Manim's `Add` only puts its subjects on screen, so for it alone a change of visibility is the effect.
PRESENCE_ONLY = {"Add"}
TWO_SUBJECTS = {"ReplacementTransform", "Transform", "TransformFromCopy", "TransformMatchingTex",
                "TransformMatchingShapes", "FadeTransform", "FadeTransformPieces", "ClockwiseTransform",
                "CounterclockwiseTransform", "Swap", "CyclicReplace", "MaintainPositionRelativeTo"}
# Of those, the ones that act on two subjects both on screen (a transform's target is not).
BOTH_SHOWN = {"Swap", "CyclicReplace", "MaintainPositionRelativeTo"}
CALLS = {  # a call whose arguments are not (subject) or (subject, second subject), by Manim's signature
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
def subjects(kind: str):
    """(subject, its roots, roots shown whatever the class): a part or a letter is shown with
    its equation or text, a plotted graph with its axes."""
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
        s = Flex(Square(), Circle(), gap=0.5)
        return s, [s], []
    if kind == "surface":
        s = ParametricSurface(lambda u, v: (u, v, 0.0), u_range=(-1, 1), v_range=(-1, 1), resolution=(4, 4))
        return s, [s], []
    raise KeyError(kind)


class NotExported(AttributeError):
    """The class is not among `palladion`'s names (told apart from an AttributeError the class
    itself raises on its subject)."""


def animation(name: str, s, s2):
    """The call an author writes, by Manim's signature."""
    if not hasattr(palladion, name):
        raise NotExported(f"module 'palladion' has no attribute '{name}'")
    cls = getattr(palladion, name)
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


def scene_for(name: str, kind: str) -> Scene:
    s, roots, shown = subjects(kind)
    s2, roots2, _ = subjects(kind)
    if name in TWO_SUBJECTS:
        for r in roots2:
            r.shift(2 * UP)
    a = animation(name, s, s2)
    scene = Scene(fps=30)
    added = list(shown) + ([] if name in INTRODUCES else list(roots)) + (list(roots2) if name in BOTH_SHOWN else [])
    if added:
        scene.add(*added)
    scene.timeline = Sequential(a, Wait(0.5))
    return scene


def control_for(kind: str) -> Scene:
    _, roots, shown = subjects(kind)
    scene = Scene(fps=30)
    scene.add(*shown, *roots)
    scene.timeline = Sequential(Wait(1), Wait(0.5))
    return scene
