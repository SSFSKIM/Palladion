"""The authoring grid's cells as one recipe for both libraries (C3 composite, V10): the
subjects, the call of each class and how a cell's scene is set up, written once over a
namespace, so the SDK's side (`authoring_cells.py`, with `palladion`'s names) and the pinned
release's side (`../generators/v10_authoring.py`, with Manim's) play the same cells. It
imports neither library. Composed here for the mechanism; nothing in it comes from anyone's
scene.

A namespace is the library's public names plus the adapters for the few subjects the two
libraries spell differently: `_flex(a, b)` and `_grid(a, b)` (a row and a two-column grid of
two items, half a unit apart; the release arranges a group), `_world(a, b)` (a group node
moved rigidly, and what shows it; the release has only its group), and `_surface()` (a surface
over the parameter square, and what shows it). The SDK's scene shows 3D content, an in-world
group included, through a camera node; the release's shows it as it is.
"""
from __future__ import annotations

# One subject per way the SDK represents what an animation acts on, each the plainest instance:
# - each node kind a drawn handle wraps: a path (shape), a group node moved rigidly (world
#   group), an equation, a text, a glyph (letter), a plotted curve (graph), a surface, a flex
#   container (flex layout), a grid container (grid layout);
# - each collection, by what an animation meets in its members: paths (group), paths and
#   typeset nodes (group with text);
# - each selection: a part of an equation (part), a letter of a text (letter);
# - each composite whose members an animation reaches otherwise than a plain collection's: a
#   path with a tip (arrow), a dashed path (dashed), a brace with its label (brace), a table,
#   axes (edits pass through to their members), a number (a value typeset as digits).
KINDS = ("arrow", "axes", "brace", "dashed", "equation", "flex layout", "graph", "grid layout", "group",
         "group with text", "letter", "number", "part", "shape", "surface", "table", "text", "world group")

# The release's animation classes that are not one animation of a subject, excluded: those
# that compose other animations (`AnimationGroup`, `LaggedStart`, `Succession`, `ChangeSpeed`
# and `TransformAnimations` take animations; `LaggedStartMap` takes an animation class and
# makes one per member of its subject, which the grid reaches through that class), the
# abstract bases (`Animation`, `TransformMatchingAbstractBase`), and `Wait`, which holds nothing.
WRAPPERS = {"Animation", "AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession", "ChangeSpeed",
            "TransformAnimations", "TransformMatchingAbstractBase", "Wait"}

# The release's animations that introduce their subject (`introducer=True` in their own or a
# base class's constructor; the generator checks this against the release): their scenes add
# nothing first. Write's reverse, Unwrite, does not.
INTRODUCES = {"Add", "AddTextLetterByLetter", "Create", "DrawBorderThenFill", "FadeIn", "GrowArrow", "GrowFromCenter",
              "GrowFromEdge", "GrowFromPoint", "ShowPassingFlash", "SpinInFromNothing", "SpiralIn", "TypeWithCursor",
              "Write"}
# The release's `Add` only puts its subjects on screen, so for it alone a change of visibility is the effect.
PRESENCE_ONLY = {"Add"}
# The introducers whose last frame is their subject at rest, as a still scene shows it (not
# `ShowPassingFlash`, which removes what it flashes, nor `TypeWithCursor`, which leaves its cursor
# on; `Add` is held to that frame exactly, by `PRESENCE_ONLY`).
PLACED = INTRODUCES - {"ShowPassingFlash", "TypeWithCursor", "Add"}
# The kinds whose subject is a selection of its root, not the root itself.
SELECTIONS = {"part", "letter"}
TWO_SUBJECTS = {"ReplacementTransform", "Transform", "TransformFromCopy", "TransformMatchingTex",
                "TransformMatchingShapes", "FadeTransform", "FadeTransformPieces", "ClockwiseTransform",
                "CounterclockwiseTransform", "Swap", "CyclicReplace", "MaintainPositionRelativeTo"}
# Of those, the ones that act on two subjects both on screen (a transform's target is not).
BOTH_SHOWN = {"Swap", "CyclicReplace", "MaintainPositionRelativeTo"}


