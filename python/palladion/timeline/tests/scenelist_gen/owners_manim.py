"""What Manim draws at the end of the scenes `test_owners.py` refuses, as written for Manim
(C3 V3): the pinned Manim CE 0.20.1's dry run.

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s python/palladion/timeline/tests/scenelist_gen/owners_manim.py

writes `owners_manim.json` beside this file (given case names, only their entries and the
held members they record, keeping the rest: the generated cases' shape keys are this process's hashes). Each scene is the unported form of a test's
case; its entry is, per named object, whether it is on the scene at the end (in the
family of `Scene.mobjects`), or, for a placed dot, its centre at the end. The tests apply
each refusal's remedy as worded and compare what the remedied scene draws with this
(they never import Manim).

`cases` are more timelines of the scene-list record's vocabulary (`generate.py`'s
generator, its transforms weighted to `ReplacementTransform`, so more of them write into
a named group), kept where the SDK can write them: no `Transform` (refused there), no
replacement with its flag set off, adds only before the first play. Each is played as
`generate.py` plays one, with every named group's members at each play's start and after it.
"""

from __future__ import annotations

import importlib.util
import json
import random
from pathlib import Path

import manim as M

OUT = Path(__file__).resolve().parent / "owners_manim.json"
SEED = 20261211
TRIES = 900

M.config.dry_run = True
M.config.pixel_width, M.config.pixel_height = 64, 36
M.config.progress_bar = "none"
M.config.verbosity = "ERROR"
M.logger.setLevel("ERROR")


class _Scene(M.Scene):
    def construct(self):
        pass


def _on(scene, named: dict) -> dict:
    family = {id(x) for m in scene.mobjects for x in m.get_family()}
    return {k: id(v) in family for k, v in named.items()}


HELD: dict = {}  # case -> the edited owner's members, by name, as Manim holds them after the replacements


def _held(case: str, owner, named: dict) -> None:
    names = {id(v): k for k, v in named.items()}
    HELD[case] = [names.get(id(m), "?") for m in owner.submobjects]


def _centre(m) -> list:
    return [round(float(x), 9) for x in m.get_center()]


def plain(s):
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    g = M.VGroup(p, r)
    s.add(g)
    s.play(M.ReplacementTransform(p, t))
    _held("plain", g, {"t": t, "g[1]": r})
    s.play(M.FadeOut(g))
    return _on(s, {"p": p, "r": r, "t": t})


def nested(s):
    a, p, r, t = M.Dot(), M.Square(), M.Circle(), M.Triangle()
    g = M.VGroup(p, r)
    s.add(a, g)
    s.play(M.ReplacementTransform(p, t))
    _held("nested", g, {"t": t, "g[1]": r})
    s.play(M.FadeOut(M.Group(a, g)))
    return _on(s, {"a": a, "p": p, "r": r, "t": t})


def chain(s):
    q0, q1, q2 = M.Square(), M.Circle(), M.Dot()
    q = M.VGroup(q0, q1, q2)
    a3, a3b, a3c = M.Triangle(), M.Star(), M.Square()
    s.add(q)
    s.play(M.ReplacementTransform(q[2], a3))
    s.play(M.ReplacementTransform(a3, a3b))
    s.play(M.ReplacementTransform(a3b, a3c))
    _held("chain", q, {"q[0]": q0, "q[1]": q1, "a3c": a3c})
    s.play(M.FadeOut(q))
    return _on(s, {"q0": q0, "q1": q1, "q2": q2, "a3": a3, "a3b": a3b, "a3c": a3c})


def equation(s):
    eq, t = M.MathTex("a^2", "+", "b^2"), M.MathTex("c")
    parts = {"eq0": eq[0], "eq1": eq[1], "eq2": eq[2], "t": t}
    s.add(eq)
    s.play(M.ReplacementTransform(eq[0], t))
    _held("equation", eq, {"t": t, "eq[1]": parts["eq1"], "eq[2]": parts["eq2"]})
    s.play(M.FadeOut(eq))
    return _on(s, parts)


def taken_out(s):
    p, r, t, x = M.Square(), M.Circle(), M.Triangle(), M.Star()
    h, g = M.VGroup(t, x), M.VGroup(p, r)
    s.add(h, g)
    s.play(M.ReplacementTransform(p, t))
    _held("taken_out", h, {"h[1]": x})
    s.play(M.FadeOut(h))
    return _on(s, {"p": p, "r": r, "t": t, "x": x})


def same_play(s):
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    g = M.VGroup(p, r)
    s.add(g)
    s.play(M.ReplacementTransform(p, t), M.FadeOut(g))
    return _on(s, {"p": p, "r": r, "t": t})


def succession(s):
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    g = M.VGroup(p, r)
    s.add(g)
    s.play(M.Succession(M.ReplacementTransform(p, t), M.FadeOut(g)))
    return _on(s, {"p": p, "r": r, "t": t})


def row3(s):
    p, r, t, u = M.Square(), M.Circle(), M.Triangle(), M.Square()
    g = M.VGroup(p, r)
    s.add(g)
    tu = M.VGroup(t, u)
    s.play(M.ReplacementTransform(p, tu))
    _held("row3", g, {"VGroup(t, u)": tu, "g[1]": r})
    s.play(M.FadeOut(t))
    s.play(M.FadeOut(g))
    return _on(s, {"p": p, "r": r, "t": t, "u": u})


