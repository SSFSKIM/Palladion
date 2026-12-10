"""The owners table and the refusal of a later use of an owner Manim wrote into (C3 V3,
`timeline/owners.py`; the owner-over-time note's first head).

Each refusal case is written once, as a function that builds the scene with the refused
item, or, given the refusal's remedy as its message words it, with that text in its
place (`eval`): the test asserts the refusal and its message, then applies the remedy
and builds. Where the pinned Manim's result for the unported scene is recorded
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
    LEFT, RIGHT, UP, AnimationGroup, Circle, Circumscribe, Dot, FadeIn, FadeOut, FadeTransform, FadeTransformPieces,
    Flash, Group, Indicate, LaggedStart, LaggedStartMap, MathTex, Parallel, ReplacementTransform, Sequential, Square,
    Star, Succession, TransformFromCopy, TransformMatchingShapes, Triangle, VGroup, Wait,
)
from palladion.mobject.animate import at_start
from palladion.animation import Add
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline import owners as O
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


def refused(s) -> O.OwnerRefused:
    with pytest.raises(O.OwnerRefused) as e:
        s.to_wire()
    return e.value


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
    out = eval(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t), dict(rt=rt, out=out)


def nested(fix=None):
    a, p, r, t = Dot(), Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = eval(fix) if fix else FadeOut(Group(a, g))
    return scene(a, g, timeline=Sequential(rt, out)), keyed(a=a, p=p, r=r, t=t), dict(rt=rt, out=out)


def chain(fix=None):
    q0, q1, q2 = Square(), Circle(), Dot()
    q = VGroup(q0, q1, q2)
    a3, a3b, a3c = Triangle(), Star(), Square()
    r1 = ReplacementTransform(q[2], a3)
    r2 = ReplacementTransform(a3, a3b)
    r3 = ReplacementTransform(a3b, a3c)
    out = eval(fix) if fix else FadeOut(q)
    handles = keyed(q0=q0, q1=q1, q2=q2, a3=a3, a3b=a3b, a3c=a3c)
    return scene(q, timeline=Sequential(r1, r2, r3, out)), handles, dict(r1=r1, r2=r2, r3=r3, out=out)


def equation(fix=None):
    """Row 14: a part of an equation replaced, then the equation named."""
    eq, t = MathTex("a^2", "+", "b^2"), MathTex("c")
    rt = ReplacementTransform(eq[0], t)
    out = eval(fix) if fix else FadeOut(eq)
    return scene(eq, timeline=Sequential(rt, out)), {}, dict(rt=rt, out=out)


def taken_out(fix=None):
    """Manim's replace takes its target out of each list it searches: `h` loses `t`."""
    p, r, t, x = Square(), Circle(), Triangle(), Star()
    h, g = VGroup(t, x), VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = eval(fix) if fix else FadeOut(h)
    return scene(h, g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, x=x), dict(rt=rt, out=out)


def same_play(fix=None):
    """A fade of the owner in the replacement's own play: Manim's clean-ups run in order,
    so the fade's takes off what the replacement wrote."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = FadeOut(g)
    timeline = Sequential(rt, eval(fix)) if fix else Sequential(Parallel(rt, out))
    return scene(g, timeline=timeline), keyed(p=p, r=r, t=t), dict(rt=rt, out=out)


SWAP = "Parallel(FadeOut(d, run_time=0), Add(d_after))"


def _swapped(fix, ns: dict):
    """A whole-scene read's remedy, as worded: its statements, then the play that swaps the
    copy in just before the replacement."""
    exec(fix, globals(), ns)
    ns["d_after"].node.key = "d_after"
    return eval(SWAP, globals(), ns)


def live_before(fix=None):
    """Row 23: `always` written before the timeline. The remedy keeps the read until the
    replacement starts and swaps in a copy that reads Manim's members from there."""
    p, r, t, g, d = placed()
    d.always.next_to(g, UP)
    rt = ReplacementTransform(p, t)
    swap = [_swapped(fix, dict(locals()))] if fix else []
    return scene(g, d, timeline=Sequential(*swap, rt, Wait(1))), keyed(d=d), dict(rt=rt)


