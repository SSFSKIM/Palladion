"""The owners table and the refusal of a later use of an owner Manim wrote into (C3 V3,
`timeline/owners.py`; the owner-over-time note's first head).

Each refusal case is written once, as a function that builds the scene with the refused
item, or, given the refusal's remedy as its message words it, with that text in its
place (`eval`): the test asserts the refusal and its message, then applies the remedy
and builds. A remedy is a sentence (the members to write in place of the owner, an
order, the foreground entries to take out); `_worded` applies an owner's as worded. Where the pinned Manim's result for the unported scene is recorded
(`scenelist_gen/owners_manim.json`, made by `scenelist_gen/owners_manim.py`: the tests
never import Manim), the remedy's members are Manim's, and the remedied scene's end is
compared with Manim's on `pld-ir`: what is on screen per object, or where a placed dot
ends (not for the equation, whose glyphs `pld-ir` alone does not typeset). Rows of the note's case table that
name no owner Manim wrote into build to the bytes they built to before the table
existed. A generated check takes the timelines of the scene-list record and of the owner
cases that the SDK can write, applies every refusal's remedy as worded until the scene
builds, and judges a fade of each group at the end against the pinned Manim: refused
exactly where Manim's members of it are not what was authored.
"""

from __future__ import annotations

import json
import runpy
from pathlib import Path

import numpy as np
import pytest

import palladion.timeline as TL
from palladion import (
    LEFT, RIGHT, UP, AnimationGroup, Hold, Circle, Circumscribe, Dot, FadeIn, FadeOut, FadeTransform, FadeTransformPieces,
    Flash, Group, Indicate, LaggedStart, LaggedStartMap, MathTex, Parallel, ReplacementTransform, Sequential, Square,
    Star, Succession, TransformFromCopy, TransformMatchingShapes, Triangle, VGroup, Wait,
)
from palladion.animation import Add
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline import owners as O
from palladion.timeline import scenelist as SL
from palladion.timeline.compile import Compiler
from palladion.timeline.tests.test_scenelist import CASES as RECORD_CASES, GENERATED

MANIM = json.loads((Path(__file__).parent / "scenelist_gen" / "owners_manim.json").read_text())


def scene(*added, timeline):
    s = TL.Scene(fps=30)
    s.add(*added)
    s.timeline = timeline
    return s


def keyed(**handles):
    for k, h in handles.items():
        h.node.key = k
    return handles


def at(item) -> str:
    return f"{item.site[0]}:{item.site[1]}"


_EVALS = [0]


def _ev(text: str):
    """`eval(text)` in the caller's scope, its source kept (`linecache`) as a file's is,
    so a refusal of what it makes names its handles as the text does."""
    import linecache
    import sys

    _EVALS[0] += 1
    name = f"<remedy {_EVALS[0]}>"
    linecache.cache[name] = (len(text), None, [text + "\n"], name)
    frame = sys._getframe(1)
    return eval(compile(text, name, "eval"), frame.f_globals, frame.f_locals)  # noqa: S307


def refused(s) -> O.OwnerRefused:
    with pytest.raises(O.OwnerRefused) as e:
        s.to_wire()
    return e.value


def _worded(call: str, err: O.OwnerRefused) -> str:
    """`call` with the owner refusal's remedy applied as its sentence words it: the group
    of Manim's members written in place of the owner wherever the call names it, the
    handle the call names written out as a group of its members where the owner is
    reached only through it."""
    import re

    assert err.replacement is not None, str(err)
    assert f"write `{err.replacement}` in place of `{err.owner_text}` wherever this" in str(err), str(err)

    def sub(text, old, new):
        out, n = re.subn(rf"(?<![\w.\]]){re.escape(old)}(?![\w\[])", lambda _: new, text)
        return out, n

    out, n = sub(call, err.owner_text, err.replacement)
    if n:
        return out
    assert err.path and f"writing `{err.named}` out as a group of its members" in str(err), str(err)

    def expand(h, text, path):
        if not path:
            return err.replacement
        members = O._members_now(h)
        cls = "VGroup" if type(h).__name__ == "VGroup" else "Group"
        return f"{cls}({', '.join(expand(m, f'{text}[{i}]', path[1:]) if i == path[0] else f'{text}[{i}]' for i, m in enumerate(members))})"

    out, n = sub(call, err.named, expand(err.root, err.named, err.path))
    assert n, (call, str(err))
    return out


def _applied(make, call: str, limit: int = 4) -> tuple[str, list]:
    """`make(fix)` remedied as worded until it builds: the call that builds, and the
    refusals met."""
    met = []
    for _ in range(limit):
        try:
            (make(call) if met else make()).to_wire()
            return call, met
        except O.OwnerRefused as e:
            met.append(e)
            call = _worded(call, e)
    pytest.fail(f"still refused: {met[-1]}")


def placed():
    """`t` placed away from `p`, so a read that follows one or the other differs."""
    p, r, t = Square(), Circle().shift(3 * RIGHT), Triangle().shift(2 * UP + 3 * LEFT)
    return p, r, t, VGroup(p, r), Dot()


# -- the cases (each: the scene, its handles and the items its message names) ---------------
def plain(fix=None):
    """Row 1."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t), dict(rt=rt, out=out)


def nested(fix=None):
    a, p, r, t = Dot(), Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(Group(a, g))
    return scene(a, g, timeline=Sequential(rt, out)), keyed(a=a, p=p, r=r, t=t), dict(rt=rt, out=out)


def chain(fix=None):
    q0, q1, q2 = Square(), Circle(), Dot()
    q = VGroup(q0, q1, q2)
    a3, a3b, a3c = Triangle(), Star(), Square()
    r1 = ReplacementTransform(q[2], a3)
    r2 = ReplacementTransform(a3, a3b)
    r3 = ReplacementTransform(a3b, a3c)
    out = _ev(fix) if fix else FadeOut(q)
    handles = keyed(q0=q0, q1=q1, q2=q2, a3=a3, a3b=a3b, a3c=a3c)
    return scene(q, timeline=Sequential(r1, r2, r3, out)), handles, dict(r1=r1, r2=r2, r3=r3, out=out)


def equation(fix=None):
    """Row 14: a part of an equation replaced, then the equation named."""
    eq, t = MathTex("a^2", "+", "b^2"), MathTex("c")
    rt = ReplacementTransform(eq[0], t)
    out = _ev(fix) if fix else FadeOut(eq)
    return scene(eq, timeline=Sequential(rt, out)), {}, dict(rt=rt, out=out)


def taken_out(fix=None):
    """Manim's replace takes its target out of each list it searches: `h` loses `t`."""
    p, r, t, x = Square(), Circle(), Triangle(), Star()
    h, g = VGroup(t, x), VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(h)
    return scene(h, g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, x=x), dict(rt=rt, out=out)


def same_play(fix=None):
    """A fade of the owner in the replacement's own play: Manim's clean-ups run in order,
    so the fade's takes off what the replacement wrote."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = FadeOut(g)
    timeline = Sequential(rt, _ev(fix)) if fix else Sequential(Parallel(rt, out))
    return scene(g, timeline=timeline), keyed(p=p, r=r, t=t), dict(rt=rt, out=out)


def read_after(fix=None):
    """Row 4: a placement that reads the owner after the edge."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else d.animate.next_to(g, UP)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(d=d), dict(rt=rt, out=out)


def moved_after(fix=None):
    """Row 4b: the owner moved after the edge."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else g.animate.shift(UP)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(t=t, r=r), dict(rt=rt, out=out)


def row3(fix=None):
    p, r, t, u = Square(), Circle(), Triangle(), Square()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, VGroup(t, u))
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, FadeOut(t), out)), keyed(p=p, r=r, t=t, u=u), dict(rt=rt, out=out)


def row9(fix=None):
    p, r, q, t = Square(), Circle(), Star(), Triangle()
    g, h = VGroup(p, r), VGroup(p, q)
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, h, timeline=Sequential(rt, out)), keyed(p=p, r=r, q=q, t=t), dict(rt=rt, out=out)


def row17(fix=None):
    p, r, t, u = Square(), Circle(), Triangle(), Star()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    ru = ReplacementTransform(r, u)
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(Parallel(rt, ru), out)), keyed(p=p, r=r, t=t, u=u), dict(rt=rt, ru=ru, out=out)


def variadic(fix=None):
    """A fade of the owner and another object in one call: only the owner's operand is rewritten."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(g, d)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, d=d), dict(rt=rt, out=out)


def both(fix=None):
    """A fade of a group of two owners, each written into: the remedy writes both."""
    p, r, q, w, t, u = Square(), Circle(), Square(), Circle(), Triangle(), Star()
    g, h = VGroup(p, r), VGroup(q, w)
    pair = Group(g, h)
    rt, ru = ReplacementTransform(p, t), ReplacementTransform(q, u)
    out = _ev(fix) if fix else FadeOut(pair)
    return (scene(pair, timeline=Sequential(rt, ru, out)), keyed(p=p, r=r, q=q, w=w, t=t, u=u),
            dict(rt=rt, ru=ru, out=out))


def drawn(fix=None):
    """An owner that draws itself beside its members: no group of members stands for it,
    so the fade names the target beside it."""
    p, r, t = Square(), Circle(), Triangle()
    g = Square().add(p, r)
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, out)), keyed(g=g, p=p, r=r, t=t), dict(rt=rt, out=out)


def group_target(fix=None):
    """A `Group` written into a `VGroup` (as Manim's replace does): the remedy's group takes it."""
    p, r, t, u = Square(), Circle(), Triangle(), Star()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, Group(t, u))
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, u=u), dict(rt=rt, out=out)


def rebound(bound=False, fix=None):
    """The target's name bound to another object after the replacement (`bound`: the
    target bound to a name of its own at its replacement, as the refusal asks)."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    if bound:
        kept = t
        rt = ReplacementTransform(p, kept)
    else:
        rt = ReplacementTransform(p, t)
    t = Star()  # noqa: F841 (the name no longer names the target)
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, out)), dict(rt=rt, out=out)


def _group_of(kind):
    def make(fix=None):
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        rt = ReplacementTransform(p, t)
        out = _ev(fix) if fix else {"flash": lambda: Flash(g), "circumscribe": lambda: Circumscribe(g),
                                     "lagged_map": lambda: LaggedStartMap(FadeOut, g)}[kind]()
        return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t), dict(rt=rt, out=out)

    make.__name__ = kind
    make.__doc__ = "An animation group of the owner's: its own constructor's operand is the owner."
    return make


flash, circumscribe, lagged_map = _group_of("flash"), _group_of("circumscribe"), _group_of("lagged_map")


# The call each case's refused item is written as.
CALLS = {"plain": "FadeOut(g)", "nested": "FadeOut(Group(a, g))", "chain": "FadeOut(q)", "equation": "FadeOut(eq)",
         "taken_out": "FadeOut(h)", "same_play": "FadeOut(g)", "read_after": "d.animate.next_to(g, UP)",
         "moved_after": "g.animate.shift(UP)", "row3": "FadeOut(g)", "row9": "FadeOut(g)", "row17": "FadeOut(g)",
         "variadic": "FadeOut(g, d)", "both": "FadeOut(pair)", "drawn": "FadeOut(g)", "group_target": "FadeOut(g)",
         "flash": "Flash(g)", "circumscribe": "Circumscribe(g)", "lagged_map": "LaggedStartMap(FadeOut, g)"}

# The message's parts and the remedy as worded, per case: (what it names, the edge's words,
# Manim's members, the call once every refusal met is remedied as worded; None: no group of
# members stands for the owner, so no remedy is written).
REFUSED = {
    "plain": ("FadeOut at {out} names its subject `g`, a VGroup",
              "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
              "Manim's `g` holds [t, g[1]]", "FadeOut(VGroup(t, g[1]))"),
    "nested": ("FadeOut at {out} names its subject `Group(a, g)`, whose member `Group(a, g)[1]` is `g`, a VGroup",
               "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
               "Manim's `g` holds [t, g[1]]", "FadeOut(Group(a, VGroup(t, g[1])))"),
    "chain": ("FadeOut at {out} names its subject `q`, a VGroup",
              "the replacements at {r1}, {r2}, {r3} wrote into its slot 2 in turn: `q[2]` → `a3` → `a3b` → `a3c`",
              "Manim's `q` holds [q[0], q[1], a3c]", "FadeOut(VGroup(q[0], q[1], a3c))"),
    "equation": ("FadeOut at {out} names its subject `eq`, a MathTex",
                 "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `eq[0]` was",
                 "Manim's `eq` holds [t, eq[1], eq[2]]", "FadeOut(VGroup(t, eq[1], eq[2]))"),
    "taken_out": ("FadeOut at {out} names its subject `h`, a VGroup",
                  "the ReplacementTransform at {rt} took `t` out of it (Manim's `Scene.replace` takes its target out "
                  "of each list it searches)", "Manim's `h` holds [h[1]]", "FadeOut(VGroup(h[1]))"),
    "same_play": ("FadeOut at {out} names its subject `g`, which its clean-up takes off at the end of its play",
                  "before that clean-up, in the same play, the ReplacementTransform at {rt} wrote `t` into its slot 0",
                  "takes off what `g` holds by then, [t, g[1]]", "FadeOut(VGroup(t, g[1]))"),
    "read_after": ("`.animate` at {out} names its argument `g`, a VGroup",
                   "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                   "Manim's `g` holds [t, g[1]]", "d.animate.next_to(VGroup(t, g[1]), UP)"),
    "moved_after": ("`.animate` at {out} names its subject `g`, a VGroup",
                    "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                    "Manim's `g` holds [t, g[1]]", "VGroup(t, g[1]).animate.shift(UP)"),
    "row3": ("FadeOut at {out} names its subject `g`, a VGroup",
             "the ReplacementTransform at {rt} wrote `VGroup(t, u)` into its slot 0, where `p` was",
             "Manim's `g` holds [VGroup(t, u), g[1]]", "FadeOut(VGroup(VGroup(t, u), g[1]))"),
    "row9": ("FadeOut at {out} names its subject `g`, a VGroup",
             "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
             "Manim's `g` holds [t, g[1]]", "FadeOut(VGroup(t, g[1]))"),
    "variadic": ("FadeOut at {out} names its subject `g`, a VGroup",
                 "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                 "Manim's `g` holds [t, g[1]]", "FadeOut(VGroup(t, g[1]), d)"),
    "both": ("FadeOut at {out} names its subject `pair`, through its member `pair[0]`, a VGroup",
             "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
             "Manim's `pair[0]` holds [t, pair[0][1]]", "FadeOut(Group(VGroup(t, pair[0][1]), VGroup(u, pair[1][1])))"),
    "drawn": ("FadeOut at {out} names its subject `g`, a Square",
              "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
              "Manim's `g` holds [t, g[2]]", None),
    "group_target": ("FadeOut at {out} names its subject `g`, a VGroup",
                     "the ReplacementTransform at {rt} wrote `Group(t, u)` into its slot 0, where `p` was",
                     "Manim's `g` holds [Group(t, u), g[1]]", "FadeOut(Group(Group(t, u), g[1]))"),
    "flash": ("Flash at {out} names its subject `g`, a VGroup",
              "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
              "Manim's `g` holds [t, g[1]]", "Flash(VGroup(t, g[1]))"),
    "circumscribe": ("Circumscribe at {out} names its subject `g`, a VGroup",
                     "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                     "Manim's `g` holds [t, g[1]]", "Circumscribe(VGroup(t, g[1]))"),
    "lagged_map": ("LaggedStartMap at {out} names its subject `g`, a VGroup",
                   "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                   "Manim's `g` holds [t, g[1]]", "LaggedStartMap(FadeOut, VGroup(t, g[1]))"),
    "row17": ("FadeOut at {out} names its subject `g`, a VGroup",
              "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was; the ReplacementTransform "
              "at {ru} wrote `u` into its slot 1, where `r` was",
              "Manim's `g` holds [t, u]", "FadeOut(VGroup(t, u))"),
}
MAKERS = {f.__name__: f for f in (plain, nested, chain, equation, taken_out, same_play, read_after, moved_after, row3,
                                  row9, row17, variadic, both, drawn, group_target, flash, circumscribe, lagged_map)}


def build_case(name, fix=None):
    """The case's scene, its handles and items, and (given a remedy) its wire."""
    if name == "equation":
        with using_measure_provider(FakeStructures()):
            s, handles, items = MAKERS[name](fix)
            return s, handles, items, s.to_wire() if fix is not None else None
    s, handles, items = MAKERS[name](fix)
    return s, handles, items, s.to_wire() if fix is not None else None