def row9(s):
    p, r, q, t = M.Square(), M.Circle(), M.Star(), M.Triangle()
    g, h = M.VGroup(p, r), M.VGroup(p, q)
    s.add(g, h)
    s.play(M.ReplacementTransform(p, t))
    _held("row9", g, {"t": t, "g[1]": r})
    s.play(M.FadeOut(g))
    return _on(s, {"p": p, "r": r, "q": q, "t": t})


def row17(s):
    p, r, t, u = M.Square(), M.Circle(), M.Triangle(), M.Star()
    g = M.VGroup(p, r)
    s.add(g)
    s.play(M.ReplacementTransform(p, t), M.ReplacementTransform(r, u))
    _held("row17", g, {"t": t, "u": u})
    s.play(M.FadeOut(g))
    return _on(s, {"p": p, "r": r, "t": t, "u": u})


def _placed():
    """The placed cases' objects: `t` placed away from `p`, so following one or the other differs."""
    p, r, t = M.Square(), M.Circle().shift(3 * M.RIGHT), M.Triangle().shift(2 * M.UP + 3 * M.LEFT)
    return p, r, t, M.VGroup(p, r), M.Dot()


def read_after(s):
    """Row 4: a placement that reads the owner after the replacement."""
    p, r, t, g, d = _placed()
    s.add(g, d)
    s.play(M.ReplacementTransform(p, t))
    s.play(d.animate.next_to(g, M.UP))
    return _centre(d)


def variadic(s):
    """A fade of the owner and another object in one call."""
    p, r, t, g, d = _placed()
    s.add(g, d)
    s.play(M.ReplacementTransform(p, t))
    _held("variadic", g, {"t": t, "g[1]": r})
    s.play(M.FadeOut(g, d))
    return _on(s, {"p": p, "r": r, "t": t, "d": d})


def both(s):
    """A fade of a group of two owners, each written into."""
    p, r, q, w, t, u = M.Square(), M.Circle(), M.Square(), M.Circle(), M.Triangle(), M.Star()
    g, h = M.VGroup(p, r), M.VGroup(q, w)
    s.add(M.Group(g, h))
    s.play(M.ReplacementTransform(p, t))
    s.play(M.ReplacementTransform(q, u))
    _held("both_g", g, {"t": t, "both[0][1]": r})
    _held("both_h", h, {"u": u, "both[1][1]": w})
    s.play(M.FadeOut(M.Group(g, h)))
    return _on(s, {"p": p, "r": r, "q": q, "w": w, "t": t, "u": u})


def drawn(s):
    """An owner that draws itself beside its members."""
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    g = M.Square().add(p, r)
    s.add(g)
    s.play(M.ReplacementTransform(p, t))
    _held("drawn", g, {"t": t, "g[2]": r})
    s.play(M.FadeOut(g))
    return _on(s, {"g": g, "p": p, "r": r, "t": t})


def ordered_after(s):
    """An indication ordered after the first of two replacements: the owner as it is between them."""
    p, r, t, u = M.Square(), M.Circle(), M.Triangle(), M.Star()
    g = M.VGroup(p, r)
    s.add(g)
    s.play(M.ReplacementTransform(p, t))
    _held("ordered_after", g, {"t": t, "g[1]": r})
    s.play(M.Indicate(g))
    s.play(M.ReplacementTransform(t, u))
    return _on(s, {"p": p, "r": r, "t": t, "u": u})


def three_branches(s):
    """Three branches in their chronological order: Manim's replace takes `t` out of `j`
    while it searches for `p`, so `t` survives the fade of `j`."""
    p, q, r, t = M.Square(), M.Circle(), M.Triangle(), M.Star()
    j, h = M.VGroup(r, t), M.VGroup(p, q)
    s.add(j, q)
    s.play(M.Indicate(j, remover=True))
    s.add(j)
    s.add(h)
    s.play(M.ReplacementTransform(p, t))
    s.play(M.FadeOut(j))
    return _on(s, {"p": p, "q": q, "r": r, "t": t})


def _shared(s, authored: bool, order: str) -> dict:
    """`E = VGroup(s, b)` and `m`, which shares `b` with `E` (as authored, or after
    `ReplacementTransform(q, b)` wrote `b` into `m`); `FadeOut(c)` and `FadeIn(m)` in
    `order` ("xy": the fade out first), then `ReplacementTransform(s, t)`: where it
    writes, and `E`'s members after it."""
    s_, b, c, q, t = M.Square(), M.Circle(), M.Dot(), M.Star(), M.Triangle()
    E = M.VGroup(s_, b)
    m = M.VGroup(b, c) if authored else M.VGroup(q, c)
    s.add(m, E)
    if not authored:
        s.play(M.ReplacementTransform(q, b))
    for k in order:
        s.play(M.FadeOut(c) if k == "x" else M.FadeIn(m))
    s.play(M.ReplacementTransform(s_, t))
    names = {id(E): "E", id(s_): "s", id(b): "b", id(t): "t", id(m): "m", id(c): "c"}
    return {"mobjects": [names.get(id(x), type(x).__name__) for x in s.mobjects],
            "E": [names.get(id(x), "?") for x in E.submobjects]}