def live_after(fix=None):
    """`always` written after the timeline is set (after the edge, in the script's order):
    a base edit, read for the whole scene as one written before it."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    s = scene(g, d, timeline=Sequential(rt, Wait(1)))
    d.always.next_to(g, UP)
    if fix:
        s.timeline = Sequential(_swapped(fix, dict(locals())), rt, Wait(1))
    return s, keyed(d=d), dict(rt=rt)


def live_in_a_later_item(fix=None):
    """A `.live` read inside an item after the edge."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    later = d.animate.move_to((eval(fix) if fix else g.live).get_center())
    return scene(g, d, timeline=Sequential(rt, later)), keyed(d=d), dict(rt=rt, out=later)


def read_after(fix=None):
    """Row 4: a placement that reads the owner after the edge."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = eval(fix) if fix else d.animate.next_to(g, UP)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(d=d), dict(rt=rt, out=out)


def moved_after(fix=None):
    """Row 4b: the owner moved after the edge."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = eval(fix) if fix else g.animate.shift(UP)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(t=t, r=r), dict(rt=rt, out=out)


def row3(fix=None):
    p, r, t, u = Square(), Circle(), Triangle(), Square()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, VGroup(t, u))
    out = eval(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, FadeOut(t), out)), keyed(p=p, r=r, t=t, u=u), dict(rt=rt, out=out)


def row9(fix=None):
    p, r, q, t = Square(), Circle(), Star(), Triangle()
    g, h = VGroup(p, r), VGroup(p, q)
    rt = ReplacementTransform(p, t)
    out = eval(fix) if fix else FadeOut(g)
    return scene(g, h, timeline=Sequential(rt, out)), keyed(p=p, r=r, q=q, t=t), dict(rt=rt, out=out)


def row17(fix=None):
    p, r, t, u = Square(), Circle(), Triangle(), Star()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    ru = ReplacementTransform(r, u)
    out = eval(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(Parallel(rt, ru), out)), keyed(p=p, r=r, t=t, u=u), dict(rt=rt, ru=ru, out=out)


def variadic(fix=None):
    """A fade of the owner and another object in one call: only the owner's operand is rewritten."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = eval(fix) if fix else FadeOut(g, d)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, d=d), dict(rt=rt, out=out)


def both(fix=None):
    """A fade of a group of two owners, each written into: the remedy writes both."""
    p, r, q, w, t, u = Square(), Circle(), Square(), Circle(), Triangle(), Star()
    g, h = VGroup(p, r), VGroup(q, w)
    pair = Group(g, h)
    rt, ru = ReplacementTransform(p, t), ReplacementTransform(q, u)
    out = eval(fix) if fix else FadeOut(pair)
    return (scene(pair, timeline=Sequential(rt, ru, out)), keyed(p=p, r=r, q=q, w=w, t=t, u=u),
            dict(rt=rt, ru=ru, out=out))


def drawn(fix=None):
    """An owner that draws itself beside its members: no group of members stands for it,
    so the fade names the target beside it."""
    p, r, t = Square(), Circle(), Triangle()
    g = Square().add(p, r)
    rt = ReplacementTransform(p, t)
    out = eval(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, out)), keyed(g=g, p=p, r=r, t=t), dict(rt=rt, out=out)


def group_target(fix=None):
    """A `Group` written into a `VGroup` (as Manim's replace does): the remedy's group takes it."""
    p, r, t, u = Square(), Circle(), Triangle(), Star()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, Group(t, u))
    out = eval(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, u=u), dict(rt=rt, out=out)


def rebound(fix=None):
    """The target's name bound to another object after the replacement: the remedy names
    the replacement's target."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    t = Star()  # noqa: F841 (the name no longer names the target)
    out = eval(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r), dict(rt=rt, out=out)


def _group_of(kind):
    def make(fix=None):
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        rt = ReplacementTransform(p, t)
        out = eval(fix) if fix else {"flash": lambda: Flash(g), "circumscribe": lambda: Circumscribe(g),
                                     "lagged_map": lambda: LaggedStartMap(FadeOut, g)}[kind]()
        return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t), dict(rt=rt, out=out)

    make.__name__ = kind
    make.__doc__ = "An animation group of the owner's: its own constructor's operand is the owner."
    return make


flash, circumscribe, lagged_map = _group_of("flash"), _group_of("circumscribe"), _group_of("lagged_map")