@pytest.mark.parametrize("name", list(REFUSED))
def test_a_later_use_of_an_owner_manim_wrote_into_is_refused_and_its_remedy_builds(name):
    """The refusal names the edge and its line, which member of what the author named is
    the edited owner, Manim's members of it (checked against the pinned Manim's where
    recorded), and the remedy: those members to write in place of the owner. Applied as
    worded (and each further refusal it meets, an owner the first did not name), it
    builds. An owner that draws itself has no group of members to stand for it: the
    sentence says so, and no remedy is written."""
    import contextlib

    def provider():
        return using_measure_provider(FakeStructures()) if name == "equation" else contextlib.nullcontext()

    with provider():
        s, handles, items = MAKERS[name]()
        err = refused(s)
    lead, edge, members, remedy = REFUSED[name]
    sites = {k: at(v) for k, v in items.items()}
    msg = str(err)
    for part in (lead.format(**sites), edge.format(**sites), members.format(**sites)):
        assert part in msg, f"{part!r} not in {msg!r}"
    if name in MANIM["held"]:  # the owner's members, as the pinned Manim holds them after the replacements
        assert f"[{', '.join(MANIM['held'][name])}]" in msg
    if remedy is None:
        assert err.replacement is None and "No group of members stands for" in msg
        return
    call = _worded(CALLS[name], err)
    with provider():
        try:
            MAKERS[name](call)[0].to_wire()
        except O.OwnerRefused as again:
            # `pair[1]`, the second owner the fade names, refused in its turn: in the remedied
            # call (an `eval`'s text here, not the file's) its target's name is not provably
            # its own, so the sentence asks for a name: the one the account gives is written
            assert name == "both" and again.owner_text == "pair[1]", str(again)
            assert "Manim's `pair[1]` holds [u, pair[1][1]]" in str(again)
            call = call.replace("pair[1])", "VGroup(u, pair[1][1]))")
            MAKERS[name](call)[0].to_wire()
    assert call == remedy  # as worded, it builds


# -- what the remedied scenes draw, against Manim's -----------------------------------------
def _evaluated(pld_ir, s):
    from palladion.animation.tests.golden import Evaluated

    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    return ev, len(ev.frames) - 1


@pytest.mark.parametrize("name", ["plain", "nested", "chain", "taken_out", "same_play", "row3", "row9", "row17",
                                  "variadic", "both"])
def test_a_remedied_scene_ends_with_manims_objects_on_screen(name, pld_ir):
    """What is on screen at the end, per object, is Manim's for the scene as written for
    it. Row 9's `p`, which Manim keeps in `h` wearing `t`'s shape, is the note's named
    difference (rows 6 and 12) and is not compared."""
    s, handles, _, _ = build_case(name, REFUSED[name][3])
    ev, last = _evaluated(pld_ir, s)
    want = {k: v for k, v in MANIM[name].items() if not (name == "row9" and k == "p")}
    got = {k: ev.visible(k, last) for k in want}
    assert got == want


def test_a_remedied_read_places_the_dot_where_manim_does(pld_ir):
    """Manim's placement after the edge follows `[t, r]`; so does the remedy (the
    unremedied one follows `p`, 2 units lower)."""
    s, _, _, _ = build_case("read_after", REFUSED["read_after"][3])
    ev, last = _evaluated(pld_ir, s)
    pts = ev.points("d", last)
    centre = 0.5 * (pts.min(axis=0) + pts.max(axis=0))
    np.testing.assert_allclose(centre, MANIM["read_after"], atol=1e-6)


def test_a_remedied_move_moves_what_manims_owner_holds(pld_ir):
    s, _, _, _ = build_case("moved_after", REFUSED["moved_after"][3])
    ev, last = _evaluated(pld_ir, s)
    for k in ("t", "r"):
        pts = ev.points(k, last)
        np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0))[:2], MANIM["moved_after"][k][:2],
                                   atol=1e-6)


# -- what is not refused ----------------------------------------------------------------------
def test_an_empty_succession_builds():
    """The SDK plays an empty group (Manim raises): it has no list effect, and the model
    runs (a replacement is in the timeline) past it."""
    p, r, t = Square(), Circle(), Triangle()
    s = scene(VGroup(p, r), timeline=Sequential(Succession(), ReplacementTransform(p, t), Wait(1)))
    assert Compiler(s).owners.scene_list is not None
    s.to_wire()


def test_a_target_with_no_stable_name_is_asked_for_and_binding_one_builds():
    """`t` names another object at the fade: no remedy is written with it (nor with an
    expression standing in for the target); the message asks for the target bound to a
    name at its replacement, and with it bound the remedy names it and builds."""
    s, it = rebound()
    err = refused(s)
    assert (f"write `VGroup(<the target of the ReplacementTransform at {at(it['rt'])}>, g[1])` in place of `g` "
            "wherever this FadeOut names it, binding each target named `<...>` to a name at its replacement and "
            "writing that name") in str(err)
    s, it = rebound(bound=True)
    err = refused(s)
    assert err.replacement == "VGroup(kept, g[1])"
    rebound(bound=True, fix=_worded("FadeOut(g)", err))[0].to_wire()


def test_nothing_reaches_the_removed_covered_fade():
    """A fade that names the targets beside the owner (`FadeOut(g, t)`) is refused as any
    other use of an owner Manim wrote into, whether or not the source may come back
    (`FadeIn(p)`): no exception covers it (the covered fade is removed). An owner that
    draws itself gets the sentence for it; one that does not, its members to write, and
    that remedy, as worded, builds."""
    assert not any(hasattr(O, f) for f in ("_covered", "_reintroduced", "_brings", "_added", "_plain_fade"))

    def make(grouped, back, fix=None):
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(Square(), p, r) if grouped else Square().add(p, r)
        out = _ev(fix) if fix else FadeOut(g, t)
        return scene(g, timeline=Sequential(ReplacementTransform(p, t), *([FadeIn(p)] if back else []), out))

    for back in (True, False):
        err = refused(make(False, back))
        assert err.replacement is None and "write its own drawing as a member of a group" in str(err)
        err = refused(make(True, back))
        assert err.replacement == "VGroup(g[0], t, g[2])"
        make(True, back, _worded("FadeOut(g, t)", err)).to_wire()


def test_a_fade_of_several_owners_names_each_in_turn():
    """`FadeOut(g, h)` packs its operands into one group: the refusal names the first
    owner Manim wrote into and its members; with that remedy as worded, the next refusal
    names the other, and with both the fade builds."""
    def make(fix=None):
        p, r, q, w, t, u = Square(), Circle(), Square(), Circle(), Triangle(), Star()
        g, h = VGroup(p, r), VGroup(q, w)
        out = _ev(fix) if fix else FadeOut(g, h)
        return scene(g, h, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(q, u), out))

    err = refused(make())
    assert err.owner_text == "g" and err.replacement == "VGroup(t, g[1])"
    again = refused(make(_worded("FadeOut(g, h)", err)))
    assert again.owner_text == "h" and "Manim's `h` holds [u, h[1]]" in str(again)
    make("FadeOut(VGroup(t, g[1]), VGroup(u, h[1]))").to_wire()


def test_a_replace_before_the_timeline_is_played_on_manims_list():
    """`s.replace(a, b)` before the timeline is applied to Manim's list as `add` left it
    (`eq` dissolved by `add(eq[1])`), not to the SDK's: the replacement of `eq[0]` finds it
    on the top level, so `eq` is not written into and its fade builds."""
    with using_measure_provider(FakeStructures()):
        eq, t, a, b = MathTex("a", "+", "b"), Triangle(), Square(), Circle()
        s = TL.Scene(fps=30)
        s.add(eq)
        s.add(eq[1])
        s.add(a)
        s.replace(a, b)
        s.timeline = Sequential(ReplacementTransform(eq[0], t), FadeOut(eq))
        s.to_wire()


def test_the_foreground_list_is_manims():
    """`remove_foreground_mobjects(eq[1])` breaks `eq` apart on Manim's foreground list,
    and the next `add` breaks the scene list's `eq` apart, so the replacement of `eq[0]`
    writes on the top level and the fade of `eq` builds."""
    with using_measure_provider(FakeStructures()):
        eq, t, a = MathTex("a", "+", "b"), Triangle(), Square()
        s = TL.Scene(fps=30)
        s.add_foreground_mobject(eq)
        s.remove_foreground_mobjects(eq[1])
        s.add(a)
        s.timeline = Sequential(ReplacementTransform(eq[0], t), FadeOut(eq))
        s.to_wire()


def test_a_timeline_that_writes_into_no_list_runs_no_model():
    """Without a replacement the table is known empty: the model is not run."""
    s = scene(Square(), timeline=Sequential(*[Wait(1) for _ in range(1500)]))
    assert Compiler(s).owners.scene_list is None


def test_what_a_fade_only_reads_is_read_at_its_start():
    """The fade's destination is read as it starts, before the replacement's clean-up in
    the same play; its clean-up takes off only `d`."""
    p, r, t, g, d = placed()
    scene(g, d, timeline=Parallel(ReplacementTransform(p, t), FadeOut(d, target_position=g))).to_wire()


def test_a_part_added_on_its_own_dissolves_manims_equation():
    """`s.add(eq); s.add(eq[1])`: Manim's list holds the parts, not `eq`, so its replace
    of `eq[0]` writes into no member list of `eq` (the pinned Manim keeps `eq` as authored)."""
    with using_measure_provider(FakeStructures()):
        eq, t = MathTex("a", "+", "b"), Triangle()
        s = TL.Scene(fps=30)
        s.add(eq)
        s.add(eq[1])
        s.timeline = Sequential(ReplacementTransform(eq[0], t), FadeOut(eq))
        s.to_wire()