def shared(s):
    """Two edits whose order decides where a later replacement writes, though one of them
    involves no family that holds its source or target (`test_scenelist._shared`)."""
    out = {}
    for authored in (False, True):
        for order in ("xy", "yx"):
            sc = _Scene()
            sc.setup()
            out[f"{'authored' if authored else 'written'}_{order}"] = _shared(sc, authored, order)
    return out


def quiet(s):
    """An `Indicate` of a group and a fade of one of its members, in either order, then a
    replacement of the other member: the fade first splits `g` off the list and the
    indication adds it back, so the replacement writes into `g`; the indication first
    leaves `r` on the top level."""
    out = {}
    for order in ("fade_first", "indicate_first"):
        sc = _Scene()
        sc.setup()
        p, r, t = M.Square(), M.Circle(), M.Triangle()
        g = M.VGroup(p, r)
        sc.add(g)
        plays = [M.FadeOut(p), M.Indicate(g)]
        for a in plays if order == "fade_first" else plays[::-1]:
            sc.play(a)
        sc.play(M.ReplacementTransform(r, t))
        names = {id(g): "g", id(p): "p", id(r): "r", id(t): "t"}
        out[order] = {"mobjects": [names.get(id(x), type(x).__name__) for x in sc.mobjects],
                      "g": [names.get(id(x), "?") for x in g.submobjects]}
    return out


def _fresh():
    sc = _Scene()
    sc.setup()
    return sc


def _names_of(xs, names: dict) -> list:
    return [names.get(id(x), type(x).__name__) for x in xs]


def review(s):
    """The HIGH read's reproducing scenes (`test_owners`' review cases), each: the edited
    owner's members after the replacements, the scene's list, and what is on screen at
    the end."""
    out = {}

    sc = _fresh()  # B.7: a foreground group is on Manim's list twice
    p, q, t1, t2, u = M.Square(), M.Circle(), M.Triangle(), M.Star(), M.Dot()
    g, t = M.VGroup(p, q), M.VGroup(t1, t2)
    sc.add_foreground_mobject(g)
    names = {id(g): "g", id(p): "p", id(q): "q", id(t): "t", id(u): "u"}
    first = _names_of(sc.mobjects, names)
    sc.play(M.ReplacementTransform(g, t))
    sc.play(M.ReplacementTransform(p, u))
    out["b7"] = {"mobjects_first": first, "g": _names_of(g.submobjects, names),
                 "mobjects": _names_of(sc.mobjects, names)}

    sc = _fresh()  # B.8: Scene.remove removes by identity
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    g = M.VGroup(p, r)
    sc.add_foreground_mobject(g)
    sc.remove(M.VGroup(p))
    sc.play(M.ReplacementTransform(p, t))
    names = {id(g): "g", id(p): "p", id(r): "r", id(t): "t"}
    out["b8"] = {"g": _names_of(g.submobjects, names), "mobjects": _names_of(sc.mobjects, names)}

    sc = _fresh()  # B.9: a replace before the timeline, Manim's search on Manim's list
    x, y, p, u, v = M.Square(), M.Circle(), M.Square(), M.Triangle(), M.Star()
    h, eq = M.VGroup(x, y), M.MathTex("a", "+", "b")
    eq.add(p)
    sc.add(h, eq)
    sc.add(eq[1])
    sc.replace(p, x)
    names = {id(h): "h", id(x): "x", id(y): "y", id(p): "p", id(u): "u", id(v): "v"}
    before = _names_of(h.submobjects, names)
    sc.play(M.ReplacementTransform(x, u))
    sc.play(M.ReplacementTransform(x, v))
    out["b9"] = {"h_before": before, "h": _names_of(h.submobjects, names)}
    sc.play(M.FadeOut(h))
    out["b9"]["on"] = _on(sc, {"x": x, "y": y, "u": u, "v": v})

    for case, back in (("c10", "replace_back"), ("c11", "after")):  # the covered fade
        sc = _fresh()
        p, r, t, q = M.Square(), M.Circle(), M.Triangle(), M.Dot()
        g = M.VGroup(p, r)
        sc.add(g, q)
        sc.play(M.ReplacementTransform(p, t))
        if back == "replace_back":
            sc.play(M.ReplacementTransform(q, p))
        sc.play(M.FadeOut(g))  # Manim's fade of the owner, which `FadeOut(g, t)` stands for
        if back == "after":
            sc.play(M.FadeIn(p))
        out[case] = _on(sc, {"p": p, "r": r, "t": t, "q": q})

    sc = _fresh()  # C.12: a fade towards an owner Manim wrote into
    p, r, q, w, t, u = M.Square(), M.Circle(), M.Square(), M.Circle(), M.Triangle(), M.Star()
    g, h = M.VGroup(p, r), M.VGroup(q, w)
    sc.add(g, h)
    sc.play(M.ReplacementTransform(p, t))
    sc.play(M.ReplacementTransform(q, u))
    _held("c12_g", g, {"t": t, "g[1]": r})
    _held("c12_h", h, {"u": u, "h[1]": w})
    out["c12"] = {"target": _centre(h)}

    for order in ("rt_first", "indicate_first"):  # A.2: the two orders, each as plays of their own
        sc = _fresh()
        p, r, t = M.Square(), M.Circle(), M.Triangle()
        g = M.VGroup(p, r)
        sc.add(g)
        plays = [M.ReplacementTransform(p, t), M.Indicate(g, scale_factor=1, remover=True)]
        for a in plays if order == "rt_first" else plays[::-1]:
            sc.play(a)
        names = {id(g): "g", id(p): "p", id(r): "r", id(t): "t"}
        out[f"a2_{order}"] = {"g": _names_of(g.submobjects, names), "mobjects": _names_of(sc.mobjects, names)}

    sc = _fresh()  # A.6: adds at one instant, then a replacement
    p, t, a, b = M.Square(), M.Triangle(), M.Dot(), M.Circle()
    sc.add(p)
    sc.add(a)
    sc.add(b)
    sc.play(M.ReplacementTransform(p, t))
    names = {id(p): "p", id(t): "t", id(a): "a", id(b): "b"}
    out["a6"] = _names_of(sc.mobjects, names)
    return out