def subjects(ns, kind: str):
    """(subject, its roots, roots shown whatever the class): a part or a letter is shown with
    its equation or text, a plotted graph with its axes, a surface or a group node with what
    shows it."""
    n = ns
    if kind == "shape":
        s = n["Square"]()
        return s, [s], []
    if kind == "group":
        s = n["VGroup"](n["Square"](), n["Circle"]().shift(2 * n["RIGHT"]))
        return s, [s], []
    if kind == "group with text":
        s = n["VGroup"](n["MathTex"]("x^2"), n["Square"]().shift(2 * n["RIGHT"]))
        return s, [s], []
    if kind == "world group":
        s, shown = n["_world"](n["Square"](), n["Circle"]().shift(2 * n["RIGHT"]))
        return s, [s], shown
    if kind == "equation":
        s = n["MathTex"]("a^2", "+", "b^2")
        return s, [s], []
    if kind == "part":
        e = n["MathTex"]("a^2", "+", "b^2")
        return e[0], [e], []
    if kind == "text":
        s = n["Text"]("Hello")
        return s, [s], []
    if kind == "letter":
        t = n["Text"]("Hello")
        return t[0], [t], []
    if kind == "number":
        s = n["DecimalNumber"](3.14)
        return s, [s], []
    if kind == "table":
        s = n["Table"]([["1", "2"], ["3", "4"]])
        return s, [s], []
    if kind == "brace":
        s = n["BraceLabel"](n["Square"](), "x")
        return s, [s], []
    if kind == "axes":
        s = n["Axes"]()
        return s, [s], []
    if kind == "graph":
        ax = n["Axes"]()
        g = ax.plot(lambda x: x ** 2 / 4)
        return g, [g], [ax]
    if kind == "arrow":
        s = n["Arrow"](n["LEFT"], n["RIGHT"])
        return s, [s], []
    if kind == "dashed":
        s = n["DashedLine"](n["LEFT"], n["RIGHT"])
        return s, [s], []
    if kind == "flex layout":
        s = n["_flex"](n["Square"](), n["Circle"]())
        return s, [s], []
    if kind == "grid layout":
        s = n["_grid"](n["Square"](), n["Circle"]())
        return s, [s], []
    if kind == "surface":
        s, shown = n["_surface"]()
        return s, [s], shown
    raise KeyError(kind)


def animation(ns, name: str, s, s2):
    """The call an author writes, by the release's signature: the subject, then the second
    subject or the plainest second argument, the same for every kind. A diagnostic the call
    raises is placed at a line of this function."""
    n, c = ns, ns[name]
    cursor = (lambda: n["Rectangle"](width=0.05, height=0.4))
    if name == "GrowFromEdge":
        return c(s, n["LEFT"])
    if name == "GrowFromPoint":
        return c(s, n["ORIGIN"])
    if name == "MoveAlongPath":
        return c(s, n["Line"](n["LEFT"], n["RIGHT"]))
    if name == "ChangeDecimalToValue":
        return c(s, 5)
    if name == "ChangingDecimal":
        return c(s, lambda a: 5 * a)
    if name == "UpdateFromAlphaFunc":
        return c(s, lambda m, a: m.set_opacity(a))
    if name == "UpdateFromFunc":
        return c(s, lambda m: m.shift(0.01 * n["RIGHT"]))
    if name == "ApplyFunction":
        return c(lambda m: m.shift(n["RIGHT"]), s)
    if name == "ApplyMatrix":
        return c([[1, 1], [0, 1]], s)
    if name == "ApplyMethod":
        return c(s.shift, n["RIGHT"])
    if name in ("ApplyPointwiseFunction", "ApplyPointwiseFunctionToCenter"):
        return c(lambda p: p + n["RIGHT"], s)
    if name == "ApplyComplexFunction":
        return c(lambda z: z * 1j, s)
    if name in ("Homotopy", "SmoothedVectorizedHomotopy"):
        return c(lambda x, y, z, t: (x + t, y, z), s)
    if name == "ComplexHomotopy":
        return c(lambda z, t: z + t, s)
    if name == "PhaseFlow":
        return c(lambda p: n["RIGHT"], s)
    if name == "FadeToColor":
        return c(s, n["RED"])
    if name == "ScaleInPlace":
        return c(s, 2)
    if name in ("TypeWithCursor", "UntypeWithCursor"):
        return c(s, cursor())
    if name == "MoveToTarget":
        s.generate_target()
        s.target.shift(n["RIGHT"])
        return c(s)
    if name == "Restore":
        s.save_state()
        s.shift(n["RIGHT"])
        return c(s)
    if name in TWO_SUBJECTS:
        return c(s, s2)
    return c(s)


def subjects_of(ns, name: str, kind: str):
    """The cell's subjects: (s, roots, shown, s2, roots2), the second set two units up when the
    class takes two subjects."""
    s, roots, shown = subjects(ns, kind)
    s2, roots2, _ = subjects(ns, kind)
    if name in TWO_SUBJECTS:
        for r in roots2:
            r.shift(2 * ns["UP"])
    return s, roots, shown, s2, roots2


def added(name: str, roots, shown, roots2, *, animated: bool = True, subject: bool = True) -> list:
    """What the scene adds before it plays: what is shown whatever the class, the subject's roots
    unless the class introduces them (in a control, which plays nothing, unless `subject` is
    false), and a second subject on screen."""
    out = list(shown)
    if (animated and name not in INTRODUCES) or (not animated and subject):
        out += list(roots)
    if name in BOTH_SHOWN:
        out += list(roots2)
    return out