def test_an_unordered_use_is_ordered_then_remedied_with_the_members_after_that_replacement():
    """The solve places the replacement and the indication of `g` (each after an elastic
    hold): the model refuses the pair, naming both and the Sequential that orders them.
    Ordered as worded, the indication reads Manim's `g` between the two replacements, and
    the owner's remedy, as worded, builds."""
    from palladion.timeline.scenelist import OrderRefused

    def make(ordered: bool, fix=None):
        p, r, t, u = Square(), Circle(), Triangle(), Star()
        g = VGroup(p, r)
        rt, ind, ru = ReplacementTransform(p, t), _ev(fix) if fix else Indicate(g), ReplacementTransform(t, u)
        first, second = Sequential(Hold(), rt), Sequential(Hold(), ind)
        both = Sequential(first, second) if ordered else Parallel(first, second)
        return scene(g, timeline=Sequential(both, ru)), (rt, ind, first, second, t, r)

    s, (rt, ind, first, second, _, _) = make(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    msg = str(e.value)
    assert f"ReplacementTransform at {at(rt)} and Indicate at {at(ind)}" in msg
    assert f"Order them with a Sequential: Sequential(Sequential at {at(first)}, Sequential at {at(second)})" in msg
    s, (_, _, _, _, t, r) = make(True)
    err = refused(s)
    assert _worded("Indicate(g)", err) == "Indicate(VGroup(t, g[1]))" and list(err.members) == [t, r]
    assert MANIM["held"]["ordered_after"] == ["t", "g[1]"]
    make(True, "Indicate(VGroup(t, g[1]))")[0].to_wire()


def three_branches(how: str, fix=None):
    """Three edits of the lists before a replacement: `ordered` in a Sequential (1, 3, 5
    s); `timed`, a Parallel whose waits fix the same times before the solve, its adds
    `FadeIn`s (`timed_add`: `Add`s, a kind the windows are not allowed); `placed`, a
    Parallel whose branches the solve places (each after an elastic hold)."""
    p, q, r, t = Square(), Circle(), Triangle(), Star()
    j, h = VGroup(r, t), VGroup(p, q)
    if how == "ordered":
        first = Sequential(Wait(1), Indicate(j, remover=True), Wait(2), Add(j), Wait(2), Add(h))
    else:
        lead = (lambda k: Wait(k)) if how.startswith("timed") else (lambda k: Hold())
        add = FadeIn if how == "timed" else Add
        first = Parallel(Sequential(lead(5), add(h)), Sequential(lead(1), Indicate(j, remover=True)),
                         Sequential(lead(3), add(j)))
    out = _ev(fix) if fix else FadeOut(j)
    return scene(j, q, timeline=Sequential(first, ReplacementTransform(p, t), out)), keyed(p=p, q=q, r=r, t=t)


def test_branches_the_solve_places_are_refused_where_a_replacement_reads_their_order():
    """Placed by the solve, the order of the three changes where the replacement writes
    (Manim's replace takes `t` out of `j` when `j` is on the scene): refused, naming two
    of them and the Sequential that orders them. Timed by their waits, the same Parallel
    is played in the order of its times, as the Sequential is: the same refusal of the
    fade, with the same remedy."""
    from palladion.timeline.scenelist import OrderRefused

    for how in ("placed", "timed_add"):  # the solve's placing; a kind the windows are not allowed
        s, _ = three_branches(how)
        with pytest.raises(OrderRefused, match="Order them with a Sequential"):
            s.to_wire()
    assert refused(three_branches("timed")[0]).replacement == refused(three_branches("ordered")[0]).replacement


def test_three_branches_ordered_draw_manims_picture(pld_ir):
    """Ordered as the waits order them, the fade of `j` is refused (Manim's `j` lost `t`),
    and its remedy, as worded, draws Manim's picture: `t` stays."""
    s, _ = three_branches("ordered")
    err = refused(s)
    s, _ = three_branches("ordered", _worded("FadeOut(j)", err))
    ev, last = _evaluated(pld_ir, s)
    assert {k: ev.visible(k, last) for k in "pqrt"} == MANIM["three_branches"]


# -- the order rule through the compile ----------------------------------------------------
def shared(placed: bool, ordered: bool = False):
    """`m` and `E` share `b`; `FadeOut(c)` and `FadeIn(m)`, then
    `ReplacementTransform(s, t)`, which writes at the top level when the fade out comes
    first and into `E` otherwise (the pinned Manim's dry run, `owners_manim.json`'s
    `shared`). `placed`: each branch after an elastic hold, so the solve orders them;
    else after waits of 1 and 3 s, whose times order them."""
    s, b, c, t = Square(), Circle(), Dot(), Triangle()
    E = VGroup(s, b)
    m = VGroup(b, c)
    lead = (lambda k: Hold()) if placed else (lambda k: Wait(k))
    first, second = Sequential(lead(1), FadeOut(c)), Sequential(lead(3), FadeIn(m))
    both = Sequential(first, second) if ordered else Parallel(first, second)
    sc = scene(m, E, timeline=Sequential(both, ReplacementTransform(s, t)))
    return sc, (first, second)


def test_edits_the_solve_orders_are_refused_naming_the_chain_that_joins_them_and_the_remedy_builds():
    from palladion.timeline.scenelist import OrderRefused

    sc, (first, second) = shared(placed=True)
    with pytest.raises(OrderRefused) as e:
        sc.to_wire()
    msg = str(e.value)
    assert f"FadeOut at {at(first.items[1])} through `c` and `b` in `m`, `b` and `s` in `VGroup(s, b)`" in msg
    assert f"FadeIn at {at(second.items[1])} through `b` in `m`, `b` and `s` in `VGroup(s, b)`" in msg
    assert e.value.remedy == f"Sequential(Sequential at {at(first)}, Sequential at {at(second)})"
    assert f"Order them with a Sequential: {e.value.remedy}" in msg


def test_the_order_remedy_as_worded_builds_a_package(pld_ir):
    _package(pld_ir, shared(placed=True, ordered=True)[0])


def test_edits_a_parallel_of_constant_lengths_orders_build():
    """With waits (lengths of whole frames, no anchor) the Parallel is ordered by its
    times, as Manim's play is: nothing is left to the solve, and it builds."""
    shared(placed=False)[0].to_wire()


def test_a_parallel_of_a_fade_and_a_create_that_share_nothing_with_the_replacement_builds():
    """`FadeIn(eq)` reaches the replacement's part, `Create(axes)` does not: both orders
    build, timed by constant lengths or placed by the solve."""
    from palladion import Axes, Create

    with using_measure_provider(FakeStructures()):
        for placed in (False, True):
            eq, t, axes = MathTex("a^2", "+", "b^2"), MathTex("c"), Axes()
            lead = (lambda: Hold()) if placed else (lambda: Wait(0))
            s = scene(timeline=Sequential(Parallel(Sequential(lead(), FadeIn(eq, run_time=1)),
                                                   Sequential(lead(), Create(axes, run_time=2))),
                                          ReplacementTransform(eq[0], t)))
            s.to_wire()


# -- the HIGH read's cases (each checked against the pinned Manim: `owners_manim.json`'s `review`)
REVIEW = MANIM["review"]


def _package(pld_ir, s):
    """The scene built to a package: a remedy builds through the build's solve, not only
    to the wire."""
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr


def _named(err, **handles) -> list:
    names = {id(h): k for k, h in handles.items()}
    return [names.get(id(m), "?") for m in err.members]


def test_b7_a_foreground_group_is_on_manims_list_twice():
    """`add_foreground_mobject(g)` puts `g` on Manim's list twice (the add, and the
    foreground put back on top): the replacement of `g` takes the first, and the
    replacement of `p` writes `u` into the second `g`, so the fade of `g` is refused."""
    p, q, t1, t2, u = Square(), Circle(), Triangle(), Star(), Dot()
    g, t = VGroup(p, q), VGroup(t1, t2)
    s = TL.Scene(fps=30)
    s.add_foreground_mobject(g)
    assert [x is g for x in s._manim_list] == [True] * len(REVIEW["b7"]["mobjects_first"])
    s.timeline = Sequential(ReplacementTransform(g, t), ReplacementTransform(p, u), FadeOut(g))
    assert _named(refused(s), u=u, q=q) == REVIEW["b7"]["g"]


def test_b8_manims_remove_takes_off_only_what_it_is_given():
    """Manim's `Scene.remove` removes its arguments by identity: a fresh `VGroup(p)` is on
    no list, so nothing leaves, and the replacement of `p` writes into `g`."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    s = TL.Scene(fps=30)
    s.add_foreground_mobject(g)
    s.remove(VGroup(p))
    s.timeline = Sequential(ReplacementTransform(p, t), FadeOut(g))
    assert _named(refused(s), t=t, r=r) == REVIEW["b8"]["g"]


def test_b9_a_replace_before_the_timeline_runs_manims_search_on_manims_lists():
    """Manim's list holds `eq`'s parts (`add(eq[1])` dissolved it), so its replace of `p`
    by `x` finds `p` on the top level and leaves `h` holding `x`; the SDK's own search
    (over its handles, `eq` whole) takes `x` out of `h`. The second replacement of `x`
    writes into Manim's `h`, so the fade of `h` is refused."""
    with using_measure_provider(FakeStructures()):
        x, y, p, u, v = Square(), Circle(), Square(), Triangle(), Star()
        h, eq = VGroup(x, y), MathTex("a", "+", "b")
        eq.add(p)
        s = TL.Scene(fps=30)
        s.add(h, eq)
        s.add(eq[1])
        s.replace(p, x)
        s.timeline = Sequential(ReplacementTransform(x, u), ReplacementTransform(x, v), FadeOut(h))
        assert _named(refused(s), v=v, y=y) == REVIEW["b9"]["h"]


def _covered_case(between=(), after=()):
    p, r, t, q = Square(), Circle(), Triangle(), Dot()
    g = VGroup(p, r)
    ns = dict(p=p, r=r, t=t, q=q, g=g)
    tl = Sequential(ReplacementTransform(p, t), *(eval(x, globals(), ns) for x in between), FadeOut(g, t),
                    *(eval(x, globals(), ns) for x in after))
    return scene(g, q, timeline=tl), ns


def test_c10_a_replacement_that_writes_the_source_back_counts_as_bringing_it_on():
    """`ReplacementTransform(q, p)` puts `p` back on the scene at its clean-up; Manim's
    `FadeOut(g)` then leaves `p` on, which `FadeOut(g, t)` takes off: refused."""
    assert REVIEW["c10"]["p"] is True
    refused(_covered_case(between=["ReplacementTransform(q, p)"])[0])


def test_c11_a_fade_of_the_owner_and_its_target_is_refused_with_no_source_brought_back():
    """`FadeIn(p)` after the fade is after its clean-up, and the fade of `g` and `t` takes
    off what Manim's does (`c11`); with the covered fade removed it is refused all the
    same, and its remedy, as worded, builds."""
    assert REVIEW["c11"]["t"] is False
    err = refused(_covered_case(after=["FadeIn(p)"])[0])
    assert _worded("FadeOut(g, t)", err) == "FadeOut(VGroup(t, g[1]), t)"


def test_c12_a_fade_towards_an_owner_manim_wrote_into_names_each_operand_in_turn(pld_ir):
    """`FadeOut(g, target_position=h)` with both written into: the refusal names `g`'s
    members, then, so remedied, `h`'s; with both it builds."""
    def make(fix=None):
        p, r, q, w, t, u = Square(), Circle(), Square(), Circle(), Triangle(), Star()
        g, h = VGroup(p, r), VGroup(q, w)
        out = _ev(fix) if fix else FadeOut(g, target_position=h)
        return scene(g, h, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(q, u), out))

    err = refused(make())
    first = _worded("FadeOut(g, target_position=h)", err)
    assert first == "FadeOut(VGroup(t, g[1]), target_position=h)"
    again = refused(make(first))
    assert again.owner_text == "h" and "Manim's `h` holds [u, h[1]]" in str(again)
    assert MANIM["held"]["c12_g"] == ["t", "g[1]"] and MANIM["held"]["c12_h"] == ["u", "h[1]"]
    _package(pld_ir, make("FadeOut(VGroup(t, g[1]), target_position=VGroup(u, h[1]))"))


def _pinned(ordered: bool, unpin: bool = False):
    """The shared case with both branches pinned at 2 s, each placed in it by the solve
    (after an elastic hold); `unpin`: both pins taken off, as the refusal words it."""
    s, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s, b), VGroup(b, c)
    out = Sequential(Hold(), FadeOut(c)) if unpin else Sequential(Hold(), FadeOut(c)).at(2)
    back = Sequential(Hold(), FadeIn(m)) if unpin else Sequential(Hold(), FadeIn(m)).at(2)
    both = Sequential(out, back) if ordered else Parallel(out, back)
    return scene(m, E, timeline=Sequential(both, ReplacementTransform(s, t))), (out, back)