def two_moves(fix=None):
    """Two moves written alike in one call, one before the edge and one after: each is read
    while it plays."""
    p, r, t, g, d = placed()
    s = scene(g, d, timeline=Sequential(
        d.animate.move_to(g.live.get_center()),
        ReplacementTransform(p, t),
        d.animate.move_to((eval(fix) if fix else g.live).get_center()),
    ))
    rt, out = s.timeline.items[1], s.timeline.items[2]
    return s, keyed(d=d), dict(rt=rt, out=out)


def through_a_made_group(fix=None):
    """A read through a group made in the call and dropped: what it read is kept with the
    expression, not with the group."""
    import gc

    p, r, t, g, d = placed()
    x = Star()
    rt = ReplacementTransform(p, t)
    out = d.animate.move_to((eval(fix) if fix else Group(x, g).live).get_center())
    gc.collect()
    return scene(g, d, x, timeline=Sequential(rt, out)), keyed(d=d), dict(rt=rt, out=out)


def at_start_after(fix=None):
    """`at_start(g)` after the edge: read as its item starts."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    if fix:
        out = d.animate.move_to(at_start(eval(fix)).get_center())
    else:
        out = d.animate.move_to(at_start(g).get_center())
    return scene(g, d, timeline=Sequential(rt, out)), keyed(d=d), dict(rt=rt, out=out)


# The message's parts and the remedy as worded, per case: (what it names, the edge's words,
# Manim's members, the remedy).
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
    "live_before": ("`g` is read live at {live} (`.always.next_to`, its argument 0), which holds for the whole scene",
                    "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                    "Manim's reads of `g` follow what was authored until the ReplacementTransform at {rt} and "
                    "[t, g[1]] from there", "d_after = d.copy(); d_after.always.next_to(VGroup(t, g[1]), UP)"),
    "live_after": ("`g` is read live at {live} (`.always.next_to`, its argument 0), which holds for the whole scene",
                   "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                   "Manim's reads of `g` follow what was authored until the ReplacementTransform at {rt} and "
                   "[t, g[1]] from there", "d_after = d.copy(); d_after.always.next_to(VGroup(t, g[1]), UP)"),
    "live_in_a_later_item": ("`g` is read live at {live} (`.live`)",
                             "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                             "Manim's reads of `g` follow [t, g[1]]", "VGroup(t, g[1]).live"),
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
              "Manim's `g` holds [t, g[2]]", "FadeOut(g, t)"),
    "group_target": ("FadeOut at {out} names its subject `g`, a VGroup",
                     "the ReplacementTransform at {rt} wrote `Group(t, u)` into its slot 0, where `p` was",
                     "Manim's `g` holds [Group(t, u), g[1]]", "FadeOut(Group(Group(t, u), g[1]))"),
    "rebound": ("FadeOut at {out} names its subject `g`, a VGroup",
                "the ReplacementTransform at {rt} wrote `rt.target_mobject` into its slot 0, where `p` was",
                "Manim's `g` holds [rt.target_mobject, g[1]]", "FadeOut(VGroup(rt.target_mobject, g[1]))"),
    "flash": ("Flash at {out} names its subject `g`, a VGroup",
              "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
              "Manim's `g` holds [t, g[1]]", "Flash(VGroup(t, g[1]))"),
    "circumscribe": ("Circumscribe at {out} names its subject `g`, a VGroup",
                     "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                     "Manim's `g` holds [t, g[1]]", "Circumscribe(VGroup(t, g[1]))"),
    "lagged_map": ("LaggedStartMap at {out} names its subject `g`, a VGroup",
                   "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                   "Manim's `g` holds [t, g[1]]", "LaggedStartMap(FadeOut, VGroup(t, g[1]))"),
    "two_moves": ("`g` is read live at {live} (`.live`), in the `.animate` at {out}, which starts after",
                  "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                  "Manim's reads of `g` follow [t, g[1]]", "VGroup(t, g[1]).live"),
    "through_a_made_group": ("`Group(x, g)`, through its member `Group(x, g)[1]`, is read live at {live} (`.live`), "
                             "in the `.animate` at {out}",
                             "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                             "follow [t, Group(x, g)[1][1]]", "Group(x, VGroup(t, g[1])).live"),
    "at_start_after": ("`g` is read at {live} (`at_start`, read as the item starts), in the `.animate` at {out}",
                       "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was",
                       "Manim's reads of `g` follow [t, g[1]]", "VGroup(t, g[1])"),
    "row17": ("FadeOut at {out} names its subject `g`, a VGroup",
              "the ReplacementTransform at {rt} wrote `t` into its slot 0, where `p` was; the ReplacementTransform "
              "at {ru} wrote `u` into its slot 1, where `r` was",
              "Manim's `g` holds [t, u]", "FadeOut(VGroup(t, u))"),
}
MAKERS = {f.__name__: f for f in (plain, nested, chain, equation, taken_out, same_play, live_before, live_after,
                                  live_in_a_later_item, read_after, moved_after, row3, row9, row17, variadic, both,
                                  drawn, group_target, rebound, flash, circumscribe, lagged_map, two_moves,
                                  through_a_made_group, at_start_after)}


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
    recorded), and the remedy as it would be written; the remedy, applied as worded,
    builds."""
    if name == "equation":
        with using_measure_provider(FakeStructures()):
            s, handles, items = MAKERS[name]()
            err = refused(s)
    else:
        s, handles, items = MAKERS[name]()
        err = refused(s)
    lead, edge, members, remedy = REFUSED[name]
    sites = {k: at(v) for k, v in items.items()} | {"live": f"{err.site[0]}:{err.site[1]}"}
    msg = str(err)
    for part in (lead.format(**sites), edge.format(**sites), members.format(**sites)):
        assert part in msg, f"{part!r} not in {msg!r}"
    assert err.rewritten == remedy and f"`{remedy}`" in msg
    if err.swap is not None:
        assert err.swap == SWAP and f"`{SWAP}`" in msg
    if name in MANIM["held"]:  # the owner's members, as the pinned Manim holds them after the replacements
        assert f"[{', '.join(MANIM['held'][name])}]" in msg
    build_case(name, remedy)  # the remedy as worded builds