def _rt(m, t, label):
    return {"a": "ReplacementTransform", "m": m, "t": t, "label": label}


REMEDIED = {  # the recorded own0687 and gen0538 with their remedies (`test_owners`' foreground stop tests)
    "own0687": {
        "name": "own0687",
        "leaves": {"x0": "Circle", "x1": "Triangle", "x2": "Square", "x3": "Triangle", "t2": "Triangle",
                   "t3": "Triangle", "t4": "Triangle", "t5": "Circle", "t6": "Square"},
        "groups": [["g0", ["x1", "x0", "x3"]], ["g1", ["x3"]], ["t1", ["t2", "t3", "t4"]]],
        "steps": [["add", ["g1"]], ["add_foreground", ["x3"]], ["remove_foreground", ["x3"]], ["lists", None],
                  ["play", [{"a": "TransformMatchingShapes", "m": "g0", "t": "t1", "label": "a1"}]],
                  ["play", [{"a": "LaggedStart", "label": "a4", "anims": [{"a": "Indicate", "m": "x1", "label": "a2"},
                                                                         _rt("x2", "t5", "a3")]}]],
                  ["play", [{"a": "LaggedStart", "label": "a6", "anims": [_rt("x3", "t6", "a5")]}]],
                  ["play", [{"a": "Succession", "label": "a9", "anims": [_rt("x2", "x1", "a7"),
                                                                        {"a": "Indicate", "m": "g1", "label": "a8"}]}]],
                  ["play", [{"a": "TransformMatchingShapes", "m": "g1", "t": "g0", "label": "a10"}]]]},
    "gen0538": {
        "name": "gen0538",
        "leaves": {"x0": "Triangle", "x1": "Star", "t2": "Triangle", "t3": "Dot", "t5": "Triangle", "t6": "Square",
                   "t7": "Triangle", "t9": "Dot"},
        "groups": [["g0", ["x1", "x0"]], ["g1", ["x1"]], ["g2", ["x0", "x1"]], ["t1", ["t2", "t3"]],
                   ["t4", ["t5", "t6"]], ["t8", ["t9"]]],
        "steps": [["add", ["g0", "x1", "x0", "x1"]], ["add_foreground", ["g2"]], ["remove_foreground", ["g2"]],
                  ["lists", None],
                  ["play", [{"a": "Wait", "label": "a1"},
                            {"a": "LaggedStart", "label": "a3", "anims": [{"a": "FadeIn", "m": "x0", "label": "a2"}]}]],
                  ["play", [_rt("g2", "t1", "a4")]],
                  ["play", [{"a": "LaggedStart", "label": "a6", "anims": [{"a": "Indicate", "m": "x0", "label": "a5"}]},
                            {"a": "FadeTransformPieces", "m": "g0", "t": "t4", "label": "a7"}]],
                  ["play", [{"a": "AnimationGroup", "label": "a10",
                             "anims": [_rt("x0", "t7", "a8"),
                                       {"a": "TransformMatchingShapes", "m": "g1", "t": "t8", "label": "a9"}]}]],
                  ["play", [{"a": "FadeIn", "m": "g1", "label": "a11"}]]]},
    # hand rows of the foreground and the neighbour remedy with no matching after an alignment
    # (`test_owners`' `HAND_REMEDY`): own0687 without its second matching, and a matching beside
    # an Indicate whose start adds a group that holds a part of the matching's source
    "fg_hand": {
        "name": "fg_hand",
        "leaves": {"x0": "Circle", "x1": "Triangle", "x2": "Square", "x3": "Triangle", "t2": "Triangle",
                   "t3": "Triangle", "t4": "Triangle", "t5": "Circle", "t6": "Square"},
        "groups": [["g0", ["x1", "x0", "x3"]], ["g1", ["x3"]], ["t1", ["t2", "t3", "t4"]]],
        "steps": [["add", ["g1"]], ["add_foreground", ["x3"]], ["remove_foreground", ["x3"]], ["lists", None],
                  ["play", [{"a": "TransformMatchingShapes", "m": "g0", "t": "t1", "label": "a1"}]],
                  ["play", [{"a": "LaggedStart", "label": "a4", "anims": [{"a": "Indicate", "m": "x1", "label": "a2"},
                                                                         _rt("x2", "t5", "a3")]}]],
                  ["play", [{"a": "Succession", "label": "a9", "anims": [_rt("x2", "x1", "a7"),
                                                                        {"a": "Indicate", "m": "g1", "label": "a8"}]}]],
                  ["play", [{"a": "LaggedStart", "label": "a6", "anims": [_rt("x3", "t6", "a5")]}]]]},
    "nb_hand": {
        "name": "nb_hand",
        "leaves": {"x0": "Dot", "x1": "Square", "x2": "Triangle", "y": "Circle", "t2": "Dot"},
        "groups": [["g0", ["x2"]], ["t1", ["t2"]], ["k", ["x2", "y"]]],
        "steps": [["add", ["x2", "y"]], ["lists", None], ["play", [_rt("x1", "x0", "a1")]],
                  ["play", [{"a": "TransformMatchingShapes", "m": "g0", "t": "t1", "label": "a2"}]],
                  ["play", [{"a": "Indicate", "m": "k", "label": "a3"}]]]},
}