def test_c13_the_order_remedy_names_the_pins_a_sequential_cannot_keep(pld_ir):
    """Both branches pinned at 2 s: a Sequential of them cannot start the second at 2 s
    too. The refusal names every pin either branch holds to take off (P2.9), and the
    remedy so applied builds a package."""
    from palladion.timeline.scenelist import OrderRefused

    s, (out, back) = _pinned(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    assert [x is out for x in e.value.unpinned] == [True, False]
    assert [x is back for x in e.value.unpinned] == [False, True]
    assert f"taking off the `.at` of the Sequential at {at(back)}" in str(e.value)
    assert pld_ir.build(_pinned(True)[0]).returncode != 0  # both pins kept: the solve cannot meet them
    _package(pld_ir, _pinned(True, unpin=True)[0])


def test_a2_a_pair_the_replay_raises_in_is_judged():
    """The model's order (the indication's removal of `g` cleaned up first) makes the
    replacement's search fail; the build may order the replacement first, which writes
    into `g`, and Manim's two orders differ (`review`'s `a2_*`). The pair reaches the
    replacement's part: refused, not left unchecked."""
    from palladion.timeline.scenelist import OrderRefused

    assert REVIEW["a2_rt_first"]["g"] != REVIEW["a2_indicate_first"]["g"]
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    s = scene(g, timeline=Parallel(ReplacementTransform(p, t), Sequential(
        Wait(.02), Wait(.02), Indicate(g, scale_factor=1, remover=True, run_time=.98))))
    with pytest.raises(OrderRefused):
        s.to_wire()


def test_a6_adds_at_one_instant_inside_a_timed_parallel_build():
    """A zero-length `Add` beside another in a Parallel nested in a timed one: the events'
    order is topological over every edge, and the replacement writes at the top level,
    as Manim's (`review`'s `a6`)."""
    p, t, a, b = Square(), Triangle(), Dot(), Circle()
    s = scene(p, timeline=Sequential(Parallel(Sequential(Wait(1), Parallel(Add(a), Add(b, run_time=1))), Wait(3)),
                                     ReplacementTransform(p, t)))
    s.to_wire()
    tab = Compiler(s).owners
    [w] = tab.scene_list.writes
    assert w.owner is None and REVIEW["a6"][0] == "t"


# -- the third round's cases (each against the pinned Manim: `owners_manim.json`'s `review3`) ---
R3 = MANIM["review3"]


def test_p1_1_a_replay_that_stops_refuses_the_scene_naming_where():
    """The model does not port the play that breaks `TransformMatchingShapes`' groups apart
    (no shape keys), so it stops there. What comes after (an unordered pair whose order
    decides where `ReplacementTransform(p, t)` writes, then a fade of `E`) is not judged
    by the model, and Manim writes `t` into `E` in one order: the scene is refused, naming
    the construct and its line."""
    assert R3["p1_1_xy"] != R3["p1_1_yx"]
    a, z, b, v, c, p, t = Square(), Dot(), Square(), Circle(), Dot(), Square(), Triangle()
    m, E = VGroup(v, c), VGroup(p, v)
    tms = TransformMatchingShapes(a, b)
    s = scene(m, E, a, timeline=Sequential(
        Parallel(Sequential(Wait(2), Hold(), FadeIn(VGroup(a, z))), tms),
        Parallel(Sequential(Hold(), FadeOut(c)), Sequential(Hold(), FadeIn(m))),
        ReplacementTransform(p, t), FadeOut(E)))
    with pytest.raises(O.ModelStopped) as e:
        s.to_wire()
    assert f"at {at(tms)}" in str(e.value) or "TransformMatchingShapes" in str(e.value)


def test_p1_1_the_stop_remedy_as_worded_builds(pld_ir):
    """The remedy of a stop a neighbour causes, a Sequential of the construct's branch and
    then the neighbour's, builds a package: the model then plays the scene to its end."""
    def make(ordered: bool):
        a, z, b, p, t, v = Square(), Dot(), Square(), Square(), Triangle(), Circle()
        E = VGroup(p, v)
        tms, add = TransformMatchingShapes(a, b), Sequential(Hold(), Add(VGroup(a, z)))
        return scene(E, a, timeline=Sequential(Sequential(tms, add) if ordered else Parallel(add, tms),
                                               ReplacementTransform(p, t))), tms, add
    s, tms, add = make(False)
    with pytest.raises(O.ModelStopped) as e:
        s.to_wire()
    assert e.value.kind == "neighbour"
    assert e.value.remedy == (f"play the branch of the TransformMatchingShapes at {at(tms)} and then the branch of the "
                              f"Sequential at {at(add)}, one after the other in a Sequential in place of those two "
                              "branches of the Parallel")
    _package(pld_ir, make(True)[0])


def test_a_raise_in_some_orders_is_judged_by_the_part_rule():
    """Manim raises where the fade of `p` is cleaned up before its replacement's, and not
    the other way round (`raise_some_*`): which comes first is the solve's, so the pair is
    refused (A.2), not passed with what follows unjudged."""
    from palladion.timeline.scenelist import OrderRefused

    assert R3["raise_some_xy"] != R3["raise_some_yx"]
    p, r, t, z = Square(), Circle(), Triangle(), Dot()
    g = VGroup(p, r)
    s = scene(g, z, timeline=Sequential(
        Parallel(Sequential(Hold(), FadeOut(p)), Sequential(Hold(), ReplacementTransform(p, t))), FadeOut(g)))
    with pytest.raises(OrderRefused):
        s.to_wire()


def test_a_raise_in_every_order_passes_with_what_follows_unjudged():
    """Manim raises at the replacement of `p` by the group that holds it whichever order
    the solve gives the fade beside it (`raise_every_*`): no picture of Manim's exists past
    it to differ from, so the scene builds, and the fade of `h` after a replacement into it
    is not judged."""
    assert R3["raise_every_xy"] and R3["raise_every_yx"]
    p, d, r, t = Square(), Dot(), Circle(), Triangle()
    g, h = VGroup(p), VGroup(d, r)
    s = scene(g, h, timeline=Sequential(Parallel(ReplacementTransform(p, g), Sequential(Hold(), FadeOut(d))),
                                        ReplacementTransform(r, t), FadeOut(h)))
    assert isinstance(Compiler(s).owners.stopped, SL.ManimRaises)
    s.to_wire()


def _recorded(name: str) -> dict:
    return next(c for c in [RECORD_CASES[n] for n in GENERATED] + MANIM["cases"] if c["name"] == name)


def _stop(name: str, tmp_path) -> tuple:
    """The recorded scene `name`, its first refusal (a stop), and its script."""
    script = Script(_recorded(name))
    path = tmp_path / f"{name}.py"
    text, at_line = script.source()
    path.write_text(text)
    with pytest.raises(O.ModelStopped) as e:
        runpy.run_path(str(path))["s"].to_wire()
    return e.value, script, path, at_line


def test_a_stop_where_the_sources_member_is_in_the_foreground_names_the_entry_to_take_out(pld_ir, tmp_path):
    """own0687: `x3`, a member of both TransformMatchingShapes' sources, is in the
    foreground list, so each one's own start takes its groups apart (Manim's add puts the
    foreground back on top). The refusal names the entry and what taking it out changes;
    the remedy, as worded, then the refusals it meets, builds."""
    e, script, path, _ = _stop("own0687", tmp_path)
    assert e.kind == "foreground" and e.remedy == ("take `x3` out of the scene's foreground list "
                                                   "(`remove_foreground_mobjects`) before its timeline")
    assert "where `x3` of its source is in the foreground list" in str(e)
    assert "`x3` is no longer kept above what is added later, for the whole scene" in str(e)
    ns, met, other = _remedied(script, path, "own0687")
    assert other is None and met[0][1].kind == "foreground"
    assert "s.remove_foreground_mobjects(x3)\ns.timeline" in path.read_text()
    _package(pld_ir, ns["s"])


def test_a_stop_through_a_foreground_entry_names_the_entry_not_the_member(pld_ir, tmp_path):
    """gen0538: the source's member `x1` is in the foreground list through the entry `g2`
    that holds it: the remedy takes `g2` out. The remedied scene goes to the build, which
    refuses only what the recorded scene already holds and no remedy touched: the
    `LaggedStart(Indicate(x0))` beside `FadeTransformPieces(g0, t4)`, both moving `x0` at once
    (PROPERTY_CONFLICT)."""
    import json as _json

    e, script, path, at_line = _stop("gen0538", tmp_path)
    assert e.kind == "foreground" and "take `g2` out of the scene's foreground list" in e.remedy
    ns, met, other = _remedied(script, path, "gen0538")
    assert other is None
    built = pld_ir.build(ns["s"])
    errs = [_json.loads(x) for x in built.stderr.splitlines() if x.startswith("{")]
    lines = {k for k, v in script.source()[1].items() if v in ("a5", "a6", "a7")}
    assert built.returncode != 0 and errs and all(x["code"] == "PROPERTY_CONFLICT" for x in errs)
    assert all({int(n) for n in __import__("re").findall(r"gen0538\.py:(\d+)", x["message"])} - {4} <= lines
               for x in errs), built.stderr


@pytest.mark.parametrize("name, entry", [("own0687", "x3"), ("gen0538", "g2")])
def test_a_foreground_remedy_draws_as_manim_does_in_any_order(name, entry, tmp_path):
    """The remedied scene (the entry taken out of the foreground, and the order remedies it
    then meets) in the pinned Manim (`remedied_*`): taking the entry out leaves it on
    Manim's list and changes only the foreground list; the SDK's lists before the timeline
    are Manim's; the model plays the remedied timeline as Manim does after every play; and
    every order of its events the tree allows gives the same writes, raise and members."""
    from palladion.timeline.tests.test_scenelist import Replay

    rec = R3[f"remedied_{name}"]
    assert entry in rec["lists"]["mobjects"] and rec["lists"]["foreground"] == []
    script = Script(_recorded(name))
    path = tmp_path / f"{name}.py"
    ns, met, other = _remedied(script, path, name)
    assert other is None and script.unforeground == [entry]
    s = ns["s"]
    named = {id(v): k for k, v in ns.items() if not k.startswith("_")}
    assert [named.get(id(m)) for m in s._manim_list] == rec["lists"]["mobjects"]
    assert [named.get(id(m)) for m in s._manim_foreground] == rec["lists"]["foreground"]
    assert Replay({**rec["case"], "after": [rec["lists"], *rec["after"]]}).run() == len(rec["after"])
    assert _orders_agree(s)


def _orders_agree(s) -> bool:
    """The oracle: every linear extension of the scene's events (the tree's order) gives the
    same writes, raise and members as the order applied."""
    from palladion.timeline import scenelist as SL

    fps = float(s.frame_rate)
    order = SL._Order(SL.from_timeline(s.timeline, s.core.frame), fps)
    m = s._manim

    def answers(perm):
        sl = SL.SceneList(list(m.mobjects), list(m.foreground),
                          members=lambda h: tuple(m.of(h)) if id(h) in m.members else O._members_now(h))
        plans, writes = {}, []
        for ev in perm:
            n = len(sl.writes)
            try:
                SL._apply(ev, sl, plans, fps)
            except (SL.ManimRaises, SL.Unmodelled) as e:
                return sorted(writes), (ev.index, type(e).__name__), None
            if sl.writes[n:]:  # an event that writes nothing is no answer (nor is it past a raise)
                writes.append((ev.index, tuple(w.key() for w in sl.writes[n:])))
        return sorted(writes), None, sorted((k, tuple(map(id, v))) for k, v in sl.edited.items())

    base, out, cur, n = answers(order.events), [True], [], len(order.events)

    def rec(placed):
        if len(cur) == n:
            out[0] = out[0] and answers(cur) == base
            return
        for k in range(n):
            if out[0] and not placed >> k & 1 and order.anc[k] & ~placed == 0:
                cur.append(order.events[k])
                rec(placed | 1 << k)
                cur.pop()
    rec(0)
    return out[0]


def test_a_stop_of_neither_cause_is_refused_as_the_sdks_defect():
    """A stop whose step is neither another item's nor an add through a foreground member
    (none is known: `_stopped`'s closure argument) is refused, naming the construct and its
    line, as the SDK's defect, with no remedy."""
    a, z, b, p, t = Square(), Dot(), Square(), Circle(), Triangle()
    tms = TransformMatchingShapes(a, b)
    s = scene(a, p, timeline=Sequential(Parallel(Sequential(Hold(), Add(VGroup(a, z))), tms),
                                        ReplacementTransform(p, t)))
    c = Compiler(s)
    e = c.owners.stopped
    e.cause = (None, "")
    got = O._stopped(c, e)
    assert got.kind == "internal" and got.remedy is None
    assert f"TransformMatchingShapes at {at(tms)}" in str(got) and "a defect of the SDK: report it" in str(got)


def test_a_stop_a_neighbour_causes_orders_the_construct_first(pld_ir, tmp_path):
    """own0446: the start of the FadeTransform beside the TransformMatchingShapes adds a
    member of its source, taking its groups apart. The remedy is the order refusal's: a
    Sequential of the TransformMatchingShapes' branch, then the other's; as worded, it
    builds."""
    e, script, path, at_line = _stop("own0446", tmp_path)
    tms, taker = (f"{path}:{k}" for k in sorted(at_line, key=lambda k: at_line[k]) if at_line[k] in ("a3", "a4"))
    assert e.kind == "neighbour"
    assert f"the start of the FadeTransform at {taker} takes them apart" in str(e)
    assert e.remedy == (f"play the branch of the TransformMatchingShapes at {tms} and then the branch of the "
                        f"FadeTransform at {taker}, one after the other in a Sequential in place of those two branches "
                        "of the Parallel")
    ns, met, other = _remedied(script, path, "own0446")
    assert other is None
    _package(pld_ir, ns["s"])


def test_a_neighbour_stops_remedy_names_the_anchors_to_take_off(pld_ir):
    """own0446 with the FadeTransform anchored to the TransformMatchingShapes' start (a
    possible stop: the order applied plays it after, the solve beside): the remedy, a
    Sequential of the two branches with that anchor taken off, applied as worded, builds."""
    def make(ordered: bool):
        x0, x1, x2, t2, t3 = Dot(), Square(), Triangle(), Dot(), Star()
        g0, t1 = VGroup(x2), VGroup(t2)
        s = TL.Scene(fps=30)
        s.add(x2)
        tms = TransformMatchingShapes(g0, t1)
        branch = Sequential(Hold(), tms)
        ft = FadeTransform(x2, t3)
        if not ordered:
            ft.at(tms.start)
        both = Sequential(branch, ft) if ordered else Parallel(branch, ft)
        s.timeline = Sequential(TransformFromCopy(x0, x2), ReplacementTransform(x1, x0), both)
        return s, branch, ft

    s, branch, ft = make(False)
    with pytest.raises(O.ModelStopped) as e:
        s.to_wire()
    assert e.value.kind == "neighbour" and [x is ft for x in e.value.unpinned] == [True]
    assert "may take them apart, in an order the solve decides" in str(e.value)
    assert e.value.remedy.startswith(f"play the branch of the Sequential at {at(branch)} and then the branch of the "
                                     f"FadeTransform at {at(ft)}, one after the other in a Sequential")
    assert f"taking off the `.at` of the FadeTransform at {at(ft)}" in e.value.remedy
    _package(pld_ir, make(True)[0])


def test_a_neighbour_stop_in_the_other_order_runs_its_chain_to_a_build(pld_ir, tmp_path):
    """gen0434: the clean-up of the first TransformMatchingShapes takes the second's groups
    apart; the remedy plays the second's branch first (the other way round from the
    authored order), and the owner refusals it then meets, each as worded, lead to a
    build."""
    e, script, path, at_line = _stop("gen0434", tmp_path)
    assert e.kind == "neighbour" and at_line[e.site[1]] == "a8"
    ns, met, other = _remedied(script, path, "gen0434")
    assert other is None and len(met) == 5
    assert "Sequential(i_a8, i_a7)" in path.read_text()
    _package(pld_ir, ns["s"])


# -- the cut: each remedy one instruction in words, applied as worded on the third read's shapes
def _stopped(s) -> O.ModelStopped:
    with pytest.raises(O.ModelStopped) as e:
        s.to_wire()
    return e.value


def test_a_foreground_stop_names_every_entry_in_the_source_family_and_the_remedy_builds():
    """`a` and `b`, both members of the source, are each a foreground entry: the remedy
    names both (taking out only `a` stops again at the same TransformMatchingShapes, as
    Manim re-appends `b`); taken out as worded, the scene builds."""
    def make(taken=()):
        a, b, t, p, q = Square(), Circle(), Triangle(), Dot(), Star()
        g = VGroup(a, b)
        s = TL.Scene(fps=30)
        s.add(g, p)
        s.add_foreground_mobjects(a, b)
        names = dict(a=a, b=b)
        s.remove_foreground_mobjects(*(names[x] for x in taken))
        s.timeline = Sequential(TransformMatchingShapes(g, t), ReplacementTransform(p, q))
        return s, names

    s, names = make()
    e = _stopped(s)
    assert e.kind == "foreground" and e.entries == [names["a"], names["b"]]
    assert e.remedy == ("take `a` and `b` out of the scene's foreground list (`remove_foreground_mobjects`) before "
                        "its timeline")
    assert f"To build it, {e.remedy}: from there `a` and `b` are no longer kept above" in str(e)
    s, names = make(["a"])
    assert _stopped(s).entries == [names["b"]]  # one taken out: the other still stops the same transform
    make(["a", "b"])[0].to_wire()


def test_a_foreground_stop_names_the_entry_as_the_timeline_does_not_as_a_helper_did():
    """The foreground call is in a helper (`sc.add_foreground_mobjects(entry)`): neither
    of its parameters exists where the timeline is written, so the remedy names the scene
    as the scene and the entry by the name the timeline gives it (`a`); taken out as
    worded, the scene builds."""
    def foreground(sc, entry):
        sc.add_foreground_mobjects(entry)

    def make(taken: bool):
        a, b, p, q = Square(), Circle(), Dot(), Star()
        s = TL.Scene(fps=30)
        s.add(a, p)
        foreground(s, a)
        if taken:
            s.remove_foreground_mobjects(a)
        s.timeline = Sequential(TransformMatchingShapes(a, b), ReplacementTransform(p, q))
        return s

    e = _stopped(make(False))
    assert e.kind == "foreground"
    assert e.remedy == "take `a` out of the scene's foreground list (`remove_foreground_mobjects`) before its timeline"
    assert "`sc`" not in str(e) and "`entry`" not in str(e)
    make(True).to_wire()


def test_a_neighbour_stops_remedy_names_an_anchor_into_an_animation_group_member(pld_ir):
    """The wait beside the two branches is anchored to `f`, a member of the Succession:
    the remedy names its `.at` and `.until` to take off, beside the two branches one after
    the other; so applied, the scene builds a package (with the anchors kept, the build
    refuses it)."""
    def make(ordered: bool, unpin: bool = False):
        a, b, z, p, q = Square(), Square(), Dot(), Dot(), Star()
        s = TL.Scene(fps=30)
        s.add(a, p)
        tm = TransformMatchingShapes(a, b, run_time=2)
        f = FadeIn(VGroup(a, z))
        sg = Succession(Wait(.5), f)
        w = Wait(1) if unpin else Wait(1).at(f.start).until(1.5)
        s.timeline = Sequential(Parallel(Sequential(tm, sg), w) if ordered else Parallel(tm, sg, w),
                                ReplacementTransform(p, q))
        return s, (tm, sg, w)

    s, (tm, sg, w) = make(False)
    e = _stopped(s)
    assert e.kind == "neighbour" and [x is w for x in e.unpinned] == [True]
    assert e.remedy == (f"play the branch of the TransformMatchingShapes at {at(tm)} and then the branch of the "
                        f"Succession at {at(sg)}, one after the other in a Sequential in place of those two branches "
                        f"of the Parallel, taking off the `.at` and `.until` of the Wait at {at(w)} (a Sequential "
                        "places each branch after the one before, so neither keeps a time of its own, nor anything "
                        "anchored into them)")
    assert pld_ir.build(make(True)[0]).returncode != 0  # the anchors kept: the solve cannot meet them
    _package(pld_ir, make(True, unpin=True)[0])


def test_an_animate_chain_that_names_the_owner_twice_is_remedied_at_both():
    """`g.animate.next_to(g)` after `ReplacementTransform(p, t)`: Manim moves the group
    holding `[t, r]` next to that same group. The remedy's members stand in place of `g`
    wherever the chain names it, and so written it builds."""
    def make(fix=None):
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        return scene(g, timeline=Sequential(ReplacementTransform(p, t), _ev(fix) if fix else g.animate.next_to(g)))

    err = refused(make())
    fixed = _worded("g.animate.next_to(g)", err)
    assert fixed == "VGroup(t, g[1]).animate.next_to(VGroup(t, g[1]))"
    make(fixed).to_wire()


def test_a_sibling_in_an_animation_group_is_named_as_the_step_that_takes_the_groups_apart():
    """`AnimationGroup(TransformMatchingShapes(g, t), FadeIn(VGroup(a, z)))`: the fade-in's
    set-up adds `a`, taking the transform's groups apart. The stop names the fade-in (the
    member then acting, not the group holding both), and its remedy takes it out of the
    group to play after the transform; so applied, the scene builds."""
    def make(ordered: bool):
        a, b, c, d, z, p, q = Square(), Circle(), Square(), Circle(), Dot(), Dot(), Star()
        g, t = VGroup(a, b), VGroup(c, d)
        tms, fade = TransformMatchingShapes(g, t), FadeIn(VGroup(a, z))
        both = Sequential(tms, fade) if ordered else AnimationGroup(tms, fade)
        return scene(g, p, timeline=Sequential(both, ReplacementTransform(p, q))), (tms, fade, both)

    s, (tms, fade, group) = make(False)
    e = _stopped(s)
    assert e.kind == "neighbour" and f"the start of the FadeIn at {at(fade)} takes them apart" in str(e)
    assert e.remedy == (f"take the FadeIn at {at(fade)} out of the AnimationGroup at {at(group)} and play it after the "
                        f"TransformMatchingShapes at {at(tms)}, one after the other in a Sequential")
    make(True)[0].to_wire()


def test_a_transform_the_tree_proves_after_a_manim_raise_is_no_stop():
    """Manim raises at the replacement of `p` by the group that holds it; the Parallel
    after it is in no order Manim plays, so the fade-in beside the TransformMatchingShapes
    there is no possible stop. The scene meets only the SDK's own refusal of that fade-in
    (a morph's source faded while it plays), not a stop."""
    p, a, b, z = Square(), Square(), Square(), Dot()
    g = VGroup(p)
    s = scene(g, a, timeline=Sequential(ReplacementTransform(p, g), Parallel(
        TransformMatchingShapes(a, b), Sequential(Hold(), FadeIn(VGroup(a, z))))))
    assert isinstance(Compiler(s).owners.stopped, SL.ManimRaises)
    with pytest.raises(NotImplementedError, match="FadeIn changes its source's opacity while it plays"):
        s.to_wire()


# -- the next head's (`c3/v3-stop-trigger`): the stop and possible-stop checks on every
# timeline that holds a TransformMatchingShapes, a replacement or not. This head runs them
# only where an item can write into a list (`owners.table`), so each builds here.
_NEXT_HEAD = pytest.mark.xfail(strict=True, reason="the widened stop trigger is the next head's (c3/v3-stop-trigger)")


@_NEXT_HEAD
def test_a_transform_beside_an_add_of_its_source_stops_with_no_replacement():
    """The third read's case: `g = VGroup(a, b)`, `t = VGroup(c, d)` (`a`, `c` squares,
    `b`, `d` circles). The add of `VGroup(a, z)` half a second into the two-second
    transform takes its internal groups apart. Pinned Manim (the read's run): after
    `FadeOut(t)` the draw order is `b, a, z`, `b` at stroke opacity 1 and width 4; with the
    add after the transform only `a, z` are left. A neighbour's (possible) stop."""
    a, b, c, d, z = Square(), Circle(), Square(), Circle(), Dot()
    g, t = VGroup(a, b), VGroup(c, d)
    tms, add = TransformMatchingShapes(g, t, run_time=2), Sequential(Wait(.5), Add(VGroup(a, z)))
    e = _stopped(scene(g, timeline=Sequential(Parallel(tms, add), FadeOut(t))))
    assert e.kind == "neighbour" and e.item is tms


@_NEXT_HEAD
def test_gen0529s_shape_stops_with_no_replacement(tmp_path):
    """gen0529 as recorded: `FadeTransformPieces` beside the TransformMatchingShapes in one
    play takes its groups apart. Pinned Manim (this head's measurement against the remedy,
    the transform played first): the recorded scene ends drawing `x0` (a circle) and a
    copy of a dot and of a circle, at full stroke, beside `t1`, `t3`, `t4`; its lists after
    are `[a3.ts, x0, VGroup, t1, t2]`, the remedied scene's `[t1, t2]`. Its oracle over the H
    shape's orders differs (four drawn pictures over its orders, stray copies or another
    z-order where the two overlap)."""
    e, _, _, at_line = _stop("gen0529", tmp_path)
    assert e.kind == "neighbour" and at_line[e.site[1]] == "a3"


@_NEXT_HEAD
def test_own0522s_shape_stops_with_no_replacement(tmp_path):
    """own0522 as recorded: the `FadeOut` beside the TransformMatchingShapes takes its
    groups apart. Pinned Manim: as recorded (one play) the scene ends with the remedied
    scene's picture, `a1.ts` left on Manim's list; over the H shape's orders it draws two
    pictures, `x1` left on screen through steps 0-2 where the fade of `g2` overlaps the
    transform."""
    e, _, _, at_line = _stop("own0522", tmp_path)
    assert e.kind == "neighbour" and at_line[e.site[1]] == "a1"


def test_an_animation_groups_arguments_name_no_handle():
    """`LaggedStart(rt)`'s argument is an animation: its text names no handle (not the
    group's member it plays on), so no message or remedy writes `rt` for `x`."""
    x, t = Square(), Triangle()
    rt = ReplacementTransform(x, t)
    s = scene(x, timeline=Sequential(LaggedStart(rt), AnimationGroup(Indicate(t))))
    assert O._Names(Compiler(s)).texts.get(id(x)) in (None, "x")


def test_events_not_proven_after_a_raise_are_judged():
    """Manim raises at the replacement of `p` by the group that holds it in every order;
    the shared pair in the other branch is not proven after it, so it is judged as if no
    raise had happened, and refused (Manim's two orders differ: `shared`)."""
    from palladion.timeline.scenelist import OrderRefused

    p, s_, b, c, t = Square(), Square(), Circle(), Dot(), Triangle()
    g, E, m = VGroup(p), VGroup(s_, b), VGroup(b, c)
    s = scene(g, m, E, timeline=Parallel(
        Sequential(Hold(), ReplacementTransform(p, g)),
        Sequential(Parallel(Sequential(Hold(), FadeOut(c)), Sequential(Hold(), FadeIn(m))),
                   ReplacementTransform(s_, t))))
    with pytest.raises(OrderRefused):
        s.to_wire()


def test_p1_2_a_member_the_author_adds_after_a_replace_is_manims_too():
    """`g.add(q)` after `s.replace(p, t)`: Manim's `g` is `[t, r, q]`, and the replacement
    of `q` writes `u` into it, so the fade of `g` is refused with Manim's members."""
    p, r, t, q, u = Square(), Circle(), Triangle(), Dot(), Star()
    g = VGroup(p, r)
    s = TL.Scene(fps=30)
    s.add(g)
    s.replace(p, t)
    g.add(q)
    s.timeline = Sequential(ReplacementTransform(q, u), FadeOut(g))
    assert _named(refused(s), t=t, r=r, u=u) == R3["p1_2"]


def test_an_edit_of_manims_members_the_model_cannot_follow_is_refused():
    """After `s.replace(p, t)` Manim's `g` is `[t, r]`; an in-place append to the members
    list is Manim's append to its own list (`[t, r, q]`), which the SDK's setter, given the
    whole list, cannot tell from an assignment: the scene is refused, naming `g`."""
    p, r, t, q, u = Square(), Circle(), Triangle(), Dot(), Star()
    g = VGroup(p, r)
    s = TL.Scene(fps=30)
    s.add(g)
    s.replace(p, t)
    g.submobjects.append(q)
    s.timeline = Sequential(ReplacementTransform(q, u), FadeOut(g))
    with pytest.raises(O.OwnerRefused, match="cannot follow"):
        s.to_wire()


def test_p1_3_an_owner_is_judged_against_the_sdks_members():
    """Manim's search puts `p` into `h` before the timeline where the SDK's does not (the
    SDK's `h` holds `[x, y]`); the replacements `p -> u -> p` leave Manim's `h` as it was
    before the timeline, `[p, y]`, which is not the SDK's: the fade of `h` is refused."""
    x, y, p, u = Square(), Circle(), Triangle(), Star()
    h = VGroup(x, y)
    s = TL.Scene(fps=30)
    s.add(h)
    s.bring_to_back(VGroup(y))
    s.replace(x, p)
    s.timeline = Sequential(ReplacementTransform(p, u), ReplacementTransform(u, p), FadeOut(h))
    assert _named(refused(s), p=p, y=y) == R3["p1_3"]["h"]


def test_p1_4_a_descendant_of_the_replaced_source_brought_back_refuses_the_covered_fade():
    assert R3["p1_4"]["p"] is True
    p, b, r, t, q = Square(), Circle(), Star(), Triangle(), Dot()
    a = VGroup(p, b)
    g = VGroup(a, r)
    refused(scene(g, q, timeline=Sequential(ReplacementTransform(a, t), ReplacementTransform(q, p), FadeOut(g, t))))


def test_p2_5_an_animation_groups_own_group_brings_its_members_on():
    assert R3["p2_5"]["p"] is True
    p, r, t, w, x = Square(), Circle(), Triangle(), Star(), Dot()
    g = VGroup(p, r)
    refused(scene(g, x, timeline=Sequential(ReplacementTransform(p, t),
                                            AnimationGroup(Indicate(x), group=VGroup(p, w)), FadeOut(g, t))))


def test_p2_6_a_fade_of_the_owner_and_its_target_is_refused_where_it_matches_manims():
    """The animation group's group is `g` itself, set up at its start, before its
    replacement's clean-up: the fade of `g` and `t` takes off what Manim's does (`p2_6`).
    With the covered fade removed it is refused all the same, naming Manim's members."""
    assert R3["p2_6"]["g"] == ["t", "r"] and not any(R3["p2_6"]["on"].values())
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    err = refused(scene(g, timeline=Sequential(AnimationGroup(ReplacementTransform(p, t), group=g), FadeOut(g, t))))
    assert err.replacement == "VGroup(t, g[1])"


def _two_owners(written: str, fixed: bool = False):
    p, r, q, w, t, u, d = Square(), Circle(), Square(), Circle(), Triangle(), Star(), Dot()
    g, h = VGroup(p, r), VGroup(q, w)
    if written == "variadic":
        out = (FadeOut(VGroup(t, g[1]), d, target_position=VGroup(u, h[1])) if fixed
               else FadeOut(g, d, target_position=h))
    else:
        out = (FadeOut(VGroup(t, g[1]), target_position=VGroup(t, g[1])) if fixed
               else FadeOut(g, target_position=g))
    return scene(g, h, d, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(q, u), out))