# -- what the remedied scenes draw, against Manim's -----------------------------------------
def _evaluated(pld_ir, s):
    from palladion.animation.tests.golden import Evaluated

    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    return ev, len(ev.frames) - 1


@pytest.mark.parametrize("name", ["plain", "nested", "chain", "taken_out", "same_play", "row3", "row9", "row17",
                                  "variadic", "both", "drawn"])
def test_a_remedied_scene_ends_with_manims_objects_on_screen(name, pld_ir):
    """What is on screen at the end, per object, is Manim's for the scene as written for
    it. Row 9's `p`, which Manim keeps in `h` wearing `t`'s shape, is the note's named
    difference (rows 6 and 12) and is not compared."""
    s, handles, _, _ = build_case(name, REFUSED[name][3])
    ev, last = _evaluated(pld_ir, s)
    want = {k: v for k, v in MANIM[name].items() if not (name == "row9" and k == "p")}
    got = {k: ev.visible(k, last) for k in want}
    assert got == want


@pytest.mark.parametrize("name", ["live_before", "live_after", "live_in_a_later_item", "read_after"])
def test_a_remedied_read_places_the_dot_where_manim_does(name, pld_ir):
    """Manim's reads after the edge follow `[t, r]`; so does the remedy (the unremedied
    read follows `p`, 2 units lower)."""
    s, _, _, _ = build_case(name, REFUSED[name][3])
    ev, last = _evaluated(pld_ir, s)
    pts = ev.points("d_after" if name in ("live_before", "live_after") else "d", last)
    centre = 0.5 * (pts.min(axis=0) + pts.max(axis=0))
    np.testing.assert_allclose(centre, MANIM[name], atol=1e-6)


def test_a_remedied_read_for_the_whole_scene_is_manims_before_the_replacement_too(pld_ir):
    """The read kept until the replacement starts, the copy from there: on the first frame
    the dot follows what was authored, as Manim's updater does, and on the last the copy
    stands where Manim's dot does; only one of them is drawn at a time."""
    s, _, _, _ = build_case("live_before", REFUSED["live_before"][3])
    ev, last = _evaluated(pld_ir, s)
    pts = ev.points("d", 0)
    np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0)), MANIM["live_before_first"], atol=1e-6)
    pts = ev.points("d_after", last)
    np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0)), MANIM["live_before"], atol=1e-6)
    assert (ev.visible("d", 0), ev.visible("d_after", 0), ev.visible("d", last), ev.visible("d_after", last)) == (
        True, False, False, True)