def review3(s):
    """The third round's reproducing scenes (`test_owners`' `r3_*` cases)."""
    out = {}

    def shared_pair(sc, order, m, c):
        for k in order:
            sc.play(M.FadeOut(c) if k == "x" else M.FadeIn(m))

    for order in ("xy", "yx"):  # P1.1: a pair after a play the model does not port
        sc = _fresh()
        a, z, b, v, c, p, t = M.Square(), M.Dot(), M.Square(), M.Circle(), M.Dot(), M.Square(), M.Triangle()
        m, E = M.VGroup(v, c), M.VGroup(p, v)
        sc.add(m, E, a)
        sc.play(M.TransformMatchingShapes(a, b), M.FadeIn(M.VGroup(a, z)))
        shared_pair(sc, order, m, c)
        sc.play(M.ReplacementTransform(p, t))
        names = {id(p): "p", id(v): "v", id(t): "t"}
        out[f"p1_1_{order}"] = _names_of(E.submobjects, names)

    sc = _fresh()  # P1.2: a member added by the author after a replace before the timeline
    p, r, t, q, u = M.Square(), M.Circle(), M.Triangle(), M.Dot(), M.Star()
    g = M.VGroup(p, r)
    sc.add(g)
    sc.replace(p, t)
    g.add(q)
    sc.play(M.ReplacementTransform(q, u))
    names = {id(p): "p", id(r): "r", id(t): "t", id(q): "q", id(u): "u"}
    out["p1_2"] = _names_of(g.submobjects, names)

    sc = _fresh()  # P1.3: replacements that put Manim's members back where the SDK's differ
    x, y, p, u = M.Square(), M.Circle(), M.Triangle(), M.Star()
    h = M.VGroup(x, y)
    sc.add(h)
    sc.bring_to_back(M.VGroup(y))
    sc.replace(x, p)
    names = {id(x): "x", id(y): "y", id(p): "p", id(u): "u"}
    before = _names_of(h.submobjects, names)
    sc.play(M.ReplacementTransform(p, u))
    sc.play(M.ReplacementTransform(u, p))
    out["p1_3"] = {"before": before, "h": _names_of(h.submobjects, names)}
    sc.play(M.FadeOut(h))
    out["p1_3"]["on"] = _on(sc, {"x": x, "y": y, "p": p, "u": u})

    sc = _fresh()  # P1.4: a descendant of the replaced source brought back
    p, b, r, t, q = M.Square(), M.Circle(), M.Star(), M.Triangle(), M.Dot()
    a = M.VGroup(p, b)
    g = M.VGroup(a, r)
    sc.add(g, q)
    sc.play(M.ReplacementTransform(a, t))
    sc.play(M.ReplacementTransform(q, p))
    sc.play(M.FadeOut(g))
    out["p1_4"] = _on(sc, {"p": p, "b": b, "r": r, "t": t})

    sc = _fresh()  # P2.5: an animation group's own group brings its members on
    p, r, t, w, x = M.Square(), M.Circle(), M.Triangle(), M.Star(), M.Dot()
    g = M.VGroup(p, r)
    sc.add(g, x)
    sc.play(M.ReplacementTransform(p, t))
    sc.play(M.AnimationGroup(M.Indicate(x), group=M.VGroup(p, w)))
    sc.play(M.FadeOut(g))
    out["p2_5"] = _on(sc, {"p": p, "r": r, "t": t})

    sc = _fresh()  # P2.6: the replacement inside a group whose group is the owner
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    g = M.VGroup(p, r)
    sc.add(g)
    sc.play(M.AnimationGroup(M.ReplacementTransform(p, t), group=g))
    names = {id(p): "p", id(r): "r", id(t): "t"}
    out["p2_6"] = {"g": _names_of(g.submobjects, names)}
    sc.play(M.FadeOut(g))
    out["p2_6"]["on"] = _on(sc, {"p": p, "r": r, "t": t})

    sc = _fresh()  # P2.7, P2.8: owners an argument names, written into
    p, r, q, w, t, u = M.Square(), M.Circle(), M.Square(), M.Circle(), M.Triangle(), M.Star()
    g, h = M.VGroup(p, r), M.VGroup(q, w)
    sc.add(g, h)
    sc.play(M.ReplacementTransform(p, t))
    sc.play(M.ReplacementTransform(q, u))
    _held("r3_g", g, {"t": t, "g[1]": r})
    _held("r3_h", h, {"u": u, "h[1]": w})

    for order in ("xy", "yx"):  # A.1: a removal of a foreground entry beside an add, then a replacement
        sc = _fresh()
        p, q, w, z, t = M.Square(), M.Circle(), M.Dot(), M.Star(), M.Triangle()
        F = M.VGroup(p, q)
        sc.add(F)
        sc.add_foreground_mobjects(w)
        for k in order:
            sc.play(M.FadeOut(w) if k == "x" else M.FadeIn(z))
        sc.play(M.ReplacementTransform(p, t))
        names = {id(F): "F", id(p): "p", id(q): "q", id(w): "w", id(z): "z", id(t): "t"}
        out[f"a1_{order}"] = {"F": _names_of(F.submobjects, names), "mobjects": _names_of(sc.mobjects, names),
                              "foreground": _names_of(sc.foreground_mobjects, names)}

    def raises(play) -> bool:
        try:
            play()
        except ValueError:
            return True
        return False

    for order in ("xy", "yx"):  # a raise in some orders: a fade of the source cleaned up before or after its
        sc = _fresh()           # replacement's, both begun (one play: its clean-ups run in the order given)
        p, r, t, z = M.Square(), M.Circle(), M.Triangle(), M.Dot()
        g = M.VGroup(p, r)
        sc.add(g, z)
        anims = {"x": M.FadeOut(p), "y": M.ReplacementTransform(p, t)}
        out[f"raise_some_{order}"] = raises(lambda: sc.play(*(anims[k] for k in order)))

    for order in ("xy", "yx"):  # a raise in every order: a replacement by the group that holds the source
        sc = _fresh()
        p, d, r, t = M.Square(), M.Dot(), M.Circle(), M.Triangle()
        g, h = M.VGroup(p), M.VGroup(d, r)
        sc.add(g, h)
        got = False
        for k in order:
            got = got or raises(lambda k=k: sc.play(M.ReplacementTransform(p, g) if k == "x" else M.FadeOut(d)))
        out[f"raise_every_{order}"] = got

    # The foreground remedy of a stop, applied to the recorded scenes it was met in (with the
    # order remedies they then meet), played in Manim: the lists before the timeline (`lists`),
    # then after every play.
    spec = importlib.util.spec_from_file_location("generate", Path(__file__).resolve().parent / "generate.py")
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    for name, case in REMEDIED.items():
        case = json.loads(json.dumps(case))
        after = gen.play_case(case)
        out[f"remedied_{name}"] = {"case": case, "lists": after[0], "after": after[1:]}

    sc = _fresh()  # the residual: a replace before the timeline where the SDK's search differs
    x, y, p = M.Square(), M.Circle(), M.Square()
    h, eq = M.VGroup(x, y), M.MathTex("a", "+", "b")
    eq.add(p)
    sc.add(h, eq)
    sc.add(eq[1])
    sc.replace(p, x)
    names = {id(x): "x", id(y): "y", id(p): "p"}
    out["residual"] = {"h": _names_of(h.submobjects, names)}
    sc.play(M.FadeOut(h))
    out["residual"]["on"] = _on(sc, {"x": x, "y": y})
    return out