@pytest.mark.parametrize("written, call, first", [
    ("variadic", "FadeOut(g, d, target_position=h)", "FadeOut(VGroup(t, g[1]), d, target_position=h)"),
    ("repeated", "FadeOut(g, target_position=g)", "FadeOut(VGroup(t, g[1]), target_position=VGroup(t, g[1]))"),
])
def test_p2_7_the_remedy_names_the_owner_wherever_the_call_does(written, call, first, pld_ir):
    """The sentence's members stand in place of the owner wherever the call names it (a
    repeated owner, both places); another owner the call names is refused in its turn."""
    assert MANIM["held"]["r3_g"] == ["t", "g[1]"] and MANIM["held"]["r3_h"] == ["u", "h[1]"]
    err = refused(_two_owners(written))
    assert _worded(call, err) == first
    _package(pld_ir, _two_owners(written, fixed=True))


def test_p2_8_an_unnamed_target_in_an_argument_asks_for_a_name():
    """`h`'s new member is a `Star()` with no name: once `g` is remedied, the refusal of
    `h` asks for it to be bound at its replacement, and says nothing of an owner drawing
    itself."""
    def make(fix=None):
        p, r, q, w, t = Square(), Circle(), Square(), Circle(), Triangle()
        g, h = VGroup(p, r), VGroup(q, w)
        return scene(g, h, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(q, Star()),
                                               _ev(fix) if fix else FadeOut(g, target_position=h)))

    err = refused(make())
    assert err.owner_text == "g" and err.replacement == "VGroup(t, g[1])"
    err = refused(make(_worded("FadeOut(g, target_position=h)", err)))
    msg = str(err)
    assert err.owner_text == "h" and "draws itself" not in msg
    assert "write `VGroup(<the target of the ReplacementTransform at" in msg
    assert "binding each target named `<...>` to a name at its replacement" in msg