def test_a_remedied_move_moves_what_manims_owner_holds(pld_ir):
    s, _, _, _ = build_case("moved_after", REFUSED["moved_after"][3])
    ev, last = _evaluated(pld_ir, s)
    for k in ("t", "r"):
        pts = ev.points(k, last)
        np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0))[:2], MANIM["moved_after"][k][:2],
                                   atol=1e-6)


# -- what is not refused ----------------------------------------------------------------------
def test_an_empty_succession_builds():
    """The SDK plays an empty group (Manim raises): it has no list effect."""
    s = scene(Square(), timeline=Sequential(Succession(), Wait(1)))
    s.to_wire()


def test_a_timeline_that_writes_into_no_list_runs_no_model():
    """Without a replacement the table is known empty: the model is not run."""
    s = scene(Square(), timeline=Sequential(*[Wait(1) for _ in range(1500)]))
    assert Compiler(s).owners.scene_list is None


def test_a_read_made_and_dropped_does_not_reach_a_later_read_of_a_member():
    """`g.live.get_center()` evaluated and dropped; the scene reads only `r`, whose
    identity no replacement changed."""
    p, r, t, g, d = placed()
    g.live.get_center()
    scene(g, d, timeline=Sequential(ReplacementTransform(p, t), d.animate.move_to(r.live.get_center()))).to_wire()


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


def test_an_unordered_use_is_remedied_with_the_members_after_that_replacement():
    """Ordered after the first replacement and before the second, the indication reads
    Manim's `g` between them."""
    p, r, t, u = Square(), Circle(), Triangle(), Star()
    g = VGroup(p, r)
    rt, ind, ru = ReplacementTransform(p, t), Indicate(g), ReplacementTransform(t, u)
    s = scene(g, timeline=Sequential(Parallel(Sequential(Wait(1), rt), Sequential(Wait(2), ind)), ru))
    err = refused(s)
    assert err.rewritten == "Indicate(VGroup(t, g[1]))" and [x for x in err.members] == [t, r]
    assert MANIM["held"]["ordered_after"] == ["t", "g[1]"]
    p, r, t, u = Square(), Circle(), Triangle(), Star()
    g = VGroup(p, r)
    scene(g, timeline=Sequential(ReplacementTransform(p, t), Indicate(VGroup(t, g[1])),
                                 ReplacementTransform(t, u))).to_wire()


def three_branches(ordered: bool, fix=None):
    p, q, r, t = Square(), Circle(), Triangle(), Star()
    j, h = VGroup(r, t), VGroup(p, q)
    if ordered:  # as the waits order them: 1, 3, 5
        first = Sequential(Wait(1), Indicate(j, remover=True), Wait(2), Add(j), Wait(2), Add(h))
    else:
        first = Parallel(Sequential(Wait(5), Add(h)), Sequential(Wait(1), Indicate(j, remover=True)),
                         Sequential(Wait(3), Add(j)))
    out = eval(fix) if fix else FadeOut(j)
    return scene(j, q, timeline=Sequential(first, ReplacementTransform(p, t), out)), keyed(p=p, q=q, r=r, t=t)


def test_three_unordered_branches_are_checked_in_every_order():
    """No pair of the three, in the order written, changes where the replacement writes;
    the order the waits give them does (Manim's replace takes `t` out of `j`)."""
    from palladion.timeline.scenelist import OrderRefused

    s, _ = three_branches(False)
    with pytest.raises(OrderRefused, match="Order them with a Sequential"):
        s.to_wire()


def test_three_branches_ordered_draw_manims_picture(pld_ir):
    """Ordered as the waits order them, the fade of `j` is refused (Manim's `j` lost `t`),
    and its remedy, as worded, draws Manim's picture: `t` stays."""
    s, _ = three_branches(True)
    err = refused(s)
    s, _ = three_branches(True, err.rewritten)
    ev, last = _evaluated(pld_ir, s)
    assert {k: ev.visible(k, last) for k in "pqrt"} == MANIM["three_branches"]