def _fade_midway(sc, mob, watched: dict) -> dict:
    """`FadeOut(mob)` played as `Scene.play` plays it, each watched object's stroke
    opacity read half way through (its run is 1 s, its rate function `smooth`)."""
    anim = M.FadeOut(mob)
    sc.add_mobjects_from_animations([anim])
    anim._setup_scene(sc)
    anim.begin()
    anim.interpolate(0.5)
    mid = {k: round(float(v.get_stroke_opacity()), 9) for k, v in watched.items()}
    anim.finish()
    anim.clean_up_from_scene(sc)
    return mid


def review4(s):
    """The cut's shapes the reads broke (`test_owners`' `r4_*` cases), where the drawing is
    compared: what Manim draws for the unported scene."""
    out = {}
    sc = _fresh()  # an ancestor that draws itself above the owner Manim wrote into
    p, t = M.Square(), M.Triangle()
    inner = M.VGroup(p)
    outer = M.Square().add(inner)
    sc.add(outer)
    sc.play(M.ReplacementTransform(p, t))
    names = {id(t): "t", id(p): "p"}
    out["ancestor"] = {"inner": _names_of(inner.submobjects, names)}
    out["ancestor"]["mid"] = _fade_midway(sc, outer, {"outer": outer, "t": t})
    out["ancestor"]["on"] = _on(sc, {"outer": outer, "t": t, "p": p})

    sc = _fresh()  # a target whose own members Manim's clean-up changed too
    p, r, a, b, t = M.Square(), M.Circle(), M.Dot(), M.Star(), M.Triangle()
    g, h = M.VGroup(p, r), M.VGroup(a, b)
    sc.add(g)
    sc.play(M.ReplacementTransform(p, h))
    sc.play(M.ReplacementTransform(a, t))
    names = {id(x): k for k, x in dict(p=p, r=r, a=a, b=b, t=t, h=h).items()}
    out["nested_target"] = {"g": _names_of(g.submobjects, names), "h": _names_of(h.submobjects, names)}
    sc.play(M.FadeOut(g))
    out["nested_target"]["on"] = _on(sc, dict(p=p, r=r, a=a, b=b, t=t))

    sc = _fresh()  # an owner named through a group that holds it, an earlier item naming the owner itself
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    g = M.VGroup(p, r)
    outer = M.Group(g)
    sc.add(outer)
    sc.play(M.Indicate(g))
    sc.play(M.ReplacementTransform(p, t))
    out["alias"] = {"g": _names_of(g.submobjects, {id(t): "t", id(r): "r", id(p): "p"})}
    sc.play(M.FadeOut(outer))
    out["alias"]["on"] = _on(sc, dict(p=p, r=r, t=t))

    sc = _fresh()  # a node that draws itself inside the owner's structure, both written into
    p, q, a, t = M.Square(), M.Circle(), M.Dot(), M.Triangle()
    h = M.Square().add(a)
    g = M.VGroup(p, h)
    sc.add(g)
    sc.play(M.ReplacementTransform(p, q))
    sc.play(M.ReplacementTransform(a, t))
    names = {id(x): k for k, x in dict(p=p, q=q, a=a, t=t, h=h).items()}
    out["inner_drawn"] = {"g": _names_of(g.submobjects, names), "h": _names_of(h.submobjects, names)}
    sc.play(M.FadeOut(g))
    out["inner_drawn"]["on"] = _on(sc, dict(p=p, q=q, a=a, t=t, h=h))
    return out