def _crossed(ordered: bool, unpin: bool = False):
    """The shared case, its first branch anchored to the second's start."""
    s, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s, b), VGroup(b, c)
    out, back = Sequential(Hold(), FadeOut(c)), Sequential(Hold(), FadeIn(m))
    if not unpin:
        out.at(back.start)
    both = Sequential(out, back) if ordered else Parallel(out, back)
    return scene(m, E, timeline=Sequential(both, ReplacementTransform(s, t))), (out, back)


def test_p2_9_the_order_remedy_names_an_anchor_that_crosses_the_branches(pld_ir):
    from palladion.timeline.scenelist import OrderRefused

    s, (out, back) = _crossed(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    assert [x is out for x in e.value.unpinned] == [True]
    assert f"taking off the `.at` of the Sequential at {at(out)}" in str(e.value)
    assert pld_ir.build(_crossed(True)[0]).returncode != 0
    _package(pld_ir, _crossed(True, unpin=True)[0])


def test_a1_a_removal_reaches_the_foreground():
    """A fade out of a foreground entry beside an add, then a replacement of a member of a
    group on the list: the removal's reach holds the foreground's families, as an add's
    does (closed by default: an edit of the foreground list, which every add reads, is not
    proved apart). Here neither reach meets the replacement's part, so the pair builds,
    and the pinned Manim's two orders agree (`a1_*`)."""
    from palladion.timeline import scenelist as SL

    p, q, w, z, t, y = Square(), Circle(), Dot(), Star(), Triangle(), Square()
    F = VGroup(p, q)
    s = TL.Scene(fps=30)
    s.add(F, y)
    s.add_foreground_mobjects(w)
    fade = FadeOut(y)  # not the foreground entry: its reach holds the foreground's families all the same
    s.timeline = Sequential(Parallel(Sequential(Hold(), fade), Sequential(Hold(), FadeIn(z))),
                            ReplacementTransform(p, t))
    assert R3["a1_xy"]["F"] == R3["a1_yx"]["F"] == ["t", "q"]
    c = Compiler(s)
    sl = c.owners.scene_list
    order = sl.applied
    inv = SL._involvement(order, sl, [()] * len(order.events), [F, y], [w])
    k = next(e.index for e in order.events if e.kind == "end" and e.play.item is fade)
    assert id(w) in inv["reach"][k]
    s.to_wire()


def test_a3_an_anchor_from_outside_into_a_parallel_turns_its_windows_off():
    """The shared case timed by its waits, with an item outside the Parallel ending at its
    first branch's end: the anchor reaches into the tree, so its windows are off and the
    pair is refused (Manim's two orders differ: `shared`)."""
    from palladion.timeline.scenelist import OrderRefused

    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    first, second = Sequential(Wait(1), FadeOut(c)), Sequential(Wait(3), FadeIn(m))
    s = scene(m, E, timeline=Sequential(Parallel(Parallel(first, second), Hold().until(first.end)),
                                        ReplacementTransform(s_, t)))
    with pytest.raises(OrderRefused):
        s.to_wire()


def test_a4_a_succession_in_a_parallel_turns_its_windows_off():
    """The group's rate function moves its member's set-up from 3 s (its linear clock) to
    about 1.4 s, before the other branch's fade at 2 s: the model does not keep the
    solver's clock, so a `Succession` turns the windows off and the pair is refused."""
    from palladion import rate as R
    from palladion.timeline.scenelist import OrderRefused

    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    s = scene(m, E, timeline=Sequential(Parallel(Sequential(Wait(1), FadeOut(c)),
                                                 Succession(Wait(3), FadeIn(m), rate_func=R.rush_from)),
                                        ReplacementTransform(s_, t)))
    with pytest.raises(OrderRefused):
        s.to_wire()


@pytest.mark.parametrize("name", ["gen0183", "own0311", "gen0362"])
def test_a_recorded_animation_group_with_its_defaults_is_timed(name, tmp_path):
    """A Succession (gen0183), a LaggedStart (own0311) and an AnimationGroup (gen0362),
    each with its defaults, inside a Parallel as recorded: the windows order them (the
    allow-list covers them, as the check against the solve did), and the scene builds,
    as it did before the narrowing."""
    from palladion.timeline import scenelist as SL

    path = tmp_path / f"{name}.py"
    path.write_text(Script(_recorded(name)).source()[0])
    s = runpy.run_path(str(path))["s"]
    assert SL._Order(SL.from_timeline(s.timeline, s.core.frame), float(s.frame_rate)).windows
    s.to_wire()


def test_only_the_allowed_kinds_with_their_defaults_are_timed():
    """The windows' allow-list holds the kinds by their class (a subclass, `LaggedStartMap`,
    is off it) and their defaults by value (a lag ratio, rate function, run time or group
    of their own is off it)."""
    from palladion import rate as R
    from palladion.timeline import scenelist as SL

    class MySuccession(Succession):
        pass

    def two():
        return FadeIn(Dot()), FadeOut(Dot())

    assert SL._allowed(Succession(*two())) and SL._allowed(LaggedStart(*two())) and SL._allowed(AnimationGroup(*two()))
    assert not SL._allowed(MySuccession(*two()))
    assert not SL._allowed(LaggedStartMap(FadeIn, VGroup(Dot(), Dot())))
    assert not SL._allowed(Succession(*two(), rate_func=R.rush_from))
    assert not SL._allowed(LaggedStart(*two(), lag_ratio=0.2))
    assert not SL._allowed(AnimationGroup(*two(), run_time=3))
    assert not SL._allowed(AnimationGroup(*two(), group=VGroup(Dot())))
    assert not SL._allowed(AnimationGroup(Succession(*two(), rate_func=R.rush_from)))


def test_a_raise_in_every_order_with_writes_before_it_that_depend_on_the_order_is_refused(tmp_path, monkeypatch):
    """own0455 with its Parallels untimed: Manim raises in every order the tree allows, but
    the writes before the raise differ between orders, so the part rule refuses the pair:
    a raise counts as certain only where no refusable unordered pair exists among the
    events not proved after it."""
    from palladion.timeline import scenelist as SL
    from palladion.timeline.scenelist import OrderRefused

    monkeypatch.setattr(SL, "_TIMED", False)
    path = tmp_path / "own0455.py"
    path.write_text(Script(_recorded("own0455")).source()[0])
    s = runpy.run_path(str(path))["s"]
    assert not _orders_agree(s)
    with pytest.raises(OrderRefused):
        s.to_wire()


def test_a5_a_parallels_pinned_leaves_are_unordered_and_the_remedy_builds(pld_ir):
    """Both leaves pinned at 2 s: nothing proves which begins or ends first, so the pair is
    refused; the remedy, both pins taken off (P2.9), builds a package."""
    from palladion.timeline.scenelist import OrderRefused

    def make(ordered, unpin=False):
        s_, b, c, t = Square(), Circle(), Dot(), Triangle()
        E, m = VGroup(s_, b), VGroup(b, c)
        out, back = (FadeOut(c), FadeIn(m)) if unpin else (FadeOut(c).at(2), FadeIn(m).at(2))
        both = Sequential(out, back) if ordered else Parallel(out, back)
        return scene(m, E, timeline=Sequential(both, ReplacementTransform(s_, t))), back

    s, back = make(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    assert [x is back for x in e.value.unpinned] == [False, True]
    _package(pld_ir, make(True, unpin=True)[0])


# -- the table ------------------------------------------------------------------------------
def table(s) -> O.Owners:
    return Compiler(s).owners


def test_the_tables_entries_are_per_member_as_of_each_items_start():
    """In owner `g`, member slot `i`: source → target, after every edit the tree orders
    before the item; nothing at or before the replacement's own start."""
    s, h, it = plain()
    rt, out = it["rt"], it["out"]
    tab = table(s)
    assert tab.entries(rt) == {}
    [(key, e)] = tab.entries(out).items()
    g = s.timeline.items[1].mobjects[0]
    assert key == (id(g), 0) and (e.owner, e.slot, e.source, e.target) == (g, 0, h["p"], h["t"])
    assert [(x.item, x.index) for x in e.edges] == [(rt, 0)]
    s, h, it = chain()
    [e] = table(s).entries(it["out"]).values()
    assert (e.slot, e.source, e.target) == (2, h["q2"], h["a3c"])
    assert [x.item for x in e.edges] == [it["r1"], it["r2"], it["r3"]]
    s, h, it = taken_out()
    out = it["out"]
    tab = table(s)
    hh = out.mobjects[0]
    assert {(k[1], e.source, e.target) for k, e in tab.entries(out).items() if k[0] == id(hh)} == {(0, h["t"], None)}
    assert tab.at(out)[id(hh)].members == (h["x"],)


def test_a_successions_members_are_cleaned_up_at_its_end_as_manims_are():
    """Manim's `Succession` only finishes a member when the next begins
    (`next_animation`); its clean-ups, the replacement's write among them, run at its end
    (`AnimationGroup.clean_up_from_scene`), into the group its play added. So its fade of
    `g` begins with `g` as authored: no entry, nothing refused, and `t` stays, as in Manim."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt, out = ReplacementTransform(p, t), FadeOut(g)
    s = scene(g, timeline=Sequential(Succession(rt, out)))
    tab = table(s)
    assert tab.entries(out) == {} and tab.at(out) == {}
    s.to_wire()
    assert MANIM["succession"] == {"p": False, "r": False, "t": True}


def test_an_animation_groups_members_begin_together():
    p, r, t, x = Square(), Circle(), Triangle(), Dot()
    g = VGroup(p, r)
    rt, ind = ReplacementTransform(p, t), Indicate(x)
    s = scene(g, timeline=Sequential(AnimationGroup(rt, ind), FadeOut(x)))
    tab = table(s)
    assert tab.marks[(id(rt), "start")] == tab.marks[(id(ind), "start")]


def test_the_table_holds_the_models_members_for_every_recorded_timeline():
    """The per-member entries, gathered per owner, are the model's `edited` for every
    named group, after every generated timeline of the record."""
    from palladion.timeline import scenelist as SL
    from palladion.timeline.tests.test_scenelist import Replay

    checked = 0
    for name in GENERATED:
        rp = Replay(RECORD_CASES[name])
        for step, arg in rp.case["steps"]:
            if step == "add":
                rp.scene.add(*(rp.objs[x] for x in arg))
            elif step == "add_foreground":
                rp.scene.add_foreground_mobjects(*(rp.objs[x] for x in arg))
            elif step == "remove":
                rp.scene.remove(*(rp.objs[x] for x in arg))
            else:
                try:
                    SL.run(rp.scene, SL.Play(*(rp.build(a) for a in arg)), marks={})
                except (SL.ManimRaises, SL.Unmodelled):
                    break
        tab = O.Owners(rp.scene, {})
        final = tab.final()
        for key, members in rp.scene.edited.items():
            owner = rp.scene.owner(key)
            if isinstance(owner, SL.Made):
                continue
            assert [id(m) for m in final[key].members] == [id(m) for m in members], name
            checked += 1
    assert checked >= 30


# -- today's bytes --------------------------------------------------------------------------
def _pinned_rows():
    def r5():
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        return scene(p, r, timeline=Sequential(ReplacementTransform(p, t), FadeOut(g)))

    def r7():
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        return scene(timeline=Sequential(ReplacementTransform(p, t), Add(g), FadeOut(g)))

    def r8():
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        return scene(g, timeline=Sequential(FadeOut(g), ReplacementTransform(p, t)))

    def r10():
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        rt = ReplacementTransform(p, t)
        rt.replace_mobject_with_target_in_scene = False
        return scene(g, timeline=Sequential(rt, FadeOut(g)))

    def r11():
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        return scene(g, timeline=Sequential(AnimationGroup(ReplacementTransform(p, t)), FadeOut(g)))

    def r16():
        p, r, t, u = Square(), Circle(), Triangle(), Star()
        g = VGroup(p, r)
        lagged = LaggedStart(ReplacementTransform(p, t), ReplacementTransform(r, u))
        return scene(g, timeline=Sequential(lagged, FadeOut(g)))

    def r18():
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        return scene(g, timeline=Sequential(ReplacementTransform(p, t), FadeIn(p)))

    def r19():
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        return scene(g, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(t, p)))

    return {"5": r5, "7": r7, "8": r8, "10": r10, "11": r11, "16": r16, "18": r18, "19": r19}


PINNED = _pinned_rows()


@pytest.mark.parametrize("row", list(PINNED))
def test_a_row_that_names_no_owner_manim_wrote_into_builds_to_the_same_bytes(row, monkeypatch):
    """Rows 5, 7, 8, 10, 11, 16, 18, 19: where Manim does not write into `g` (it finds `p`
    on the scene's list, or in an animation group's group, or the flag is off), or `g` is
    not named after the edge, the scene builds, to the bytes it builds to with no table."""
    s = PINNED[row]()
    first = s.to_wire()
    monkeypatch.setattr(O, "table", lambda compiler: O.Owners())
    assert s.to_wire() == first


# -- the generated check: every refused scene's remedy, as worded, builds ---------------------
ANIMS = {"FadeIn": FadeIn, "FadeOut": FadeOut, "Indicate": Indicate, "Wait": Wait,
         "ReplacementTransform": ReplacementTransform, "TransformFromCopy": TransformFromCopy,
         "FadeTransform": FadeTransform, "FadeTransformPieces": FadeTransformPieces,
         "TransformMatchingShapes": TransformMatchingShapes, "AnimationGroup": AnimationGroup,
         "LaggedStart": LaggedStart, "Succession": Succession}


def _writable(case) -> bool:
    """A recorded timeline the SDK can write: its adds before its first play (a scene's
    `add` is frame 0's here), and no `Transform` (refused here) or replacement with its
    flag set off."""
    steps = case["steps"]
    first = next((i for i, (s, _) in enumerate(steps) if s == "play"), len(steps))
    if any(s != "play" for s, _ in steps[first:]):
        return False

    def ok(a):
        return a["a"] != "Transform" and a.get("replace") is not False and all(ok(x) for x in a.get("anims", ()))

    return all(ok(a) for s, arg in steps[first:] for a in arg)


class Script:
    """A recorded timeline as an SDK scene script, each item on a line of its own (so a
    refusal's line names one item), with the refusals' remedies applied."""

    def __init__(self, case):
        self.case = case
        self.fixed: dict[str, str] = {}  # item label -> its call, as a remedy words it
        self.after: set[str] = set()  # items a remedy plays after their play's replacements
        self.ordered: set[str] = set()  # items whose play a remedy orders with a Sequential
        self.leading: set[str] = set()  # items a remedy plays first in their play's Sequential
        self.unforeground: list[str] = []  # entries a remedy takes out of the foreground before the timeline

    def source(self) -> tuple[str, dict]:
        c, lines, at_line = self.case, [], {}
        lines += ["from palladion import *", "import palladion.timeline as TL", "s = TL.Scene(fps=30)"]
        for n, cls in c["leaves"].items():
            lines.append(f"{n} = {cls}()")
        for n, members in c["groups"]:
            lines.append(f"{n} = VGroup({', '.join(members)})")
        plays = []
        for step, arg in c["steps"]:
            if step == "add":
                lines.append(f"s.add({', '.join(arg)})")
            elif step == "add_foreground":
                lines.append(f"s.add_foreground_mobjects({', '.join(arg)})")
            elif step == "remove":
                lines.append(f"s.remove({', '.join(arg)})")
            else:
                first = len(lines)
                names = [self._item(a, lines, at_line) for a in arg]
                moved = [n for n in names if n[2:] in self.after]
                kept = [n for n in names if n not in moved]
                kept.sort(key=lambda n: n[2:] not in self.leading)
                ordered = any(at_line.get(k) in self.ordered for k in range(first + 1, len(lines) + 1))
                plays.append(kept[0] if len(kept) == 1 else f"{'Sequential' if ordered else 'Parallel'}({', '.join(kept)})")
                plays.extend(moved)
        lines += [f"s.remove_foreground_mobjects({x})" for x in self.unforeground]
        lines.append(f"s.timeline = Sequential({', '.join(plays)})")
        return "\n".join(lines) + "\n", at_line

    def _item(self, a, lines, at_line) -> str:
        label, kind = a["label"], a["a"]
        if kind in ("AnimationGroup", "LaggedStart", "Succession"):
            members = [self._item(x, lines, at_line) for x in a["anims"]]
            call = f"{kind}({', '.join(members)})"
        elif kind == "Wait":
            call = "Wait(1)"
        elif kind in ("FadeIn", "FadeOut", "Indicate"):
            ms = a["m"] if isinstance(a["m"], list) else [a["m"]]
            call = f"{kind}({', '.join(ms)})"
        else:
            call = f"{kind}({a['m']}, {a['t']})"
        lines.append(f"i_{label} = {self.fixed.get(label, call)}")
        at_line[len(lines)] = label
        return f"i_{label}"


def _sdk_length(a) -> float:
    """An animation's length here, as the record's Manim gives it (each leaf 1 s)."""
    kind = a["a"]
    if kind not in ("AnimationGroup", "LaggedStart", "Succession"):
        return 1.0
    lag = {"AnimationGroup": 0.0, "LaggedStart": 0.05, "Succession": 1.0}[kind]
    end, start = 0.0, 0.0
    for x in a["anims"]:
        n = _sdk_length(x)
        end = max(end, start + n)
        start += n * lag
    return end


def _plays_as_in_manim(case) -> bool:
    """Every play's animations end together, so the timeline's plays are Manim's (a
    Parallel's leaves that end apart are cleaned up apart here: a named difference)."""
    return all(len({_sdk_length(a) for a in arg}) == 1 for s, arg in case["steps"] if s == "play") and not any(
        "raises" in a for a in case["after"])


def _built_today(path: Path) -> bool:
    import palladion.timeline.owners as owners

    real_table, real_refuse = owners.table, owners.refuse
    owners.table, owners.refuse = (lambda compiler: owners.Owners()), (lambda compiler: None)
    try:
        runpy.run_path(str(path))["s"].to_wire()
        return True
    except Exception:
        return False
    finally:
        owners.table, owners.refuse = real_table, real_refuse


def _remedied(script: Script, path: Path, name: str) -> tuple[dict, list, Exception | None]:
    """Builds the script, applying each refusal's remedy as worded until it builds: the
    script's names, the refusals met, and another refusal a remedied scene met (a limit
    of the SDK elsewhere that the picture Manim draws reaches), else None."""
    import linecache

    met = []
    for _ in range(12):
        text, at_line = script.source()
        path.write_text(text)
        linecache.clearcache()  # the path is rewritten in turn: its lines as now written, not as first read
        ns = runpy.run_path(str(path))
        try:
            ns["s"].to_wire()
            return ns, met, None
        except O.OwnerRefused as e:
            err = e
        except SL.OrderRefused as e:  # the model's order refusal: its Sequential, as the generated plays write it
            label = next(at_line[it.site[1]] for it in e.items if it is not None and it.site[0] == str(path))
            assert label not in script.ordered, f"{name}: refused twice: {e}"
            script.ordered.add(label)
            met.append((label, e, ns))
            continue
        except (NotImplementedError, ValueError, TypeError) as e:
            if not met:
                raise
            return ns, met, e
        assert err.site[0] == str(path) and err.item is not None, f"{name}: {err}"
        label = at_line[err.site[1]]
        if isinstance(err, O.ModelStopped):
            assert err.kind in ("neighbour", "foreground"), f"{name}: {err}"
            if err.kind == "foreground":  # every entry the sentence names, taken out
                named = {id(v): k for k, v in ns.items() if not k.startswith("_")}
                for x in err.entries:
                    entry = named[id(x)]
                    assert f"`{entry}`" in err.remedy and entry not in script.unforeground, f"{name}: {err}"
                    script.unforeground.append(entry)
            else:
                assert label not in script.leading, f"{name}: refused twice: {err}"
                script.ordered.add(label)
                script.leading.add(label)
            met.append((label, err, ns))
            continue
        if "Order the two with a Sequential" in str(err):
            assert label not in script.ordered, f"{name}: refused twice: {err}"
            script.ordered.add(label)
            met.append((label, err, ns))
            continue
        assert err.replacement is not None, f"{name}: no remedy as worded: {err}"
        call = text.splitlines()[err.site[1] - 1].split(" = ", 1)[1]
        fixed = _worded(call, err)
        # an item refused again after an earlier item's remedy changed what Manim's owner holds by its start
        assert script.fixed.get(label) != fixed or label in script.after, f"{name}: refused twice: {err}"
        if "in the same play" in str(err):
            script.after.add(label)
        script.fixed[label] = fixed
        met.append((label, err, ns))
    pytest.fail(f"{name}: still refused after its remedies")


def _family(case, name: str) -> list[str]:
    groups = dict((n, m) for n, m in case["groups"])
    out, stack = [], [name]
    while stack:
        n = stack.pop()
        if n in groups and n not in out:
            out.append(n)
            stack.extend(groups[n])
    return out


def test_the_model_plays_the_owner_cases_as_in_manim():
    """The owner cases (`owners_manim.json`'s `cases`) through the scene-list model, as the
    record's are (`test_scenelist.Replay`): its lists and every group's members after
    every play are Manim's."""
    from palladion.timeline.tests.test_scenelist import Replay

    assert len(MANIM["cases"]) >= 400
    assert sum(Replay(case).run() for case in MANIM["cases"]) >= 1000


# A remedied generated scene that a named limit of the SDK elsewhere refuses, with that
# refusal's words: every other remedy builds as worded.
BLOCKED: dict[str, str] = {
    # V5's morph of a star into a dot whose fill and stroke opacities keep no one ratio
    "own0081": "whose node opacities differ when it starts, or are not proved equal",
}


def test_every_refused_generated_scenes_remedy_as_worded_builds(tmp_path):
    """The timelines of the scene-list record and of the owner cases (`owners_manim.json`)
    that the SDK can write and that build today with no table, each
    as recorded and then with a fade of each of its groups at the end. Every refusal's
    remedy, as worded, is applied until the scene builds. For the fades at the end (where
    the timeline's plays are Manim's), the decision is checked against the pinned Manim:
    a fade is refused exactly when Manim's members of the group, or of a group in its
    family, are not what was authored (the record's last `after`), and the remedy's
    members are Manim's. That is the over-refusal side: an owner Manim did not write into
    is never refused. (Judged where the recorded timeline needed no remedy, so the
    timeline is the recorded one, and where the model reaches its end.)"""
    refused_scenes = remedies = judged = refused_fades = 0
    blocked: dict[str, Exception] = {}
    for case in [RECORD_CASES[n] for n in GENERATED] + MANIM["cases"]:
        name = case["name"]
        if not _writable(case):
            continue
        script = Script(case)
        path = tmp_path / f"{name}.py"
        path.write_text(script.source()[0])
        if not _built_today(path):
            continue
        _, met, other = _remedied(script, path, name)
        refused_scenes += bool(met)
        remedies += len(met)
        if other is not None:
            blocked[name] = other
        if met or not _plays_as_in_manim(case):
            continue  # a remedied timeline is not the recorded one
        authored = dict((n, m) for n, m in case["groups"])
        manim = case["after"][-1]["members"]
        for group, _ in case["groups"]:
            variant = Script({**case, "steps": [*case["steps"], ["play", [{"a": "FadeOut", "m": group,
                                                                            "label": "end"}]]]})
            variant.fixed, variant.after = dict(script.fixed), set(script.after)
            vpath = tmp_path / f"{name}_{group}.py"
            vpath.write_text(variant.source()[0])
            ns = runpy.run_path(str(vpath))
            try:
                if Compiler(ns["s"]).owners.stopped is not None:
                    continue  # the model stops before the end (Manim raises, or what it does not port)
                ns["s"].to_wire()
                met, other = [], None
            except O.OwnerRefused:
                ns, met, other = _remedied(variant, vpath, f"{name}+FadeOut({group})")
                if other is not None:
                    blocked[f"{name}+FadeOut({group})"] = other
            except (NotImplementedError, ValueError, TypeError):
                continue  # refused elsewhere (not an owner's refusal): a fade the SDK does not build here
            judged += 1
            changed = [n for n in _family(case, group) if manim[n] != authored[n]]
            assert bool(met) == bool(changed), f"{name}: FadeOut({group}) refused {bool(met)}, Manim changed {changed}"
            for label, e, ens in met:
                assert label == "end", f"{name}: {e}"
                names = {id(v): k for k, v in ens.items() if not k.startswith("_")}
                owner = names[id(e.owner)]
                assert owner in changed and [names.get(id(m)) for m in e.members] == manim[owner], f"{name}: {e}"
            refused_fades += bool(met)
    print(f"\n{refused_scenes} recorded scenes refused ({remedies} remedies), {judged} fades at the end judged, "
          f"{refused_fades} refused; {len(blocked)} remedied scenes met another refusal of the SDK")
    assert judged >= 500 and refused_fades >= 25
    for name, e in blocked.items():  # each remedied scene builds, but where a named limit of the SDK refuses it
        assert name in BLOCKED and BLOCKED[name] in str(e), f"{name}: the remedied scene does not build: {e!r}"
    assert set(BLOCKED) <= set(blocked), f"no longer blocked: {set(BLOCKED) - set(blocked)}"


# -- the windows against the build's solve -------------------------------------------------
def _offset(text: str, step: float) -> str:
    """The script's timeline with each multi-leaf play's leaves after the first offset by
    `Wait(step * k)` (`step` 0: the play's leaves as recorded)."""
    import ast

    lines = text.splitlines()
    call = ast.parse(lines[-1]).body[0].value
    args = []
    for arg in call.args:
        if step and isinstance(arg, ast.Call) and getattr(arg.func, "id", "") in ("Parallel", "Sequential"):
            kids = [ast.unparse(a) if k == 0 else f"Sequential(Wait({step * k:.2f}), {ast.unparse(a)})"
                    for k, a in enumerate(arg.args)]
            args.append(f"Parallel({', '.join(kids)})")
        else:
            args.append(ast.unparse(arg))
    lines[-1] = f"s.timeline = Sequential({', '.join(args)})"
    return "\n".join(lines) + "\n"


def _items(root):
    stack, out = [root], []
    while stack:
        it = stack.pop()
        out.append(it)
        stack.extend(getattr(it, "items", ()))
        stack.extend(getattr(it, "animations", ()))
    return out


def test_the_windows_order_events_as_the_build_solves_them(pld_ir, tmp_path):
    """The binding check of `scenelist._windows`: over the generated timelines as recorded
    (a play's leaves that end apart, lagged groups whose lengths are not whole frames
    among them) and with the leaves offset by waits (of whole frames, and not), each
    scene is built with `pld-ir` and its solved intervals read: every event falls in its
    window from its Parallel's start, every pair of events the model orders is in that
    order on the solved frames, and every pair it puts on one frame for certain is on
    one frame. (A scene whose clips of one node meet or overlap is one the build
    refuses, and is passed over.)"""
    import subprocess

    from palladion.timeline import scenelist as SL

    checked = pairs = conflicts = trees = 0  # conflicts: scenes the build refuses
    kinds: dict[str, int] = {}  # timed trees holding each animation group kind
    reading: set = set()  # scenes with a timed Succession whose later member names what an earlier one wrote
    for case in [RECORD_CASES[n] for n in GENERATED] + MANIM["cases"]:
        if not _writable(case):
            continue
        for step in (0, 0.1, 0.07):
            path = tmp_path / f"{case['name']}_{int(step * 100)}.py"
            path.write_text(_offset(Script(case).source()[0], step))
            if not _built_today(path):
                continue
            s = runpy.run_path(str(path))["s"]
            for k, it in enumerate(_items(s.timeline)):
                it.key = f"i{k}"
            order = SL._Order(SL.from_timeline(s.timeline, s.core.frame), float(s.frame_rate))
            if not order.windows:
                continue
            timed = {id(w[0]): w[0] for w in order.windows.values()}
            wire, pkg = tmp_path / "s.wire", tmp_path / "s.pldn"
            owners_table, owners_refuse = O.table, O.refuse
            O.table, O.refuse = (lambda compiler: O.Owners()), (lambda compiler: None)
            try:
                wire.write_bytes(s.to_wire())
            finally:
                O.table, O.refuse = owners_table, owners_refuse
            built = subprocess.run([pld_ir.exe, "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
            if built.returncode != 0:  # a scene the build refuses (two clips of one node at once): no solve to read
                codes = {json.loads(line)["code"] for line in built.stderr.splitlines() if line.startswith("{")}
                assert codes and codes <= {"PROPERTY_CONFLICT", "AMBIGUOUS_PREDECESSOR"}, built.stderr
                conflicts += 1
                continue
            dump = json.loads(subprocess.run([pld_ir.exe, "dump", str(pkg)], capture_output=True, text=True,
                                             check=True).stdout)
            labels = [iv.get("label", "") for iv in dump["composition"]["timing"]["intervals"]]
            span = dict(zip(labels, ((x["start"], x["end"]) for x in dump["baked"]["solved"]), strict=True))

            def at(ev):
                """The event's solved frame: its play's interval, or the member's (None
                where a lagged group's member keeps no interval of its own)."""
                items = [a.item for a in ev.play.animations]
                if ev.kind == "begin":
                    return span[items[0].key][0]
                if ev.kind == "end":
                    return max(span[it.key][1] for it in items)
                _, _, succession, k = ev.data
                got = span.get(succession.animations[k].item.key)
                return None if got is None else got[0]

            base = {}
            for ev in order.events:
                got = order.windows.get(id(ev))
                if got is not None and got[1] == got[2] == 0 and ev.kind == "begin":
                    base.setdefault(id(got[0]), at(ev))
            times = {}
            for ev in order.events:
                got = order.windows.get(id(ev))
                if got is None:
                    continue
                t = at(ev)
                if t is None:
                    continue
                times[ev.index] = t
                lo, hi = got[1] + base[id(got[0])], got[2] + base[id(got[0])]
                assert lo <= t <= hi, f"{path.name}: {ev.kind} of {SL._label(ev.play)} at frame {t}, not in [{lo}, {hi}]"
            for j, b in times.items():
                for i, a in times.items():
                    if i >= j or order.events[i].play is order.events[j].play:
                        continue
                    wa, wb = order.windows[id(order.events[i])], order.windows[id(order.events[j])]
                    if order.anc[j] >> i & 1:
                        pairs += 1
                        assert a <= b, f"{path.name}: events {i} and {j} solved in the other order"
                        if wa[0] is wb[0] and wa[1] == wa[2] == wb[1] == wb[2]:
                            assert a == b, f"{path.name}: events {i} and {j} on one frame for certain, solved apart"
            checked += 1
            trees += len(timed)
            for par in timed.values():
                for it in _items(par.item):
                    if type(it).__name__ in SL._WINDOW_GROUPS:
                        kinds[type(it).__name__] = kinds.get(type(it).__name__, 0) + 1
                    if type(it).__name__ == "Succession":
                        wrote: set = set()
                        for a in it.animations:
                            if any(id(m) in wrote for h in a._handles() for m in [h, *getattr(h, "get_family", lambda: [])()]):
                                reading.add(case["name"])
                            t = getattr(a, "target_mobject", None)
                            wrote |= {id(m) for m in ([t, *t.get_family()] if t is not None else [])}
                            wrote |= {id(m) for m in getattr(a, "mobjects", ())}
    print(f"\n{checked} built scenes, {trees} timed trees, {pairs} ordered pairs checked against the solve, all "
          f"agreeing; {conflicts} scenes the build refuses (two clips of one node at once); animation groups in "
          f"timed trees: {kinds}; scenes with a timed Succession whose later member names what an earlier one "
          f"wrote: {len(reading)} {sorted(reading)[:20]}")
    assert checked >= 200


@pytest.mark.parametrize("name", [n for n in REFUSED if n != "equation" and REFUSED[n][3] is not None])
def test_every_owner_remedy_builds_a_package(name, pld_ir):
    """Each case's remedy, as worded, builds through the build's solve, not only to the
    wire (not the equation's, whose glyphs the test's stand-in typesetter leaves for a
    daemon to typeset, which `pld-ir` alone does not)."""
    _package(pld_ir, MAKERS[name](REFUSED[name][3])[0])