# -- live reads: judged where they are held ------------------------------------------------
def live_in_an_earlier_item():
    """A `.live` read inside an item before the edge: read while it plays, before Manim's
    clean-up writes into `g`."""
    p, r, t, g, d = placed()
    early = d.animate.move_to(g.live.get_center())
    return scene(g, d, timeline=Sequential(early, ReplacementTransform(p, t), Wait(1))), keyed(d=d)


def test_a_live_read_in_an_item_before_the_edge_is_not_refused():
    s, _ = live_in_an_earlier_item()
    s.to_wire()


def test_a_live_read_in_an_item_before_the_edge_places_the_dot_where_manim_does(pld_ir):
    s, _ = live_in_an_earlier_item()
    ev, last = _evaluated(pld_ir, s)
    pts = ev.points("d", last)
    np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0)), MANIM["live_in_an_earlier_item"],
                               atol=1e-6)


@pytest.mark.parametrize("how", ["always", "live"])
def test_a_live_read_another_scene_holds_leaves_this_scenes_build_as_it_is(how, monkeypatch):
    """A build is a function of its scene: a live read through `g`, refused on the scene
    that holds it, does not reach another scene that later takes `g` (and, for a `.live`
    read an item holds, the dot that reads it): that scene builds, to the bytes it builds
    to with no live read written anywhere."""
    import palladion.mobject.animate as A

    p, r, t, g, d = placed()
    if how == "always":
        d.always.next_to(g, UP)
        first = scene(g, d, timeline=Sequential(ReplacementTransform(p, t), Wait(1)))
    else:
        first = scene(g, d, timeline=Sequential(ReplacementTransform(p, t), d.animate.move_to(g.live.get_center())))
    refused(first)
    first.remove(g, d)
    second = scene(*((g,) if how == "always" else (g, d)),
                   timeline=Sequential(ReplacementTransform(p, t), FadeOut(VGroup(t, g[1]))))
    wire = second.to_wire()
    monkeypatch.setattr(A, "_TRACED", {})
    monkeypatch.setattr(A, "_SUBJECT_READS", {})
    assert second.to_wire() == wire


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


def test_an_edge_the_solve_orders_against_a_use_is_refused_and_ordering_them_builds():
    """In two branches of a Parallel the tree does not order the replacement's clean-up
    against the indication of `g`: Manim's `g` differs before and after it."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt, ind = ReplacementTransform(p, t), Indicate(g)
    s = scene(g, timeline=Parallel(Sequential(Wait(1), rt), Sequential(Wait(2), ind)))
    msg = str(refused(s))
    assert f"Indicate at {at(ind)} names its subject `g`," in msg
    assert f"the ReplacementTransform at {at(rt)} changes, in another branch of a Parallel" in msg
    assert ("Order the two with a Sequential, and after the replacement (where Manim's `g` holds [t, g[1]]) name its "
            "members as they are: write `Indicate(VGroup(t, g[1]))`") in msg
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    scene(g, timeline=Sequential(Wait(1), ReplacementTransform(p, t), Wait(1), Indicate(VGroup(t, g[1])))).to_wire()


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
                ordered = any(at_line.get(k) in self.ordered for k in range(first + 1, len(lines) + 1))
                plays.append(kept[0] if len(kept) == 1 else f"{'Sequential' if ordered else 'Parallel'}({', '.join(kept)})")
                plays.extend(moved)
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
    met = []
    for _ in range(12):
        text, at_line = script.source()
        path.write_text(text)
        ns = runpy.run_path(str(path))
        try:
            ns["s"].to_wire()
            return ns, met, None
        except O.OwnerRefused as e:
            err = e
        except (NotImplementedError, ValueError, TypeError) as e:
            if not met:
                raise
            return ns, met, e
        assert err.site[0] == str(path) and err.item is not None, f"{name}: {err}"
        label = at_line[err.site[1]]
        if "Order the two with a Sequential" in str(err):
            assert label not in script.ordered, f"{name}: refused twice: {err}"
            script.ordered.add(label)
            met.append((label, err, ns))
            continue
        assert label not in script.fixed or label in script.after, f"{name}: refused twice: {err}"
        assert err.rewritten, f"{name}: no remedy as written: {err}"
        if "in the same play" in str(err):
            script.after.add(label)
        script.fixed[label] = err.rewritten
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