def moved_after(s):
    """Row 4b: the owner moved after the replacement."""
    p, r, t, g, d = _placed()
    s.add(g, d)
    s.play(M.ReplacementTransform(p, t))
    s.play(g.animate.shift(M.UP))
    return {"t": _centre(t), "r": _centre(r), "p": _centre(p)}


def swap(s):
    """A structure-sensitive item after the replacement: `Swap` moves each operand to the next
    one's centre, so the owner's members in Manim's order decide the picture."""
    p, r, t, g, d = _placed()
    s.add(g, d)
    s.play(M.ReplacementTransform(p, t))
    s.play(M.Swap(g, d))
    return {"t": _centre(t), "r": _centre(r), "d": _centre(d)}


def remove_split(s):
    """`self.remove(r)` splits the listed `g` into its other members, so a later
    `self.remove(g)` takes nothing off: `t`, which Manim's replace wrote into `g`, stays."""
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    g = M.VGroup(p, r)
    s.add(g)
    s.play(M.ReplacementTransform(p, t))
    s.remove(r)
    s.remove(g)
    s.wait(1)
    return _on(s, {"p": p, "r": r, "t": t})


def emptied(s):
    """Manim's replace takes `t` out of `h`, its one member, so `h` is empty at the fade:
    the fade takes nothing off and `t` stays (in `g`)."""
    p, r, t = M.Square(), M.Circle(), M.Triangle()
    h, g = M.VGroup(t), M.VGroup(p, r)
    s.add(h, g)
    s.play(M.ReplacementTransform(p, t))
    _held("emptied", h, {})
    s.play(M.FadeOut(h))
    return _on(s, {"p": p, "r": r, "t": t})


def empty_fade(s):
    """Whether Manim 0.20.1 plays `FadeOut(VGroup())` (the empty operand's form)."""
    try:
        s.play(M.FadeOut(M.VGroup()))
    except Exception as e:  # noqa: BLE001 - recorded, not raised
        return {"raises": type(e).__name__}
    return {"raises": None}


def swap_group(s):
    """`Swap` of a Group holding a curve whose handles reach past its anchors: a Group
    places by all its points (a VGroup by its anchors), so the dot ends at the Group's
    centre, which a VGroup of the same members would not have."""
    p, t = M.Square(), M.Triangle().shift(2 * M.UP + 3 * M.LEFT)
    c = M.CubicBezier([2, 0, 0], [2, -4, 0], [4, -4, 0], [4, 0, 0])
    g, d = M.Group(p, c), M.Dot().shift(3 * M.RIGHT)
    s.add(g, d)
    s.play(M.ReplacementTransform(p, t))
    s.play(M.Swap(g, d))
    return {"t": _centre(t), "c": _centre(c), "d": _centre(d)}


def remove_split_d(s):
    """`remove_split` with a listed dot removed beside `g`: Manim's remove of `g` takes
    nothing off, and the dot goes off all the same."""
    p, r, t, d = M.Square(), M.Circle(), M.Triangle(), M.Dot()
    g = M.VGroup(p, r)
    s.add(g, d)
    s.play(M.ReplacementTransform(p, t))
    s.remove(r)
    s.remove(g, d)
    s.wait(1)
    return _on(s, {"p": p, "r": r, "t": t, "d": d})


def same_line(s):
    """A group made on its fade's line, holding another group, each written into."""
    p, q, w, t, u = M.Square(), M.Star(), M.Circle(), M.Triangle(), M.Dot()
    h = M.VGroup(q, w)
    g = M.VGroup(p, h)
    s.add(g)
    s.play(M.ReplacementTransform(p, t))
    s.play(M.ReplacementTransform(q, u))
    s.play(M.FadeOut(g))
    return _on(s, {"p": p, "q": q, "w": w, "t": t, "u": u})


def decided(s):
    """`a` replaced by `h = VGroup(q, w)`, then `q` by `u` in a play of its own, then a dot
    placed next to `g`, which holds `h` holding `u` by then."""
    a, b, q, w = M.Square(), M.Circle(), M.Star(), M.Triangle()
    u = M.Square().shift(4 * M.RIGHT)
    dot = M.Dot().shift(3 * M.DOWN)
    h = M.VGroup(q, w)
    g = M.VGroup(a, b)
    s.add(g, dot)
    s.play(M.ReplacementTransform(a, h))
    s.play(M.ReplacementTransform(q, u, run_time=2))
    s.play(dot.animate.next_to(g))
    return {"dot": _centre(dot)}


def guards(s):
    """The guards' cases (`test_owners`' guard tests): own0844 as written for Manim, which
    guard P1 #2 spares (what is on the scene at the end); and the read's
    `TransformFromCopy` whose padding reaches the scene, which guard (e) stops: its
    target's members after it (Manim's alignment pads them with a copy) and after a later
    replacement of its last member, which writes that slot."""
    out = {}
    sc = _fresh()
    x0, x1, x2, t1, t2 = M.Square(), M.Star(), M.Circle(), M.Triangle(), M.Star()
    g0 = M.VGroup(x1, x0, x2)
    g1 = M.VGroup(g0, x2)
    sc.add(g1, g0, x2)
    sc.play(M.FadeTransform(x0, t1))
    sc.play(M.Succession(M.TransformMatchingShapes(g0, x1), M.ReplacementTransform(x0, t2)))
    out["own0844"] = _on(sc, dict(x0=x0, x1=x1, x2=x2, t1=t1, t2=t2))
    sc = _fresh()
    x, y, z, p, q, t = M.Dot(), M.Square(), M.Star(), M.Circle(), M.Triangle(), M.Dot()
    g = M.VGroup(p, q)
    sc.play(M.TransformFromCopy(M.VGroup(x, y, z), g))
    names = {id(p): "p", id(q): "q", id(t): "t"}
    out["padded"] = {"g": _names_of(g.submobjects, names)}
    sc.play(M.ReplacementTransform(q, t))
    out["padded"]["after"] = _names_of(g.submobjects, names)
    return out


CASES = [plain, nested, chain, equation, taken_out, same_play, succession, row3, row9, row17, read_after,
         moved_after, variadic, both, drawn, ordered_after, three_branches, shared, quiet, review, review3, review4,
         guards, swap, remove_split, emptied, empty_fade, swap_group, remove_split_d, same_line, decided]


def _writable(case) -> bool:
    steps = case["steps"]
    first = next((i for i, (s, _) in enumerate(steps) if s == "play"), len(steps))

    def ok(a):
        return a["a"] != "Transform" and a.get("replace") is not False and all(ok(x) for x in a.get("anims", ()))

    return all(s == "play" for s, _ in steps[first:]) and all(ok(a) for _, arg in steps[first:] for a in arg)


def generated() -> tuple[list, dict]:
    spec = importlib.util.spec_from_file_location("generate", Path(__file__).resolve().parent / "generate.py")
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    # The generator's transform weights are 2, 5, 2, 2, 1, 1 in this order.
    gen.TRANSFORMS = ["ReplacementTransform", "ReplacementTransform", "TransformFromCopy", "FadeTransform",
                      "ReplacementTransform", "TransformMatchingShapes"]
    rng, cases, excluded = random.Random(SEED), [], {}
    for n in range(TRIES):
        case = gen.generate(rng, n)
        case["name"] = f"own{n:04d}"
        if not _writable(case):
            excluded["unwritable"] = excluded.get("unwritable", 0) + 1
            continue
        try:
            case["after"] = gen.play_case(case)
        except gen.Excluded as e:
            excluded[str(e)] = excluded.get(str(e), 0) + 1
            continue
        cases.append(case)
    return cases, excluded


def main() -> None:
    import subprocess
    import sys

    spec = importlib.util.spec_from_file_location("generate", Path(__file__).resolve().parent / "generate.py")
    gen = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gen)
    gen.require_hash_seed()
    tex = {t: subprocess.run([t, "--version"], capture_output=True, text=True, check=True).stdout.splitlines()[0]
           for t in ("latex", "dvisvgm")}  # the TeX MathTex compiles through (generate.py's docstring)
    only = sys.argv[1:]  # case names: those entries rewritten, the rest of the file kept as it is
    if only:
        out = json.loads(OUT.read_text())
        for case in CASES:
            if case.__name__ in only:
                s = _Scene()
                s.setup()
                out[case.__name__] = case(s)
        out["held"].update(HELD)  # the members the selected cases record, beside the rest
        out["hash_seed"], out["tex"] = gen.HASH_SEED, tex
        OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
        print(f"{only} -> {OUT.name}")
        return
    out = {"manim": M.__version__, "generator": "python/palladion/timeline/tests/scenelist_gen/owners_manim.py",
           "hash_seed": gen.HASH_SEED, "tex": tex}
    for case in CASES:
        s = _Scene()
        s.setup()
        out[case.__name__] = case(s)
    out["held"] = HELD
    out["seed"], out["tried"] = SEED, TRIES
    out["cases"], out["excluded"] = generated()
    OUT.write_text(json.dumps(out, separators=(",", ":")) + "\n")
    print(f"{len(out['cases'])} cases of {TRIES} (excluded {out['excluded']}) -> {OUT.name}")


if __name__ == "__main__":
    main()
