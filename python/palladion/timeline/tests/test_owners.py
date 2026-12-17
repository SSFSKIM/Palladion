"""The owners table and the refusal of a later use of an owner Manim wrote into (C3 V3,
`timeline/owners.py`; the owner-over-time note's first head).

Each refusal case is written once, as a function that builds the scene with the refused
item, or, given a call written by hand, with that text in its place (`eval`): the test
asserts the refusal, its facts and the property it states (each handle by its class and
the line that made it, no source expression: `_no_source`), then satisfies the property
by hand (`_by_hand`: what an author writes) and builds. Where the pinned Manim's result for the unported scene is recorded
(`scenelist_gen/owners_manim.json`, made by `scenelist_gen/owners_manim.py`: the tests
never import Manim), the remedy's members are Manim's, and the remedied scene's end is
compared with Manim's on `pld-ir`: what is on screen per object, or where a placed dot
ends (not for the equation, whose glyphs `pld-ir` alone does not typeset). Rows of the note's case table that
name no owner Manim wrote into build to the bytes they built to before the table
existed. A generated check takes the timelines of the scene-list record and of the owner
cases that the SDK can write, satisfies every refusal's property by hand until the scene
builds, and judges a fade of each group at the end against the pinned Manim: refused
exactly where Manim's members of it are not what was authored.
"""

from __future__ import annotations

import collections
import json
import re
import runpy
import sys
from pathlib import Path

import numpy as np

import pytest

import palladion.timeline as TL
from palladion import (
    DOWN, LEFT, RIGHT, UP, AnimationGroup, Hold, Circle, Circumscribe, Dot, FadeIn, FadeOut, FadeTransform,
    FadeTransformPieces, Flash, Group, Indicate, LaggedStart, LaggedStartMap, MathTex, Parallel, ReplacementTransform,
    Sequential, Square, Star, Succession, Swap, TransformFromCopy, TransformMatchingShapes, Triangle, VGroup, Wait,
)
from palladion import rate as R
from palladion.animation import Add, ChangeSpeed, ShowSubmobjectsOneByOne, Unwrite
from palladion.morph import ClockwiseTransform, CounterclockwiseTransform
from palladion.mobject.typeset import using_measure_provider
from palladion.tex.tests.conftest import FakeStructures
from palladion.timeline import owners as O
from palladion.timeline import scenelist as SL
from palladion.timeline.compile import Compiler
from palladion.timeline.tests.test_scenelist import CASES as RECORD_CASES, GENERATED

ROWS = json.loads((Path(__file__).parent / "scenelist_gen" / "rows.json").read_text())
MANIM = json.loads((Path(__file__).parent / "scenelist_gen" / "owners_manim.json").read_text())
LAGGED = json.loads((Path(__file__).parent / "scenelist_gen" / "lagged.json").read_text())
PADDING = json.loads((Path(__file__).parent / "scenelist_gen" / "padding.json").read_text())
PORTED = json.loads((Path(__file__).parent / "scenelist_gen" / "ported.json").read_text())
GUARDED = json.loads((Path(__file__).parent / "scenelist_gen" / "guarded.json").read_text())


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


def made(h) -> str:
    """A handle as a message names it: its class and the line that made it."""
    site = O.made_at(h)
    assert site is not None, h
    return f"the {type(h).__name__} made at {site[0]}:{site[1]}"


def _texts(call: str) -> list[str]:
    """The source texts of `call`'s arguments, each sub-expression's included."""
    import ast

    tree = ast.parse(call, mode="eval").body
    callees = {id(n.func) for n in ast.walk(tree) if isinstance(n, ast.Call)}
    nodes = [n for n in ast.walk(tree) if n is not tree and id(n) not in callees]
    return sorted({ast.get_source_segment(call, n) for n in nodes if isinstance(n, (ast.Name, ast.Call, ast.Subscript))})


def _no_source(msg: str, *texts) -> None:
    """The message holds no source expression: no quoted code, no index path, none of the
    case's handle names or argument texts (of two characters or more; a one-letter name is
    an English word too, and appears only quoted, which no backtick shows)."""
    import re

    assert "`" not in msg, msg
    assert not re.search(r"\w\]?\[-?\d+\]", msg), msg
    bare = re.sub(r"\S+:\d+", "", msg)
    for t in texts:
        if len(t) >= 2:
            assert not re.search(rf"(?<![\w.]){re.escape(t)}(?![\w])", bare), (t, msg)


# What a closing sentence, a rewrite or a promise once said: no refusal of this head says any.
_NOT_FACTS = ("To build", "names neither", "The timeline's structure orders", "when its timeline begins",
              "begins after", "is made by one of those four", "the refusal that follows", "would draw a picture",
              "no longer kept above", "in an order the solve decides", "draws itself beside", "holds [",
              "wrote in place of", "has a drawing of its own", "change Manim's scene list", "as the two leave them",
              "From the scene call")


def _facts(e) -> str:
    """The message's facts: all of it but a later use's remedy (`O.REMEDY` on)."""
    return str(e).split(O.REMEDY, 1)[0]


def _facts_only(e) -> None:
    """The refusal's facts are facts alone: no closing sentence, no rewrite, no claim about
    the picture or a later refusal. A later use of an owner (`ordered`, `restructure`) closes
    on its remedy after them (`_worded_call`, `_rule`); every other kind states facts alone."""
    assert not hasattr(e, "closing") and not hasattr(e, "remedy"), e
    later = getattr(e, "kind", None) in ("ordered", "restructure") and not isinstance(e, O.ModelStopped)
    assert (O.REMEDY in str(e)) == later, (e.kind, str(e))
    for bad in _NOT_FACTS:
        assert bad not in _facts(e), (bad, str(e))


_CONCRETE = re.compile(r"in place of (?P<root>.+?), name (?P<tree>a new .*), as Manim holds it there by then\.$")
_MEMBER = re.compile(r"(?P<desc>the \w+ made at \S+?:\d+)(?: \(the target of the (?P<cls>\S+) at (?P<at>\S+?:\d+)\))?")


def _family_of(hs) -> list:
    out, seen, stack = [], set(), list(hs)
    while stack:
        h = stack.pop()
        if id(h) in seen or not hasattr(h, "_submobjects"):
            continue
        seen.add(id(h))
        out.append(h)
        stack.extend(O._members_now(h))
    return out


def _parse(text: str, i: int = 0):
    """A remedy's group (`a new VGroup of (...)`, `a new empty VGroup`) as `("group", cls,
    [child])`, each child a group or `("member", class and line, replacement, its line)`;
    and where it ends."""
    if text.startswith("a new empty VGroup", i):
        return ("group", "VGroup", []), i + len("a new empty VGroup")
    m = re.compile(r"a new (VGroup|Group) of \(").match(text, i)
    assert m, text[i:]
    out, i = [], m.end()
    while True:
        if text.startswith("a new ", i):
            child, i = _parse(text, i)
        else:
            mm = _MEMBER.match(text, i)
            assert mm, text[i:]
            child, i = ("member", mm["desc"], mm["cls"], mm["at"]), mm.end()
        out.append(child)
        if text.startswith(", ", i):
            i += 2
            continue
        assert text[i] == ")", text[i:]
        return ("group", m.group(1), out), i + 1


def _worded_call(err, call: str, items: dict, ns: dict) -> str:
    """`call` with the concrete remedy applied as worded: what the item names (`root`, by its
    name in `ns`, or the call's one argument where it has none) replaced by the group the
    remedy writes, each object in it found by its words alone (a target by the replacement of
    that class at that line whose target has that class and line; any other by the one
    handle of the case with that class and line)."""
    fix = str(err).split(O.REMEDY, 1)[1]
    clauses = fix[:-1].split("; ")  # one per operand replaced
    by = {id(v): k for k, v in ns.items()}
    world = _family_of([err.root] + list(ns.values()) + [x.target_mobject for x in items.values()
                                                         if getattr(x, "target_mobject", None) is not None])
    for clause in clauses:
        m = _CONCRETE.match(clause + ".")
        assert m, fix
        tree, end = _parse(m["tree"])
        assert end == len(m["tree"]), m["tree"][end:]
        [root] = [x for x in world if O._desc(x) == m["root"]]
        call = _apply(call, root, tree, items, by, world)
    return call


def _apply(call: str, root, tree, items: dict, by: dict, world: list) -> str:

    def name(h) -> str:  # an unnamed group (a replacement's target made inline) as it was written
        return by[id(h)] if id(h) in by else f"{type(h).__name__}({', '.join(name(m) for m in O._members_now(h))})"

    def write(t) -> str:
        if t[0] == "group":
            return f"{t[1]}({', '.join(write(c) for c in t[2])})"
        if t[2]:
            [item] = [x for x in items.values() if at(x) == t[3] and O._cls(x) == t[2]
                      and getattr(x, "target_mobject", None) is not None and O._desc(x.target_mobject) == t[1]]
            return name(item.target_mobject)
        [h] = [x for x in world if O._desc(x) == t[1]]
        return name(h)

    text = write(tree)
    if id(root) in by:
        out, n = re.subn(rf"(?<![\w.]){re.escape(by[id(root)])}(?![\w\[])", text, call)
        assert n == 1, (call, by[id(root)])
        return out
    head, inner = call.split("(", 1)  # the call's one argument, unnamed: `FadeOut(Group(a, g))`
    assert inner.endswith(")"), call
    return f"{head}({text})"


def _rule(err) -> str:
    """The remedy where it is a rule: no concrete group."""
    fix = str(err).split(O.REMEDY, 1)[1]
    assert not _CONCRETE.match(fix), fix
    return fix


def it(item) -> str:
    """An item as a message names it."""
    return f"the {O._cls(item)} at {at(item)}"


def cap(text: str) -> str:
    return text[0].upper() + text[1:]


UNPROVEN = "the model cannot establish their order from the timeline's structure"


def _order_facts(e, first, then) -> None:
    """An order refusal names the pair (`first`, `then`, the two SDK items, by class and
    line) and states that the model cannot establish their order from the timeline's
    structure; nothing of a Sequential or an anchor, and facts alone."""
    msg = str(e)
    assert msg.startswith(f"The model cannot establish the order of {O._cls(first)} at {at(first)} and "
                          f"{O._cls(then)} at {at(then)} from the timeline's structure"), msg
    _facts_only(e)
    for word in ("Sequential", ".at", ".until", "anchor", "pin"):
        assert word not in msg, (word, msg)


def _by_hand(call: str, err: O.OwnerRefused, ns: dict) -> str:
    """`call` with an ordered owner refusal's property satisfied by hand, as an author
    writes it: the structure the message lists in place of the owner, through the handle
    the call writes (written out as a group of its members, where the owner is reached
    only through it). `ns` names the handles: a handle with no name is written as its
    owner's name indexed, or as a group of its members."""
    import re

    assert err.kind == "ordered", str(err)
    by = {id(v): k for k, v in ns.items() if not k.startswith("_") and hasattr(v, "_submobjects")}

    def group(h, members, parts):  # its own class where it can take them (a VGroup takes vector members only)
        vector = all(getattr(m, "_VECTOR", False) for m in members)
        cls = type(h).__name__ if type(h).__name__ == "Group" or (type(h).__name__ == "VGroup" and vector) \
            else "VGroup" if vector else "Group"
        return f"{cls}({', '.join(parts)})"

    def name(h) -> str:
        if id(h) in by:
            return by[id(h)]
        for k, v in by.items():
            members = O._members_now(ns[v])
            if any(m is h for m in members):
                i = next(i for i, m in enumerate(members) if m is h)
                return f"{v}[{i + (1 if O._draws_itself(ns[v]) else 0)}]"
        members = O._members_now(h)
        assert members, f"no name for {h!r}"
        return f"{type(h).__name__}({', '.join(name(m) for m in members)})"

    def write(h, sub) -> str:
        if sub is None:
            return name(h)
        return group(h, [m for m, _, _ in sub], [write(m, s) for m, _, s in sub])

    path = O._path(err.root, err.path) if err.path else [err.root]
    if path[-1] is not err.owner:
        path = [*path, err.owner]
    text = write(err.owner, err.structure)

    def present(h):
        return id(h) in by and re.search(rf"(?<![\w.]){re.escape(by[id(h)])}(?![\w\[])", call)

    j = max((k for k, h in enumerate(path) if present(h)), default=None)
    assert j is not None, (call, str(err))

    def expand(k):
        if k == len(path) - 1:
            return text
        members = O._members_now(path[k])
        return group(path[k], members, [expand(k + 1) if m is path[k + 1] else name(m) for m in members])

    old = by[id(path[j])]
    out, n = re.subn(rf"(?<![\w.]){re.escape(old)}(?![\w\[])", lambda _: expand(j), call)
    assert n, (call, str(err))
    return out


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
    return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t) | dict(g=g), dict(rt=rt, out=out)


def nested(fix=None):
    a, p, r, t = Dot(), Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(Group(a, g))
    return scene(a, g, timeline=Sequential(rt, out)), keyed(a=a, p=p, r=r, t=t) | dict(g=g), dict(rt=rt, out=out)


def chain(fix=None):
    q0, q1, q2 = Square(), Circle(), Dot()
    q = VGroup(q0, q1, q2)
    a3, a3b, a3c = Triangle(), Star(), Square()
    r1 = ReplacementTransform(q[2], a3)
    r2 = ReplacementTransform(a3, a3b)
    r3 = ReplacementTransform(a3b, a3c)
    out = _ev(fix) if fix else FadeOut(q)
    handles = keyed(q0=q0, q1=q1, q2=q2, a3=a3, a3b=a3b, a3c=a3c) | dict(q=q)
    return scene(q, timeline=Sequential(r1, r2, r3, out)), handles, dict(r1=r1, r2=r2, r3=r3, out=out)


def equation(fix=None):
    """Row 14: a part of an equation replaced, then the equation named."""
    eq, t = MathTex("a^2", "+", "b^2"), MathTex("c")
    rt = ReplacementTransform(eq[0], t)
    out = _ev(fix) if fix else FadeOut(eq)
    return scene(eq, timeline=Sequential(rt, out)), dict(eq=eq, t=t), dict(rt=rt, out=out)


def taken_out(fix=None):
    """Manim's replace takes its target out of each list it searches: `h` loses `t`."""
    p, r, t, x = Square(), Circle(), Triangle(), Star()
    h = VGroup(t, x)  # each group on a line of its own, so the remedy can name it
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(h)
    return scene(h, g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, x=x) | dict(h=h, g=g), dict(rt=rt, out=out)


def same_play(fix=None):
    """A fade of the owner in the replacement's own play: Manim's clean-ups run in order,
    so the fade's takes off what the replacement wrote."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = FadeOut(g)
    timeline = Sequential(rt, _ev(fix)) if fix else Sequential(Parallel(rt, out))
    return scene(g, timeline=timeline), keyed(p=p, r=r, t=t) | dict(g=g), dict(rt=rt, out=out)


def read_after(fix=None):
    """Row 4: a placement that reads the owner after the edge."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else d.animate.next_to(g, UP)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(d=d) | dict(g=g, t=t, r=r), dict(rt=rt, out=out)


def moved_after(fix=None):
    """Row 4b: the owner moved after the edge."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else g.animate.shift(UP)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(t=t, r=r) | dict(g=g, d=d), dict(rt=rt, out=out)


def row3(fix=None):
    p, r, t, u = Square(), Circle(), Triangle(), Square()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, VGroup(t, u))
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(rt, FadeOut(t), out)), keyed(p=p, r=r, t=t, u=u) | dict(g=g), dict(rt=rt, out=out)


def row9(fix=None):
    p, r, q, t = Square(), Circle(), Star(), Triangle()
    g = VGroup(p, r)  # each group on a line of its own, so the remedy can name it
    h = VGroup(p, q)
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, h, timeline=Sequential(rt, out)), keyed(p=p, r=r, q=q, t=t) | dict(g=g, h=h), dict(rt=rt, out=out)


def row17(fix=None):
    p, r, t, u = Square(), Circle(), Triangle(), Star()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    ru = ReplacementTransform(r, u)
    out = _ev(fix) if fix else FadeOut(g)
    return scene(g, timeline=Sequential(Parallel(rt, ru), out)), keyed(p=p, r=r, t=t, u=u) | dict(g=g), dict(rt=rt, ru=ru, out=out)


def variadic(fix=None):
    """A fade of the owner and another object in one call: only the owner's operand is rewritten."""
    p, r, t, g, d = placed()
    rt = ReplacementTransform(p, t)
    out = _ev(fix) if fix else FadeOut(g, d)
    return scene(g, d, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, d=d) | dict(g=g), dict(rt=rt, out=out)


def both(fix=None):
    """A fade of a group of two owners, each written into: the remedy writes both."""
    p, r, q, w, t, u = Square(), Circle(), Square(), Circle(), Triangle(), Star()
    g, h = VGroup(p, r), VGroup(q, w)
    pair = Group(g, h)
    rt, ru = ReplacementTransform(p, t), ReplacementTransform(q, u)
    out = _ev(fix) if fix else FadeOut(pair)
    return (scene(pair, timeline=Sequential(rt, ru, out)), keyed(p=p, r=r, q=q, w=w, t=t, u=u) | dict(g=g, h=h, pair=pair),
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
    return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, u=u) | dict(g=g), dict(rt=rt, out=out)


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
        return scene(g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t) | dict(g=g), dict(rt=rt, out=out)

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

# Per case: the refusal's kind, the owner, Manim's members of it as the message lists them
# (by the case's names; a member Manim also changed, `[name, [its members]]`), and the call
# once every refusal met is satisfied by hand (None: the owner draws itself, so the
# owner has a drawing of its own and it is restructured by hand).
REFUSED = {
    "plain": ("ordered", "g", ["t", "r"], "FadeOut(VGroup(t, r))"),
    "nested": ("ordered", "g", ["t", "r"], "FadeOut(Group(a, VGroup(t, r)))"),
    "chain": ("ordered", "q", ["q0", "q1", "a3c"], "FadeOut(VGroup(q0, q1, a3c))"),
    "equation": ("ordered", "eq", ["t", "eq[1]", "eq[2]"], "FadeOut(VGroup(t, eq[1], eq[2]))"),
    "taken_out": ("ordered", "h", ["x"], "FadeOut(VGroup(x))"),
    "same_play": ("in_play", "g", ["t", "r"], "FadeOut(VGroup(t, r))"),
    "read_after": ("ordered", "g", ["t", "r"], "d.animate.next_to(VGroup(t, r), UP)"),
    "moved_after": ("ordered", "g", ["t", "r"], "VGroup(t, r).animate.shift(UP)"),
    "row3": ("ordered", "g", ["VGroup(t, u)", "r"], "FadeOut(VGroup(VGroup(t, u), r))"),
    "row9": ("ordered", "g", ["t", "r"], "FadeOut(VGroup(t, r))"),
    "variadic": ("ordered", "g", ["t", "r"], "FadeOut(VGroup(t, r), d)"),
    "both": ("ordered", "g", ["t", "r"], "FadeOut(Group(VGroup(t, r), VGroup(u, w)))"),
    "drawn": ("restructure", "g", None, None),
    "group_target": ("ordered", "g", ["Group(t, u)", "r"], "FadeOut(Group(Group(t, u), r))"),
    "flash": ("ordered", "g", ["t", "r"], "Flash(VGroup(t, r))"),
    "circumscribe": ("ordered", "g", ["t", "r"], "Circumscribe(VGroup(t, r))"),
    "lagged_map": ("ordered", "g", ["t", "r"], "LaggedStartMap(FadeOut, VGroup(t, r))"),
    "row17": ("ordered", "g", ["t", "u"], "FadeOut(VGroup(t, u))"),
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


def _tree(structure, handles) -> list:
    """`err.structure` by the case's names: a member Manim changed too, `[name, [...]]`."""
    by = {id(v): k for k, v in handles.items()}

    def name(h):
        if id(h) in by:
            return by[id(h)]
        for k, v in handles.items():
            members = O._members_now(v)
            if any(m is h for m in members):
                return f"{k}[{next(i for i, m in enumerate(members) if m is h)}]"
        return f"{type(h).__name__}({', '.join(name(m) for m in O._members_now(h))})"

    return [name(m) if sub is None else [name(m), _tree(sub, handles)] for m, _, sub in structure]


def _manim_named(name: str, handles: dict):
    """A member as the pinned Manim's record names it (`g[1]`: the owner's authored member,
    counting an owner that draws itself first), as a handle."""
    if "[" not in name:
        return handles.get(name)
    base, i = name[:-1].split("[")
    return O._members_now(handles[base])[int(i) - (1 if O._draws_itself(handles[base]) else 0)]


def _message_states_the_facts(err, items: dict, handles: dict, call: str) -> None:
    """The message names the item by its class and line and the owner by its class and the
    line that made it; it lists none of Manim's members and no replacement, and no source
    expression."""
    msg = _facts(err)
    assert f"at {at(err.item)}" in msg and made(err.owner) in msg, msg
    for gone in ("holds [", "wrote in place of", "wrote in turn", "has a drawing of its own"):
        assert gone not in msg, (gone, msg)
    _no_source(str(err), *handles, *_texts(call))


@pytest.mark.parametrize("name", list(REFUSED))
def test_a_later_use_of_an_owner_manim_wrote_into_is_refused_with_the_facts(name):
    """The refusal states the facts (the item, the owner, Manim's members of it at the
    item's start and the replacement that wrote each, by class and line: checked against
    the pinned Manim's members where recorded), facts alone, with no source expression.
    Changed by hand (Manim's structure written in the owner's place, and each further
    refusal it meets, an owner the first did not name), the scene builds. An owner with a
    drawing of its own is restructured (`drawn`); the fade of its members alone, written
    by hand, builds."""
    import contextlib

    def provider():
        return using_measure_provider(FakeStructures()) if name == "equation" else contextlib.nullcontext()

    kind, owner, members, final = REFUSED[name]
    with provider():
        s, handles, items = MAKERS[name]()
        err = refused(s)
    assert err.kind == kind and err.owner is handles[owner], str(err)
    _no_source(str(err), *handles, *_texts(CALLS[name]))
    if kind == "restructure":
        assert err.drawn == [handles[owner]]
        _facts_only(err)
        assert f"first, where {made(handles[owner])} is made, make it a VGroup whose first member is a new " \
               f"{type(handles[owner]).__name__} with no members" in str(err), str(err)
        MAKERS[name]("FadeOut(VGroup(t, r))")[0].to_wire()  # changed by hand: no such refusal
        return
    if kind == "in_play":
        _facts_only(err)
        with provider():
            s, handles, items = MAKERS[name](CALLS[name])  # changed by hand: played after the replacement
            err = refused(s)
        assert err.kind == "ordered"
    assert _tree(err.structure, handles) == members
    _facts_only(err)
    _message_states_the_facts(err, items, handles, CALLS[name])
    if name in MANIM["held"]:  # the owner's members, as the pinned Manim holds them after the replacements
        want = [_manim_named(k, handles) for k in MANIM["held"][name]]
        assert all(w is None or w is m for w, m in zip(want, err.members, strict=True))
    call, met = CALLS[name], [err]
    with provider():
        for _ in range(3):
            call = _by_hand(call, met[-1], handles)
            s, handles, _ = MAKERS[name](call)
            try:
                s.to_wire()
                break
            except O.OwnerRefused as again:  # an owner the first did not name (`both`'s second)
                assert again.kind == "ordered", str(again)
                _no_source(str(again), *handles, *_texts(call))
                met.append(again)
    assert call == final  # satisfied by hand, it builds


WORDED = ["plain", "chain", "taken_out", "same_play", "row3", "row9", "row17"]


def _worded_case(name: str) -> str:
    """The case's call with its later use's remedy applied as worded (`_worded_call`); a fade
    in the play of the replacement (`same_play`, facts alone) is first played after it, by
    hand."""
    s, handles, items = MAKERS[name]()
    err = refused(s)
    call = CALLS[name]
    if err.kind == "in_play":
        s, handles, items = MAKERS[name](call)
        err = refused(s)
    assert err.kind == "ordered", str(err)
    return _worded_call(err, call, items, handles)


@pytest.mark.parametrize("name", WORDED)
def test_a_later_uses_remedy_as_worded_ends_with_manims_objects_on_screen(name, pld_ir):
    """The concrete remedy applied as its words say (each object found by class and line
    alone) builds with no further refusal, and what is on screen at the end, per object, is
    Manim's (as `test_a_remedied_scene_ends_with_manims_objects_on_screen`)."""
    call = _worded_case(name)
    s, handles, _ = MAKERS[name](call)
    ev, last = _evaluated(pld_ir, s)
    want = {k: v for k, v in MANIM[name].items() if not (name == "row9" and k == "p")}
    assert {k: ev.visible(k, last) for k in want} == want, call


def test_a_fades_group_made_on_its_line_gets_the_rule_and_no_object():
    """A fade keeps no record of its arguments, so the Group it makes of several
    (`FadeOut(g, d)`) and a Group the author made on its line (`FadeOut(Group(a, g))`) read
    alike: no identity proves which operand to write, and the remedy is the rule."""
    for name in ("variadic", "nested"):
        s, handles, _ = MAKERS[name]()
        err = refused(s)
        fix = _rule(err)
        assert fix.startswith(f"in place of {made(err.root)}, name a new group of what Manim holds there by then"), fix


def test_a_group_made_on_its_fades_line_is_the_authors_and_its_remedy_ends_as_manims(pld_ir):
    """`g = VGroup(p, h)` on its fade's line is the fade's one argument (a fade makes no
    VGroup), so the remedy writes it whole, the replacement of `p` included, and `h` inside it
    as a new group: everything ends off, as in Manim (`owners_manim.py`'s `same_line`)."""
    def make(call=None):
        p = Square()
        q = Star()
        w = Circle()
        t = Triangle()
        u = Dot()
        h = VGroup(q, w)
        g = VGroup(p, h); out = _ev(call) if call else FadeOut(g)  # noqa: E702 - one line, as the case needs
        rt, ru = ReplacementTransform(p, t), ReplacementTransform(q, u)
        return (scene(g, timeline=Sequential(rt, ru, out)), keyed(p=p, q=q, w=w, t=t, u=u) | dict(g=g, h=h),
                dict(rt=rt, ru=ru, out=out))

    s, ns, items = make()
    err = refused(s)
    assert err.root is ns["g"], str(err)
    call = _worded_call(err, "FadeOut(g)", items, ns)
    assert call == "FadeOut(VGroup(t, VGroup(u, w)))", call
    ev, last = _evaluated(pld_ir, make(call)[0])
    assert {k: ev.visible(k, last) for k in MANIM["same_line"]} == MANIM["same_line"]


def test_a_rebuilt_group_keeps_its_authored_class_and_a_swap_moves_as_manims(pld_ir):
    """A Group places by all its points, a VGroup by its anchors: with a curve whose handles
    reach past its anchors, the remedy's new group is a Group, as authored, and the dot
    ends at its centre, as Manim's does (`owners_manim.py`'s `swap_group`)."""
    from palladion.geometry.arc import CubicBezier

    def make(call=None):
        p = Square()
        t = Triangle().shift(2 * UP + 3 * LEFT)
        c = CubicBezier([2, 0, 0], [2, -4, 0], [4, -4, 0], [4, 0, 0])
        g = Group(p, c)
        d = Dot().shift(3 * RIGHT)
        rt = ReplacementTransform(p, t)
        out = _ev(call) if call else Swap(g, d)
        return scene(g, d, timeline=Sequential(rt, out)), keyed(p=p, t=t, c=c, d=d) | dict(g=g), dict(rt=rt, out=out)

    want = MANIM["swap_group"]
    assert want["d"][1] == -0.5  # the Group's centre by all its points: by anchors alone it is 1.5
    s, ns, items = make()
    call = _worded_call(refused(s), "Swap(g, d)", items, ns)
    assert call == "Swap(Group(t, c), d)", call
    ev, last = _evaluated(pld_ir, make(call)[0])
    pts = ev.points("d", last)
    np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0)), want["d"], atol=1e-6)


def test_an_unordered_edit_inside_the_operand_gets_the_rule(windows_route):
    """`g`'s member replaced, then `pair` read beside a replacement of a member of `h` that
    no window orders against the read (the windows route: a solve orders it): `h`'s members
    at the read are one linearization's, so the remedy for `g` substitutes no edit. It names
    the undecided replacement and decides its order first."""
    def make():
        a = Square()
        b = Circle()
        q = Star()
        w = Dot()
        t = Triangle()
        u = Square().shift(UP)
        dot = Dot().shift(3 * RIGHT)
        g = VGroup(a, b)
        h = VGroup(q, w)
        pair = Group(g, h)
        rq = ReplacementTransform(q, u, run_time=2)
        use = dot.animate.next_to(pair)
        later = Parallel(rq, use, Hold())
        return scene(pair, dot, timeline=Sequential(ReplacementTransform(a, t), later)), \
            dict(g=g, h=h, pair=pair, rq=rq, use=use)

    s, ns = make()
    err = refused(s)
    assert err.kind == "ordered" and err.owner is ns["g"] and err.root is ns["pair"], str(err)
    assert _rule(err) == _decide(ns["rq"], ns["use"], ns["pair"]), str(err)


def _decide(rq, use, root) -> str:
    """The rule where one replacement's order against the item is undecided."""
    return (f"the timeline's structure leaves the order of {it(rq)} against this {O._cls(use)} undecided, and what "
            f"Manim holds in {made(root)} here depends on it: play it in a play of its own before this {O._cls(use)}, "
            f"so that the order is decided, and then name {made(root)} as a refusal here states Manim holds it by then.")


def _replaced_by_a_group(call=None, decided: bool = False):
    """`g`'s `a` replaced by `h = VGroup(q, w)`, then `g` read beside a replacement of `q`
    that no window orders against the read; `decided`: that replacement in a play of its own
    before the read (`owners_manim.py`'s `decided`)."""
    a = Square()
    b = Circle()
    q = Star()
    w = Triangle()  # unfilled, as `a` is: a morph keeps one fill-to-stroke ratio
    u = Square().shift(4 * RIGHT)
    dot = Dot().shift(3 * DOWN)
    h = VGroup(q, w)
    g = VGroup(a, b)
    ra = ReplacementTransform(a, h)
    rq = ReplacementTransform(q, u, run_time=2)
    use = _ev(call) if call else dot.animate.next_to(g)
    later = Sequential(rq, use) if decided else Parallel(rq, use, Hold())
    return (scene(g, dot, timeline=Sequential(ra, later)), keyed(a=a, b=b, q=q, w=w, u=u, dot=dot) | dict(g=g, h=h),
            dict(ra=ra, rq=rq, use=use))


def test_an_unordered_edit_inside_a_replacements_target_gets_the_rule(windows_route):
    """The undecided replacement writes into `h`, which Manim's `g` holds only through the
    earlier replacement's target, not in `g`'s authored family: the check reaches it there, so
    the remedy substitutes no edit (the windows route: a solve orders it)."""
    s, ns, items = _replaced_by_a_group()
    err = refused(s)
    assert err.kind == "ordered" and err.owner is ns["g"], str(err)
    assert _rule(err) == _decide(items["rq"], items["use"], ns["g"]), str(err)


def test_the_undecided_rule_followed_builds_and_reads_as_manims(pld_ir, windows_route):
    """The rule as worded: the replacement in a play of its own before the read decides the
    order; the refusal there then names Manim's members, and with them the read builds and
    the dot ends where Manim's does (`owners_manim.py`'s `decided`)."""
    s, ns, items = _replaced_by_a_group(decided=True)
    err = refused(s)
    assert err.kind == "ordered" and err.owner is ns["g"], str(err)
    call = _worded_call(err, "dot.animate.next_to(g)", items, ns)
    assert call == "dot.animate.next_to(VGroup(VGroup(u, w), b))", call
    ev, last = _evaluated(pld_ir, _replaced_by_a_group(call, decided=True)[0])
    pts = ev.points("dot", last)
    np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0)), MANIM["decided"]["dot"], atol=1e-6)


def test_a_swap_after_the_replacement_takes_the_new_group_and_moves_as_manims(pld_ir):
    """`Swap` moves each operand to the next one's centre, so the group must hold Manim's
    members in Manim's order: the remedy's new group, as worded, swaps with the dot and each
    object ends where Manim's does (`owners_manim.py`'s `swap`)."""
    def make(call=None):
        p, r, t = Square(), Circle().shift(3 * RIGHT), Triangle().shift(2 * UP + 3 * LEFT)
        g, d = VGroup(p, r), Dot()
        rt = ReplacementTransform(p, t)
        out = _ev(call) if call else Swap(g, d)
        return scene(g, d, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t, d=d) | dict(g=g), dict(rt=rt, out=out)

    s, ns, items = make()
    call = _worded_call(refused(s), "Swap(g, d)", items, ns)
    assert call == "Swap(VGroup(t, r), d)", call
    ev, last = _evaluated(pld_ir, make(call)[0])
    for k in ("t", "r", "d"):
        pts = ev.points(k, last)
        np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0)), MANIM["swap"][k], atol=1e-6)


def test_two_owners_written_into_are_both_written_as_groups_and_end_off_screen_as_manims(pld_ir):
    """`both`'s shape, each object on a line of its own: the group of two owners, each written
    into, is written whole with both inside, so the remedy as worded meets no second refusal;
    everything ends off, as in Manim (`owners_manim.py`'s `both`)."""
    def make(call=None):
        p = Square()
        r = Circle()
        q = Square()
        w = Circle()
        t = Triangle()
        u = Star()
        g, h = VGroup(p, r), VGroup(q, w)
        pair = Group(g, h)
        rt, ru = ReplacementTransform(p, t), ReplacementTransform(q, u)
        out = _ev(call) if call else FadeOut(pair)
        ns = keyed(p=p, r=r, q=q, w=w, t=t, u=u) | dict(g=g, h=h, pair=pair)
        return scene(pair, timeline=Sequential(rt, ru, out)), ns, dict(rt=rt, ru=ru, out=out)

    s, ns, items = make()
    call = _worded_call(refused(s), "FadeOut(pair)", items, ns)
    assert call == "FadeOut(Group(VGroup(t, r), VGroup(u, w)))", call  # each new group of its authored class
    ev, last = _evaluated(pld_ir, make(call)[0])
    assert {k: ev.visible(k, last) for k in MANIM["both"]} == MANIM["both"]


def test_an_owner_emptied_by_the_replacement_is_a_new_empty_group_and_the_fade_keeps_its_time(pld_ir):
    """Manim's replace takes `t` out of `h`, its one member: the remedy names a new empty
    VGroup (Manim 0.20.1 plays a fade of one, `owners_manim.py`'s `empty_fade`), the play
    keeps its time, and `t` stays on, as in Manim (`emptied`)."""
    assert MANIM["empty_fade"] == {"raises": None}

    def make(call=None):
        p, r, t = Square(), Circle(), Triangle()
        h = VGroup(t)  # each group on a line of its own, so the remedy can name it
        g = VGroup(p, r)
        rt = ReplacementTransform(p, t)
        out = _ev(call) if call else FadeOut(h)
        return scene(h, g, timeline=Sequential(rt, out)), keyed(p=p, r=r, t=t) | dict(h=h, g=g), dict(rt=rt, out=out)

    s, ns, items = make()
    call = _worded_call(refused(s), "FadeOut(h)", items, ns)
    assert call == "FadeOut(VGroup())", call
    ev, last = _evaluated(pld_ir, make(call)[0])
    assert last == 60  # two one-second plays at 30 fps: the fade keeps its time
    assert {k: ev.visible(k, last) for k in MANIM["emptied"]} == MANIM["emptied"]


def test_both_made_on_shared_lines_gets_the_rule_and_no_object():
    s, handles, items = MAKERS["both"]()
    fix = _rule(refused(s))
    assert fix.startswith(f"in place of {made(handles['pair'])}, name a new group of what Manim holds there by "
                          "then, member by member in Manim's order: its members as authored, with the target of "
                          f"{it(items['rt'])} in each source's place, likewise for each group inside it that Manim "
                          "changed (objects here share a class and line, so they are not listed)"), fix


def test_an_equation_whose_glyphs_share_a_line_gets_the_rule_and_no_object():
    with using_measure_provider(FakeStructures()):
        s, handles, items = MAKERS["equation"]()
        err = refused(s)
    fix = _rule(err)
    assert fix.startswith(f"in place of {made(handles['eq'])}, name a new group of what Manim holds there by then, "
                          f"member by member in Manim's order: its members as authored, with the target of "
                          f"{it(items['rt'])} in each source's place"), fix


def test_an_owner_that_draws_itself_gets_the_rule_led_by_its_restructure_which_followed_draws_manims(pld_ir):
    """No group stands for a node that draws a shape of its own, so the remedy is the rule,
    led by making it a VGroup led by a new shape. Followed (the step, then the concrete
    remedy the restructured scene's refusal gives, as worded), the fade takes the square and
    Manim's members off, as Manim's does (`owners_manim.py`'s `drawn`)."""
    p, r, t = Square(), Circle(), Triangle()
    g = Square().add(p, r)
    rt = ReplacementTransform(p, t)
    fix = _rule(refused(scene(g, timeline=Sequential(rt, FadeOut(g)))))
    assert fix.startswith(f"first, where {made(g)} is made, make it a VGroup whose first member is a new Square "
                          "with no members, followed by its members (the Square draws a shape of its own, which no "
                          f"group of its members holds); then in place of {made(g)}, name a new group of what Manim "
                          "holds there by then"), fix

    def make(call=None):
        sq = Square()  # the rule's new shape, on a line of its own
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(sq, p, r)  # the rule's first step
        rt = ReplacementTransform(p, t)
        out = _ev(call) if call else FadeOut(g)
        return scene(g, timeline=Sequential(rt, out)), keyed(sq=sq, p=p, r=r, t=t) | dict(g=g), dict(rt=rt, out=out)

    s, ns, items = make()
    call = _worded_call(refused(s), "FadeOut(g)", items, ns)
    assert call == "FadeOut(VGroup(sq, t, r))", call
    ev, last = _evaluated(pld_ir, make(call)[0])
    want = MANIM["drawn"]
    assert {k: ev.visible(k, last) for k in ("sq", "p", "r", "t")} == {"sq": want["g"], "p": want["p"],
                                                                         "r": want["r"], "t": want["t"]}


def test_a_remove_gets_the_rule_and_followed_after_a_split_draws_manims(pld_ir):
    """What Manim's `Scene.remove` takes off depends on its lists at that point, which the
    table does not keep, so a Remove gets the rule. After `Remove(r)` split `g` on Manim's
    lists, `Remove(g)` takes nothing off there: followed (the Remove dropped), `t` stays on,
    as in Manim (`owners_manim.py`'s `remove_split`)."""
    from palladion.animation import Remove

    def make(drop: bool = False):
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        steps = [ReplacementTransform(p, t), Remove(r)] + ([] if drop else [Remove(g)]) + [Wait(1)]
        return scene(g, timeline=Sequential(*steps)), keyed(p=p, r=r, t=t) | dict(g=g)

    s, ns = make()
    err = refused(s)
    assert type(err.item).__name__ == "Remove" and err.root is ns["g"], str(err)
    fix = _rule(err)
    assert fix.startswith(f"Manim's Scene.remove takes off {made(ns['g'])} only where its scene lists hold "
                          f"{made(ns['g'])} itself (listed, or inside a listed entry), never members of it listed on "
                          "their own"), fix
    assert "where they do not, leave it out, and drop the Remove only where no argument remains" in fix, fix
    ev, last = _evaluated(pld_ir, make(drop=True)[0])
    assert {k: ev.visible(k, last) for k in MANIM["remove_split"]} == MANIM["remove_split"]


def test_a_remove_of_a_split_group_beside_another_keeps_the_other_as_manims(pld_ir):
    """`Remove(g, d)` after `Remove(r)` split `g`: Manim's lists hold none of `g`, and `d`
    still goes off. The rule leaves `g` out and keeps `d` (`Remove(d)`): `t` stays on and `d`
    goes off, as in Manim (`owners_manim.py`'s `remove_split_d`)."""
    from palladion.animation import Remove

    def make(call: str | None = None):
        p = Square()
        r = Circle()
        t = Triangle()
        d = Dot()
        g = VGroup(p, r)
        last = _ev(call) if call else Remove(g, d)
        steps = [ReplacementTransform(p, t), Remove(r), last, Wait(1)]
        return scene(g, d, timeline=Sequential(*steps)), keyed(p=p, r=r, t=t, d=d) | dict(g=g)

    s, ns = make()
    err = refused(s)
    assert type(err.item).__name__ == "Remove", str(err)
    fix = _rule(err)
    assert fix.startswith(f"Manim's Scene.remove takes off {made(ns['g'])} only where its scene lists hold "
                          f"{made(ns['g'])} itself"), fix
    assert "keeping the Remove's other arguments; where they do not, leave it out, and drop the Remove only where " \
           "no argument remains" in fix, fix
    ev, last = _evaluated(pld_ir, make("Remove(d)")[0])
    assert {k: ev.visible(k, last) for k in MANIM["remove_split_d"]} == MANIM["remove_split_d"]


def test_a_fade_towards_a_second_owner_written_into_gets_the_rule():
    """`FadeOut(g, target_position=h)` with both written into, each object on a line of its
    own: one remedy for `g` would leave `h` as authored, so the item gets the rule, which
    names the other object too."""
    def make():
        p = Square()
        r = Circle()
        q = Star()
        w = Dot()
        t = Triangle()
        u = Square().shift(UP)
        g = VGroup(p, r)
        h = VGroup(q, w)
        out = FadeOut(g, target_position=h)
        return scene(g, h, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(q, u), out)), \
            dict(g=g, h=h, out=out)

    s, ns = make()
    err = refused(s)
    assert err.kind == "ordered" and err.owner is ns["g"], str(err)
    fix = _rule(err)
    assert fix.startswith(f"in place of {made(ns['g'])}, name a new group of what Manim holds there by then"), fix
    assert fix.endswith(f", and likewise in place of each other object this {O._cls(ns['out'])} names whose members "
                        "Manim changed."), fix


def test_an_owner_holding_a_member_twice_gets_the_rule():
    """`g.insert(2, r)` holds `r` twice, as Manim's list does after the replacement (`[t, r,
    r]`); a new group's `add` keeps one of each, so no new group rebuilds it: the rule."""
    p = Square()
    r = Circle()
    t = Triangle()
    g = VGroup(p, r)
    g.insert(2, r)
    err = refused(scene(g, timeline=Sequential(ReplacementTransform(p, t), FadeOut(g))))
    assert err.kind == "ordered" and err.owner is g, str(err)
    assert _rule(err).startswith(f"in place of {made(g)}, name a new group of what Manim holds there by then")


def test_an_owner_of_a_local_group_class_gets_the_rule():
    """A project's own `class VGroup(VGroup)` shares the SDK's name, not its class: no new
    group of the SDK's rebuilds it, so the rule."""
    LocalVGroup = type("VGroup", (VGroup,), {})
    p = Square()
    r = Circle()
    t = Triangle()
    g = LocalVGroup(p, r)
    err = refused(scene(g, timeline=Sequential(ReplacementTransform(p, t), FadeOut(g))))
    assert err.kind == "ordered" and err.owner is g, str(err)
    assert _rule(err).startswith(f"in place of {made(g)}, name a new group of what Manim holds there by then")


def test_the_fade_after_a_remove_of_a_wrapper_takes_the_remedy_as_worded(pld_ir):
    """V5's `Remove` reaches a later use (`remove_wrapper_of_member`): Manim's `self.remove(
    VGroup(a))` changes nothing, ReplacementTransform's clean-up writes `t` into `g`, and the
    fade of `g` is refused with the facts and the remedy. Applied as worded, the fade takes
    `t` and `b` off, as Manim's does."""
    from palladion.animation import Remove

    def make(call=None):
        a, b, t = Square(), Dot(), Triangle()
        g = VGroup(a, b)
        rt = ReplacementTransform(a, t)
        fade = _ev(call) if call else FadeOut(g)
        s = scene(g, timeline=Sequential(Indicate(g), Remove(VGroup(a)), rt, fade))
        return s, keyed(a=a, b=b, t=t) | dict(g=g), dict(rt=rt, fade=fade)

    s, ns, items = make()
    err = refused(s)
    assert err.item is items["fade"] and err.owner is ns["g"] and err.kind == "ordered", str(err)
    _facts_only(err)
    assert "whose members Manim's clean-up changed before it starts (this build keeps them as authored)" in _facts(err)
    call = _worded_call(err, "FadeOut(g)", items, ns)
    assert call == "FadeOut(VGroup(t, b))", call
    ev, last = _evaluated(pld_ir, make(call)[0])
    assert {k: ev.visible(k, last) for k in ("b", "t")} == {"b": False, "t": False}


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
    s, _, _, _ = build_case("read_after", _worded_case("read_after"))
    ev, last = _evaluated(pld_ir, s)
    pts = ev.points("d", last)
    centre = 0.5 * (pts.min(axis=0) + pts.max(axis=0))
    np.testing.assert_allclose(centre, MANIM["read_after"], atol=1e-6)


def test_a_remedied_move_moves_what_manims_owner_holds(pld_ir):
    s, _, _, _ = build_case("moved_after", _worded_case("moved_after"))
    ev, last = _evaluated(pld_ir, s)
    for k in ("t", "r"):
        pts = ev.points(k, last)
        np.testing.assert_allclose(0.5 * (pts.min(axis=0) + pts.max(axis=0))[:2], MANIM["moved_after"][k][:2],
                                   atol=1e-6)


# -- what is not refused ----------------------------------------------------------------------
@pytest.mark.parametrize("group", [Succession, AnimationGroup])
def test_an_empty_group_stops_the_model_where_manim_raises_and_builds(group):
    """Guard (g), the read's shape: the SDK plays an empty animation group, at whose begin
    Manim raises. The model stops there as Manim does (no play after it is judged), and the
    scene builds."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    s = scene(g, timeline=Sequential(group(run_time=1), ReplacementTransform(p, t), FadeOut(g)))
    owners = Compiler(s).owners
    assert isinstance(owners.stopped, SL.ManimRaises) and owners.edges == []
    s.to_wire()


def test_a_target_whose_name_names_another_object_is_carried_as_the_object():
    """`t` names another object at the fade: the refusal carries the target itself (the
    Triangle, not what `t` names now) and the replacement that wrote it, and the message
    names no name; written by hand with a name that names it (`kept`), the scene builds."""
    s, it = rebound()
    err = refused(s)
    (m, run, _), _ = err.structure
    assert type(m).__name__ == "Triangle" and [e.item for e in run] == [it['rt']], str(err)
    _no_source(str(err), "kept")
    rebound(bound=True, fix="FadeOut(VGroup(kept, g[1]))")[0].to_wire()


def test_nothing_reaches_the_removed_covered_fade():
    """A fade that names the targets beside the owner (`FadeOut(g, t)`) is refused as any
    other use of an owner Manim wrote into, whether or not the source may come back
    (`FadeIn(p)`): no exception covers it (the covered fade is removed). An owner that
    draws itself gets the property that its drawing becomes a member of a group; with
    that satisfied by hand, the next refusal lists the members, and with those named in
    its place the scene builds."""
    assert not any(hasattr(O, f) for f in ("_covered", "_reintroduced", "_brings", "_added", "_plain_fade",
                                           "_Names", "_neighbours", "_in_turn", "_siblings"))

    def make(grouped, back, fix=None):
        p = Square()
        r = Circle()
        t = Triangle()
        sq = Square()
        g = VGroup(sq, p, r) if grouped else sq.add(p, r)
        out = _ev(fix) if fix else FadeOut(g, t)
        return scene(g, timeline=Sequential(ReplacementTransform(p, t), *([FadeIn(p)] if back else []), out)), \
            dict(p=p, r=r, t=t, sq=sq, g=g)

    for back in (True, False):
        s, h = make(False, back)
        err = refused(s)
        assert err.kind == "restructure" and err.drawn == [h["g"]]
        _no_source(str(err), *h, *_texts("FadeOut(g, t)"))
        s, h = make(True, back)
        err = refused(s)
        assert err.kind == "ordered" and _tree(err.structure, h) == ["sq", "t", "r"]
        call = _by_hand("FadeOut(g, t)", err, h)
        assert call == "FadeOut(VGroup(sq, t, r), t)"
        make(True, back, call)[0].to_wire()


def test_a_fade_of_several_owners_names_each_in_turn():
    """`FadeOut(g, h)` packs its operands into one group: the refusal names the first
    owner Manim wrote into and its members; with that satisfied by hand, the next refusal
    names the other, and with both the fade builds."""
    def make(fix=None):
        p, r, q, w, t, u = Square(), Circle(), Square(), Circle(), Triangle(), Star()
        g, h = VGroup(p, r), VGroup(q, w)
        out = _ev(fix) if fix else FadeOut(g, h)
        return scene(g, h, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(q, u), out)), \
            dict(p=p, r=r, q=q, w=w, t=t, u=u, g=g, h=h)

    s, ns = make()
    err = refused(s)
    assert err.owner is ns["g"] and _tree(err.structure, ns) == ["t", "r"]
    call = _by_hand("FadeOut(g, h)", err, ns)
    s, ns = make(call)
    again = refused(s)
    assert again.owner is ns["h"] and _tree(again.structure, ns) == ["u", "w"]
    call = _by_hand(call, again, ns)
    assert call == "FadeOut(VGroup(t, r), VGroup(u, w))"
    make(call)[0].to_wire()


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


def test_an_unordered_use_is_ordered_then_remedied_with_the_members_after_that_replacement(windows_route):
    """The solve places the replacement and the indication of `g` (each after an elastic
    hold): the model refuses the pair, naming both and the property that orders them.
    Satisfied by hand, the indication reads Manim's `g` between the two replacements, and
    the owner's property, satisfied by hand, builds."""
    from palladion.timeline.scenelist import OrderRefused

    def make(ordered: bool, fix=None):
        p, r, t, u = Square(), Circle(), Triangle(), Star()
        g = VGroup(p, r)
        rt, ind, ru = ReplacementTransform(p, t), _ev(fix) if fix else Indicate(g), ReplacementTransform(t, u)
        first, second = Sequential(Hold(), rt), Sequential(Hold(), ind)
        both = Sequential(first, second) if ordered else Parallel(first, second)
        return scene(g, timeline=Sequential(both, ru)), (rt, ind, first, second, t, r, dict(g=g, r=r, t=t))

    s, (rt, ind, first, second, _, _, _) = make(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    msg = str(e.value)
    assert f"ReplacementTransform at {at(rt)} and Indicate at {at(ind)}" in msg
    _order_facts(e.value, rt, ind)
    _no_source(msg, "first", "second", "ind", "rt")
    s, (_, _, _, _, t, r, ns) = make(True)
    err = refused(s)
    assert _by_hand("Indicate(g)", err, ns) == "Indicate(VGroup(t, r))" and list(err.members) == [t, r]
    assert MANIM["held"]["ordered_after"] == ["t", "g[1]"]
    make(True, "Indicate(VGroup(t, r))")[0].to_wire()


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
    return scene(j, q, timeline=Sequential(first, ReplacementTransform(p, t), out)), \
        keyed(p=p, q=q, r=r, t=t) | dict(j=j, h=h)


def test_branches_the_solve_places_are_refused_where_a_replacement_reads_their_order(windows_route):
    """Placed by the solve, the order of the three changes where the replacement writes
    (Manim's replace takes `t` out of `j` when `j` is on the scene): refused, naming two
    of them and the Sequential that orders them. Timed by their waits, the same Parallel
    is played in the order of its times, as the Sequential is: the same refusal of the
    fade, with the same remedy."""
    from palladion.timeline.scenelist import OrderRefused

    for how in ("placed", "timed_add"):  # the solve's placing; a kind the windows are not allowed
        s, _ = three_branches(how)
        with pytest.raises(OrderRefused, match="cannot establish the order of .* from the timeline.s structure"):
            s.to_wire()
    timed, ordered = three_branches("timed"), three_branches("ordered")
    assert _tree(refused(timed[0]).structure, timed[1]) == _tree(refused(ordered[0]).structure, ordered[1])


def test_three_branches_ordered_draw_manims_picture(pld_ir):
    """Ordered as the waits order them, the fade of `j` is refused (Manim's `j` lost `t`),
    and its remedy, as worded, draws Manim's picture: `t` stays."""
    s, ns = three_branches("ordered")
    err = refused(s)
    s, _ = three_branches("ordered", _by_hand("FadeOut(j)", err, ns))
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
    shared.handles = dict(s=s, b=b, c=c, E=E, m=m)
    return sc, (first, second)


def test_edits_the_solve_orders_are_refused_carrying_the_chain_that_joins_them_and_the_remedy_builds(windows_route):
    """The refusal carries, per edit, the chain of shared members that joins it to the
    replacement's part, as data; the message names the two edits alone."""
    from palladion.timeline.scenelist import OrderRefused

    sc, (first, second) = shared(placed=True)
    with pytest.raises(OrderRefused) as e:
        sc.to_wire()
    msg = str(e.value)
    name = {id(v): k for k, v in shared.handles.items()}
    assert [[name.get(id(o)) for o in c] for c in e.value.chains] == [list("cmbEs"), list("mbEs")]
    assert " through " not in msg
    _no_source(msg, *shared.handles, "VGroup(s, b)", "first", "second")
    _order_facts(e.value, first.items[1], second.items[1])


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
    same, and its property, satisfied by hand, names Manim's members."""
    assert REVIEW["c11"]["t"] is False
    s, ns = _covered_case(after=["FadeIn(p)"])
    assert _by_hand("FadeOut(g, t)", refused(s), ns) == "FadeOut(VGroup(t, r), t)"


def test_c12_a_fade_towards_an_owner_manim_wrote_into_names_each_operand_in_turn(pld_ir):
    """`FadeOut(g, target_position=h)` with both written into: the refusal names `g`'s
    members, then, so satisfied by hand, `h`'s; with both it builds."""
    def make(fix=None):
        p, r, q, w, t, u = Square(), Circle(), Square(), Circle(), Triangle(), Star()
        g, h = VGroup(p, r), VGroup(q, w)
        out = _ev(fix) if fix else FadeOut(g, target_position=h)
        return scene(g, h, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(q, u), out)), \
            dict(p=p, r=r, q=q, w=w, t=t, u=u, g=g, h=h)

    s, ns = make()
    first = _by_hand("FadeOut(g, target_position=h)", refused(s), ns)
    assert first == "FadeOut(VGroup(t, r), target_position=h)"
    s, ns = make(first)
    again = refused(s)
    assert again.owner is ns["h"] and _tree(again.structure, ns) == ["u", "w"]
    assert MANIM["held"]["c12_g"] == ["t", "g[1]"] and MANIM["held"]["c12_h"] == ["u", "h[1]"]
    _package(pld_ir, make(_by_hand(first, again, ns))[0])


def _pinned(ordered: bool, unpin: bool = False):
    """The shared case with both branches pinned at 2 s, each placed in it by the solve
    (after an elastic hold); `unpin`: both pins taken off, as the refusal words it."""
    s, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s, b), VGroup(b, c)
    out = Sequential(Hold(), FadeOut(c)) if unpin else Sequential(Hold(), FadeOut(c)).at(2)
    back = Sequential(Hold(), FadeIn(m)) if unpin else Sequential(Hold(), FadeIn(m)).at(2)
    both = Sequential(out, back) if ordered else Parallel(out, back)
    return scene(m, E, timeline=Sequential(both, ReplacementTransform(s, t))), (out, back)


def test_c13_the_order_refusal_of_pinned_branches_states_the_property_and_no_pin(pld_ir, windows_route):
    """Both branches pinned at 2 s: the property is that one fade ends before the other
    begins, and nothing of the pins is named (pins that keep it from holding are the
    timeline's to refuse: kept, the build refuses). Satisfied by hand, the fade out first
    and the pins taken off, it builds a package."""
    from palladion.timeline.scenelist import OrderRefused

    s, (out, back) = _pinned(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    assert not hasattr(e.value, "unpinned")
    _order_facts(e.value, *(i for x in (out, back) for i in x.items if not isinstance(i, Hold)))
    _no_source(str(e.value), "out", "back")
    assert pld_ir.build(_pinned(True)[0]).returncode != 0  # both pins kept: the solve cannot meet them
    _package(pld_ir, _pinned(True, unpin=True)[0])


def test_a2_a_pair_the_replay_raises_in_is_judged(windows_route):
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


def test_p1_1_a_replay_that_stops_refuses_the_scene_naming_where(windows_route):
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


def test_p1_1_a_stop_a_neighbour_causes_names_the_taker_and_changed_by_hand_builds(pld_ir):
    """A stop a neighbour causes names the taker and the TransformMatchingShapes, facts
    alone; changed by hand (a Sequential of the two), it builds a package: the model then
    plays the scene to its end."""
    def make(ordered: bool):
        a, z, b, p, t, v = Square(), Dot(), Square(), Square(), Triangle(), Circle()
        E = VGroup(p, v)
        tms, add = TransformMatchingShapes(a, b), Sequential(Hold(), Add(VGroup(a, z)))
        return scene(E, a, timeline=Sequential(Sequential(tms, add) if ordered else Parallel(add, tms),
                                               ReplacementTransform(p, t))), tms, add
    s, tms, add = make(False)
    with pytest.raises(O.ModelStopped) as e:
        s.to_wire()
    assert e.value.kind == "neighbour" and e.value.taker is add.items[1]
    _facts_only(e.value)
    _package(pld_ir, make(True)[0])


def test_a_raise_in_some_orders_is_judged_by_the_part_rule(windows_route):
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


def _made_in(path, name: str) -> str:
    """A generated script's handle as a message names it: its class and its line."""
    lines = path.read_text().splitlines()
    k, line = next((k, x) for k, x in enumerate(lines, 1) if x.startswith(f"{name} = "))
    return f"the {line.split(' = ', 1)[1].split('(')[0]} made at {path}:{k}"


def _stop(name: str, tmp_path) -> tuple:
    """The recorded scene `name`, its first refusal (a stop), and its script."""
    script = Script(_recorded(name))
    path = tmp_path / f"{name}.py"
    text, at_line = script.source()
    path.write_text(text)
    with pytest.raises(O.ModelStopped) as e:
        runpy.run_path(str(path))["s"].to_wire()
    return e.value, script, path, at_line


# Scenes the padding guard (`scenelist._guard`) stops before the flow their tests follow (each in `BLOCKED`):
# own0687's first matching records its parts' families (its own alignment, `scenelist._apply`), and its
# second matching's source holds one; own0446's FadeTransform and own0844's replacement, each met in its play
# by the matching beside it, record their sources' families, which that matching's source holds
# (`SceneList._matched_edit`). The hand rows (`HAND_REMEDY`) keep each flow's end-to-end fixture.
_MATCHED_PARTS = pytest.mark.xfail(strict=True, raises=AssertionError, reason=(
    "padding guard: a matching's own alignment records its parts, and a later matching's source holds one"))
_MET_BESIDE_MATCHING = pytest.mark.xfail(strict=True, raises=AssertionError, reason=(
    "padding guard: an alignment met by the matching beside it records its source, which the matching's "
    "source holds"))


@_MATCHED_PARTS
def test_a_stop_where_the_sources_member_is_in_the_foreground_names_the_entry_to_take_out(pld_ir, tmp_path):
    """own0687: `x3`, a member of both TransformMatchingShapes' sources, is in the
    foreground list, so each one's own start takes its groups apart (Manim's add puts the
    foreground back on top). The refusal names the entry and what taking it out changes;
    changed by hand so its closing holds, then the refusals it meets, it builds."""
    e, script, path, _ = _stop("own0687", tmp_path)
    x3 = _made_in(path, "x3")
    assert e.kind == "foreground" and [made(x) for x in e.entries] == [x3]
    _facts_only(e)
    assert f"Before the timeline the foreground list holds {x3}, whose family holds" in str(e)
    _no_source(str(e), "x3", "g0", "g1", "t1")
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
    assert e.kind == "foreground"
    _facts_only(e)
    ns, met, other = _remedied(script, path, "gen0538")
    assert other is None
    built = pld_ir.build(ns["s"])
    errs = [_json.loads(x) for x in built.stderr.splitlines() if x.startswith("{")]
    lines = {k for k, v in script.source()[1].items() if v in ("a5", "a6", "a7")}
    assert built.returncode != 0 and errs and all(x["code"] == "PROPERTY_CONFLICT" for x in errs)
    assert all({int(n) for n in __import__("re").findall(r"gen0538\.py:(\d+)", x["message"])} - {4} <= lines
               for x in errs), built.stderr


@pytest.mark.parametrize("name, entry", [pytest.param("own0687", "x3", marks=_MATCHED_PARTS), ("gen0538", "g2")])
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


def _hand_remedy(name: str) -> dict:
    """The hand rows of the foreground and the neighbour remedy flows, with no matching after
    an alignment: own0687 without its second matching, and a matching beside an `Indicate`
    whose start adds a group that holds a part of the matching's source (their remedied
    forms in the pinned Manim: `remedied_fg_hand`, `remedied_nb_hand`)."""
    if name == "fg_hand":
        case = _recorded("own0687")
        return {**case, "name": name, "steps": case["steps"][:-1], "after": case["after"][:-1]}
    return {"name": name, "leaves": {"x0": "Dot", "x1": "Square", "x2": "Triangle", "y": "Circle", "t2": "Dot"},
            "groups": [["g0", ["x2"]], ["t1", ["t2"]], ["k", ["x2", "y"]]],
            "steps": [["add", ["x2", "y"]],
                      ["play", [{"a": "ReplacementTransform", "m": "x1", "t": "x0", "label": "a1"}]],
                      ["play", [{"a": "TransformMatchingShapes", "m": "g0", "t": "t1", "label": "a2"},
                                {"a": "Indicate", "m": "k", "label": "a3"}]]]}


@pytest.mark.parametrize("name, kind", [("fg_hand", "foreground"), ("nb_hand", "neighbour")])
def test_each_remedy_flow_builds_and_draws_as_manim_does(name, kind, pld_ir, tmp_path):
    """Each remedy flow end to end on its hand row (`_hand_remedy`): the scene stops with
    the flow's refusal first, its remedies as worded build, the SDK's lists before the
    timeline are the pinned Manim's for the remedied scene, the model plays it as Manim does
    after every play, every order of its events the tree allows agrees, and it packages."""
    from palladion.timeline.tests.test_scenelist import Replay

    rec = R3[f"remedied_{name}"]
    script = Script(_hand_remedy(name))
    path = tmp_path / f"{name}.py"
    path.write_text(script.source()[0])
    with pytest.raises(O.ModelStopped) as first:
        runpy.run_path(str(path))["s"].to_wire()
    assert first.value.kind == kind, str(first.value)
    ns, met, other = _remedied(script, path, name)
    assert other is None and met[0][1].kind == kind
    s = ns["s"]
    named = {id(v): k for k, v in ns.items() if not k.startswith("_")}
    assert [named.get(id(m)) for m in s._manim_list] == rec["lists"]["mobjects"]
    assert [named.get(id(m)) for m in s._manim_foreground] == rec["lists"]["foreground"]
    assert Replay({**rec["case"], "after": [rec["lists"], *rec["after"]]}).run() == len(rec["after"])
    assert _orders_agree(s)
    _package(pld_ir, s)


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
    assert got.kind == "internal"
    _facts_only(got)
    assert f"TransformMatchingShapes at {at(tms)}" in str(got) and "a defect of the SDK: report it" in str(got)
    assert "the two kinds this refusal states a condition for" not in str(got)


@_MET_BESIDE_MATCHING
def test_a_stop_a_neighbour_causes_orders_the_construct_first(pld_ir, tmp_path):
    """own0446: the start of the FadeTransform beside the TransformMatchingShapes adds a
    member of its source, taking its groups apart. The property: the FadeTransform begins
    after the TransformMatchingShapes ends; satisfied by hand, it builds."""
    e, script, path, at_line = _stop("own0446", tmp_path)
    tms, taker = (f"{path}:{k}" for k in sorted(at_line, key=lambda k: at_line[k]) if at_line[k] in ("a3", "a4"))
    assert e.kind == "neighbour"
    assert f"the start of the FadeTransform at {taker} takes them apart" in str(e)
    _facts_only(e)
    ns, met, other = _remedied(script, path, "own0446")
    assert other is None
    _package(pld_ir, ns["s"])


def test_a_neighbours_possible_stop_states_the_property_and_no_anchor(pld_ir, windows_route):
    """own0446 with the FadeTransform anchored to the TransformMatchingShapes' start (a
    possible stop: the order applied plays it after, the solve beside): the property is
    that the FadeTransform begins after the TransformMatchingShapes ends, and no anchor is
    named (one that keeps it from doing so is the timeline's to refuse); satisfied by hand
    (a Sequential, the anchor taken off), it builds."""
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
    assert e.value.kind == "neighbour" and e.value.taker is ft
    assert f"may take them apart while the play of {it(branch.items[1])} runs: the model cannot establish their " \
           "order from the timeline's structure" in str(e.value)
    _facts_only(e.value)
    assert ".at" not in str(e.value)
    _package(pld_ir, make(True)[0])


def test_a_neighbour_stop_in_the_other_order_runs_its_chain_to_a_build(pld_ir, tmp_path):
    """gen0434: the clean-up of the first TransformMatchingShapes takes the second's groups
    apart; the property has the first begin after the second ends (the other way round
    from the authored order), and the owner refusals it then meets, each satisfied by
    hand, lead to a build."""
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


# -- the cut: each remedy a property in words, with the facts by class and line, satisfied by
# hand on the shapes the two reads broke (`owners_manim.json`'s `review4`: Manim's pictures)
R4 = MANIM["review4"]


def _ancestor(fix=None, grouped=False):
    """An ancestor that draws itself above the owner Manim wrote into: `outer` is a Square
    with `inner` as its member, `inner` holds `src`, replaced by `tgt`."""
    src = Square()
    tgt = Triangle()
    inner = VGroup(src)
    sq = Square()
    outer = VGroup(sq, inner) if grouped else sq.add(inner)
    s = scene(outer, timeline=Sequential(ReplacementTransform(src, tgt), _ev(fix) if fix else FadeOut(outer)))
    return s, keyed(src=src, tgt=tgt, sq=sq) | dict(inner=inner, outer=outer)


def test_an_ancestor_that_draws_itself_is_restructured_and_then_draws_manims_picture(pld_ir):
    """`outer` draws itself (a Square) beside `inner`, which Manim's clean-up wrote into:
    the message says so and lists Manim's members of `inner`, and closes on the fade naming
    neither `inner` nor what holds it. A correct scene written by hand (`outer` a VGroup of
    the square and `inner`, the fade naming Manim's structure) closes that refusal and
    draws Manim's picture: the square and the target fade together, and nothing is left
    (`review4`'s `ancestor`)."""
    s, h = _ancestor()
    err = refused(s)
    assert err.kind == "restructure" and err.owner is h["inner"] and err.drawn == [h["outer"]]
    assert _tree(err.structure, h) == ["tgt"]
    _facts_only(err)
    _no_source(str(err), *h, *_texts("FadeOut(outer)"))
    s, h = _ancestor(grouped=True)
    err = refused(s)
    assert err.kind == "ordered" and err.owner is h["inner"] and _tree(err.structure, h) == ["tgt"]
    assert R4["ancestor"]["inner"] == ["t"]  # Manim's `inner` holds the target alone
    call = _by_hand("FadeOut(outer)", err, h)
    assert call == "FadeOut(VGroup(sq, VGroup(tgt)))"
    s, h = _ancestor(call, grouped=True)
    ev, last = _evaluated(pld_ir, s)
    mid = (last + 30) // 2  # half way through the one-second fade, which starts after the replacement
    assert ev.style("sq", mid)[7] == pytest.approx(R4["ancestor"]["mid"]["outer"], abs=1e-6)
    assert ev.style("tgt", mid)[7] == pytest.approx(R4["ancestor"]["mid"]["t"], abs=1e-6)
    want = R4["ancestor"]["on"]
    assert {k: ev.visible(k, last) for k in ("sq", "tgt", "src")} == {"sq": want["outer"], "tgt": want["t"],
                                                                      "src": want["p"]}


def test_a_target_whose_own_members_manim_changed_is_carried_with_them_and_draws_manims_picture(pld_ir):
    """`grp` gets `held` in `src`'s slot, then `held` gets `tgt` in `first`'s: the refusal
    carries `grp`'s members with `held`'s own, each with the replacement that wrote it, so
    naming that structure names no owner Manim changed (the read's remedy named `held` and
    was refused again). Satisfied by hand it builds, and draws Manim's picture."""
    def make(fix=None):
        src = Square()
        rest = Circle()
        first = Dot()
        second = Star()
        tgt = Triangle()
        grp = VGroup(src, rest)
        held = VGroup(first, second)
        rp = ReplacementTransform(src, held)
        ra = ReplacementTransform(first, tgt)
        return scene(grp, timeline=Sequential(rp, ra, _ev(fix) if fix else FadeOut(grp))), \
            keyed(src=src, rest=rest, first=first, second=second, tgt=tgt) | dict(grp=grp, held=held), (rp, ra)

    s, h, (rp, ra) = make()
    err = refused(s)
    assert err.kind == "ordered" and _tree(err.structure, h) == [["held", ["tgt", "second"]], "rest"]
    want = R4["nested_target"]
    assert [want["g"], want["h"]] == [["h", "r"], ["t", "b"]]
    msg = str(err)
    (_, run, sub), _ = err.structure
    assert [e.item for e in run] == [rp] and [[e.item for e in r] for _, r, _ in sub] == [[ra], []]
    _facts_only(err)
    _no_source(msg, *h, *_texts("FadeOut(grp)"))
    call = _by_hand("FadeOut(grp)", err, h)
    assert call == "FadeOut(VGroup(VGroup(tgt, second), rest))"
    s, h, _ = make(call)
    ev, last = _evaluated(pld_ir, s)
    names = dict(src="p", rest="r", first="a", second="b", tgt="t")
    assert {k: ev.visible(k, last) for k in names} == {k: want["on"][v] for k, v in names.items()}


def test_an_owner_reached_through_a_group_the_call_names_is_named_by_class_and_line(pld_ir):
    """`Indicate(grp)` names `grp` earlier; `FadeOut(outer)` names `outer`, which holds it.
    The message names `outer` and `grp` by class and line (no name an earlier call gave
    either); satisfied by hand (`outer` written out with `grp`'s structure in its place),
    the scene builds and draws Manim's picture (`review4`'s `alias`)."""
    def make(fix=None):
        src = Square()
        rest = Circle()
        tgt = Triangle()
        grp = VGroup(src, rest)
        outer = Group(grp)
        return scene(outer, timeline=Sequential(Indicate(grp), ReplacementTransform(src, tgt),
                                                _ev(fix) if fix else FadeOut(outer))), \
            keyed(src=src, rest=rest, tgt=tgt) | dict(grp=grp, outer=outer)

    s, h = make()
    err = refused(s)
    assert err.kind == "ordered" and err.owner is h["grp"] and err.root is h["outer"]
    assert f"within its subject ({made(h['outer'])}), {made(h['grp'])}" in str(err)
    assert _tree(err.structure, h) == ["tgt", "rest"] and R4["alias"]["g"] == ["t", "r"]
    _no_source(str(err), *h, *_texts("FadeOut(outer)"), "Indicate(grp)")
    call = _by_hand("FadeOut(outer)", err, h)
    assert call == "FadeOut(Group(VGroup(tgt, rest)))"
    s, h = make(call)
    ev, last = _evaluated(pld_ir, s)
    names = dict(src="p", rest="r", tgt="t")
    assert {k: ev.visible(k, last) for k in names} == {k: R4["alias"]["on"][v] for k, v in names.items()}


def test_an_unordered_use_states_that_it_ends_before_the_replacement_and_names_no_anchor(pld_ir, windows_route):
    """The use is anchored to the replacement's start (`.at(rt.start)`), in another branch
    of the Parallel: the property is that it ends before the replacement begins, and the
    message says nothing of the anchor or of a Sequential (an anchor that keeps the use from
    ending first is the timeline's to refuse). Satisfied by hand (the use first, then the
    replacement, the anchor taken off), it builds."""
    def make(fix: bool):
        src = Square()
        rest = Circle()
        tgt = Triangle()
        dot = Dot()
        grp = VGroup(src, rest)
        rt = ReplacementTransform(src, tgt)
        use = dot.animate.next_to(grp)
        timeline = Sequential(use, rt) if fix else Parallel(rt, use.at(rt.start))
        return scene(grp, dot, timeline=timeline), keyed(src=src, rest=rest, tgt=tgt, dot=dot) | dict(grp=grp), \
            (rt, use)

    s, h, (rt, use) = make(False)
    err = refused(s)
    assert err.kind == "unordered" and err.edge.item is rt
    _facts_only(err)
    assert "Sequential" not in str(err) and ".at" not in str(err) and "anchor" not in str(err)
    _no_source(str(err), *h, *_texts("dot.animate.next_to(grp)"))
    _package(pld_ir, make(True)[0])


def test_a_foreground_stop_names_every_entry_in_the_source_family_and_the_property_builds():
    """`left` and `right`, both members of the source, are each a foreground entry: the
    property names both by class and line (taking out only `left` stops again at the same
    TransformMatchingShapes, as Manim re-appends `right`); satisfied by hand, it builds."""
    def make(taken=()):
        left = Square()
        right = Circle()
        tgt = Triangle()
        dot = Dot()
        star = Star()
        grp = VGroup(left, right)
        s = TL.Scene(fps=30)
        s.add(grp, dot)
        s.add_foreground_mobjects(left, right)
        names = dict(left=left, right=right, tgt=tgt, dot=dot, star=star, grp=grp)
        s.remove_foreground_mobjects(*(names[x] for x in taken))
        s.timeline = Sequential(TransformMatchingShapes(grp, tgt), ReplacementTransform(dot, star))
        return s, names

    s, h = make()
    e = _stopped(s)
    assert e.kind == "foreground" and e.entries == [h["left"], h["right"]]
    _facts_only(e)
    _no_source(str(e), *h)
    s, h = make(["left"])
    assert _stopped(s).entries == [h["right"]]  # one taken out: the other still stops the same transform
    make(["left", "right"])[0].to_wire()


def test_a_foreground_stop_names_the_entry_by_class_and_line_not_by_a_helpers_names():
    """The foreground call is in a helper (`sc.add_foreground_mobjects(entry)`), and the
    transform is made by another (`make_tm(local, target)`): the property names the entry
    by its class and the line that made it, never `sc`, `entry` or `local`; satisfied by
    hand, the scene builds."""
    def foreground(sc, entry):
        sc.add_foreground_mobjects(entry)

    def make_tm(local, target):
        return TransformMatchingShapes(local, target)

    def make(taken: bool):
        piece = Square()
        tgt = Circle()
        dot = Dot()
        star = Star()
        s = TL.Scene(fps=30)
        s.add(piece, dot)
        foreground(s, piece)
        if taken:
            s.remove_foreground_mobjects(piece)
        s.timeline = Sequential(make_tm(piece, tgt), ReplacementTransform(dot, star))
        return s, dict(piece=piece, tgt=tgt, dot=dot, star=star)

    s, h = make(False)
    e = _stopped(s)
    assert e.kind == "foreground"
    _facts_only(e)
    _no_source(str(e), *h, "sc", "entry", "local", "target")
    make(True)[0].to_wire()


def test_a_neighbours_stop_names_no_anchor_into_an_animation_group_member(pld_ir, windows_route):
    """The wait beside the two branches is anchored to `fade`, a member of the Succession:
    the stop names the Succession, the play the tree leaves unordered against the
    transform, closes on the structure ordering the two, and names no anchor (with the
    anchors kept the build refuses it, the timeline's refusal); changed by hand so the
    closing holds, the anchors taken off, the scene builds a package."""
    def make(ordered: bool, unpin: bool = False):
        piece = Square()
        tgt = Square()
        dot = Dot()
        src = Dot()
        star = Star()
        s = TL.Scene(fps=30)
        s.add(piece, src)
        tm = TransformMatchingShapes(piece, tgt, run_time=2)
        fade = FadeIn(VGroup(piece, dot))
        sg = Succession(Wait(.5), fade)
        w = Wait(1) if unpin else Wait(1).at(fade.start).until(1.5)
        s.timeline = Sequential(Parallel(Sequential(tm, sg), w) if ordered else Parallel(tm, sg, w),
                                ReplacementTransform(src, star))
        return s, (tm, sg, w), dict(piece=piece, tgt=tgt, dot=dot, src=src, star=star)

    s, (tm, sg, w), h = make(False)
    e = _stopped(s)
    assert e.kind == "neighbour" and e.taker is sg  # the play the solve leaves unordered, not a member of it
    _facts_only(e)
    assert ".at" not in str(e) and ".until" not in str(e)
    _no_source(str(e), *h)
    assert pld_ir.build(make(True)[0]).returncode != 0  # the anchors kept: the solve cannot meet them
    _package(pld_ir, make(True, unpin=True)[0])


def test_an_animate_chain_that_names_the_owner_twice_names_the_structure_at_both(pld_ir):
    """`grp.animate.next_to(grp)` after `ReplacementTransform(src, tgt)`: Manim moves the
    group holding `[tgt, rest]` next to that same group. The property names this call;
    satisfied by hand at both places, it builds."""
    def make(fix=None):
        src = Square()
        rest = Circle()
        tgt = Triangle()
        grp = VGroup(src, rest)
        return scene(grp, timeline=Sequential(ReplacementTransform(src, tgt),
                                              _ev(fix) if fix else grp.animate.next_to(grp))), \
            dict(src=src, rest=rest, tgt=tgt, grp=grp)

    s, h = make()
    err = refused(s)
    _no_source(str(err), *h, *_texts("grp.animate.next_to(grp)"))
    call = _by_hand("grp.animate.next_to(grp)", err, h)
    assert call == "VGroup(tgt, rest).animate.next_to(VGroup(tgt, rest))"
    _package(pld_ir, make(call)[0])


@pytest.mark.parametrize("nested", [False, True])
def test_a_sibling_in_an_animation_group_is_named_as_the_taker(nested, pld_ir):
    """`AnimationGroup(TransformMatchingShapes(grp, tgt), FadeIn(VGroup(left, dot)))`, and
    the read's nested form inside `AnimationGroup(..., Wait(2))`: the fade-in's set-up adds
    `left`, taking the transform's groups apart. The stop names the fade-in (the member then
    acting, not the group holding both) and closes on the structure ordering it and the
    play holding the transform; changed by hand so that holds (the transform's group
    first, the fade-in after it in a Sequential), the scene builds a package."""
    def make(fix: bool):
        left = Square()
        right = Circle()
        top = Square()
        bottom = Circle()
        dot = Dot()
        src = Dot()
        star = Star()
        grp, tgt = VGroup(left, right), VGroup(top, bottom)
        tms, fade = TransformMatchingShapes(grp, tgt), FadeIn(VGroup(left, dot))
        if fix:
            both = Sequential(AnimationGroup(tms, Wait(2)), fade) if nested else Sequential(tms, fade)
        else:
            both = AnimationGroup(AnimationGroup(tms, fade), Wait(2)) if nested else AnimationGroup(tms, fade)
        return scene(grp, src, timeline=Sequential(both, ReplacementTransform(src, star))), (tms, fade, both), \
            dict(left=left, right=right, top=top, bottom=bottom, dot=dot, src=src, star=star, grp=grp, tgt=tgt)

    s, (tms, fade, both), h = make(False)
    e = _stopped(s)
    assert e.kind == "neighbour" and e.taker is fade and e.play is both
    assert f"the start of the FadeIn at {at(fade)} takes them apart" in str(e)
    assert f"while the play of {it(tms)} runs (its play is {it(both)})" in str(e)
    _facts_only(e)
    _no_source(str(e), *h)
    _package(pld_ir, make(True)[0])


# -- the closing rule: every refusal states facts and ends on one condition, false whenever
# it is raised, under which (by the detection's own definition) it is not; per kind, a scene
# changed by hand so that condition holds no longer raises that refusal
def _inner_drawn(fixed: bool = False):
    """The read's P1 shape: `h`, a Square that draws itself, holds `a`; `g` holds `p` and
    `h`; both `p` and `a` are replaced, then `g` faded. `fixed`: a correct scene written by
    hand (`h` a VGroup of its own square and `a`, the fade naming Manim's structure)."""
    p, q, a, t = Square(), Circle(), Dot(), Triangle()
    hsq = Square()
    h = VGroup(hsq, a) if fixed else hsq.add(a)
    g = VGroup(p, h)
    out = FadeOut(VGroup(q, VGroup(hsq, t))) if fixed else FadeOut(g)
    s = scene(g, timeline=Sequential(ReplacementTransform(p, q), ReplacementTransform(a, t), out))
    return s, keyed(p=p, q=q, a=a, t=t, hsq=hsq) | dict(h=h, g=g), out


def _in_play(fixed: bool = False):
    """The read's (b) shape: the fade of `g` in the Succession that holds the replacement
    of its member, after a wait; `fixed`: the fade after the Succession."""
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = FadeOut(g)
    timeline = Sequential(Succession(rt, Wait(1), group=g), out) if fixed else Succession(rt, Wait(1), out, group=g)
    return scene(g, timeline=timeline), dict(p=p, r=r, t=t, g=g), (rt, out, timeline)


def _unordered_after_a_write(fixed: bool = False):
    """The read's (c) shape: `g`'s first member replaced, then its second replaced beside a
    use of `g` (of another length: two plays), with a `Hold` beside them so that no window
    orders the two (`.animate` is a window kind); `fixed`: the use after that replacement."""
    a, b, t, u, dot = Square(), Circle(), Triangle(), Star(), Dot()
    g = VGroup(a, b)
    rb = ReplacementTransform(b, u, run_time=2)
    use = dot.animate.next_to(g)
    later = Sequential(rb, use) if fixed else Parallel(rb, use, Hold())
    return scene(g, dot, timeline=Sequential(ReplacementTransform(a, t), later)), dict(a=a, b=b, t=t, u=u, g=g), \
        (rb, use)


def _unfollowed(fixed: bool = False):
    p, r, t, q, u = Square(), Circle(), Triangle(), Dot(), Star()
    g = VGroup(p, r)
    s = TL.Scene(fps=30)
    s.add(g)
    s.replace(p, t), (line := sys._getframe().f_lineno)
    if fixed:
        g.add(q)
    else:
        g.submobjects.append(q)
    s.timeline = Sequential(ReplacementTransform(q, u), FadeOut(g))
    return s, dict(p=p, r=r, t=t, q=q, u=u, g=g), line


def _foreground_through_a_write(fixed: bool = False):
    """The read's (e) shape: `VGroup(a, b)` in the foreground before the timeline; `a` is
    replaced by `t` (written into the group), `b` faded out (which splits the group's
    entry, leaving `t` an entry), then `t` matched: the stop's foreground member is `t`,
    which came from the group; `fixed`: the group out of the foreground list first."""
    a, b, t, u, p, w = Square(), Circle(), Triangle(), Star(), Dot(), Square()
    grp = VGroup(a, b)
    s = TL.Scene(fps=30)
    s.add(grp, p)
    s.add_foreground_mobjects(grp)
    if fixed:
        s.remove_foreground_mobjects(grp)
    s.timeline = Sequential(ReplacementTransform(a, t), FadeOut(b), TransformMatchingShapes(t, u),
                            ReplacementTransform(p, w))
    return s, dict(a=a, b=b, t=t, u=u, grp=grp)


def _neighbour(fixed: bool = False):
    a, z, b, p, t = Square(), Dot(), Square(), Square(), Triangle()
    E = VGroup(p, Circle())
    tms, add = TransformMatchingShapes(a, b), Sequential(Hold(), Add(VGroup(a, z)))
    s = scene(E, a, timeline=Sequential(Sequential(tms, add) if fixed else Parallel(add, tms),
                                        ReplacementTransform(p, t)))
    return s, dict(a=a, z=z, b=b, p=p, t=t, E=E), (tms, add.items[1])


def _order_by_times(fixed: bool = False):
    """A.5's shape with the fade out pinned at 0 s and the fade in at 2 s: their times part
    them, but the tree leaves them unordered (the solve places pinned leaves);
    `fixed`: a Sequential of the two, unpinned."""
    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    out, back = (FadeOut(c), FadeIn(m)) if fixed else (FadeOut(c).at(0), FadeIn(m).at(2))
    both = Sequential(out, back) if fixed else Parallel(out, back)
    return scene(m, E, timeline=Sequential(both, ReplacementTransform(s_, t))), dict(b=b, c=c, E=E, m=m), (out, back)


def _raised(s):
    from palladion.timeline.scenelist import OrderRefused

    try:
        s.to_wire()
    except (O.OwnerRefused, OrderRefused) as e:
        return e
    return None


def _signature(e) -> tuple:
    """A refusal's type, kind and subject (the owner, else the construct, else the pair),
    each by how a message names it (the same lines in a scene made again)."""
    if e is None:
        return None
    if getattr(e, "owner", None) is not None:
        subject = made(e.owner)
    elif getattr(e, "item", None) is not None:
        subject = at(e.item)
    else:
        subject = tuple(at(i) for i in getattr(e, "items", ()) if i is not None)
    return type(e).__name__, getattr(e, "kind", ""), subject


KINDS = ["ordered", "restructure", "unordered", "in_play", "unfollowed", "foreground", "neighbour", "order"]


@pytest.mark.parametrize("kind", KINDS)
def test_every_refusal_states_facts_alone_and_a_hand_change_ends_it(kind, request):
    """Each refusal of this head states facts alone: no closing sentence, no "To build",
    no claim about the picture or a later refusal; the facts are asserted on its shape. A
    scene changed by hand no longer raises a refusal of that type and kind about the same
    subject (it may raise another, or build). The unordered and order kinds are the windows
    route's (`windows_route`): the solve orders their pairs (`test_solved_twins`)."""
    if kind in ("unordered", "order"):
        request.getfixturevalue("windows_route")
    if kind == "ordered":
        s, h, items = plain()
        e = refused(s)
        assert e.kind == "ordered"
        _facts_only(e)
        _message_states_the_facts(e, items, h, "FadeOut(g)")
        fixed = plain("FadeOut(VGroup(t, r))")[0]
    elif kind == "restructure":
        s, h, out = _inner_drawn()
        e = refused(s)
        assert e.kind == "restructure" and e.owner is h["g"] and e.drawn == [h["h"]]
        assert _tree(e.structure, h) == [("q"), ["h", ["t"]]]
        _facts_only(e)
        _no_source(str(e), *h, "hsq")
        fixed = _inner_drawn(True)[0]
    elif kind == "unordered":
        s, h, (rb, use) = _unordered_after_a_write()
        e = refused(s)
        assert e.kind == "unordered" and e.owner is h["g"] and [x.item for x in e.edges] == [rb]
        assert f"whose members Manim's clean-up of {it(rb)} changes: the model cannot establish the order of that " \
               f"replacement against this .animate from the timeline's structure" in str(e)
        _facts_only(e)
        _no_source(str(e), *h, "rb", "use", "dot")
        fixed = _unordered_after_a_write(True)[0]
    elif kind == "in_play":
        s, h, (rt, out, timeline) = _in_play()
        e = refused(s)
        assert e.kind == "in_play" and e.owner is h["g"]
        assert f"the clean-up of {it(timeline)} writes into it ({it(rt)} changing its members" in str(e)
        _facts_only(e)
        _no_source(str(e), *h, "rt", "out")
        fixed = _in_play(True)[0]
    elif kind == "unfollowed":
        s, h, line = _unfollowed()
        e = refused(s)
        assert e.kind == "unfollowed" and e.owner is h["g"]
        assert str(e).startswith(f"Manim's member list of {made(h['g'])} is tracked apart from the SDK's")
        assert f"{__file__}:{line}" not in str(e)
        assert "made by add, add_to_back, insert and remove" in str(e)
        _facts_only(e)
        fixed = _unfollowed(True)[0]
    elif kind == "foreground":
        s, h = _foreground_through_a_write()
        e = _stopped(s)
        assert e.kind == "foreground" and e.entries == [h["grp"]]
        assert f"Before the timeline the foreground list holds {made(h['grp'])}, whose family holds" in str(e)
        _facts_only(e)
        _no_source(str(e), *h)
        fixed = _foreground_through_a_write(True)[0]
    elif kind == "neighbour":
        s, h, (tms, add) = _neighbour()
        e = _stopped(s)
        assert e.kind == "neighbour" and e.taker is add and e.play is tms
        assert f"the start of {it(add)} may take them apart while the play of {it(tms)} runs: {UNPROVEN}" in str(e)
        _facts_only(e)
        _no_source(str(e), *h, "tms", "add")
        fixed = _neighbour(True)[0]
    else:
        from palladion.timeline.scenelist import OrderRefused

        s, h, (out, back) = _order_by_times()
        with pytest.raises(OrderRefused) as got:
            s.to_wire()
        e = got.value
        _order_facts(e, out, back)
        _no_source(str(e), *h, "out", "back")
        fixed = _order_by_times(True)[0]
    assert _signature(_raised(fixed)) != _signature(e)


def test_the_reads_cases_state_only_what_the_detection_records(windows_route):
    """The deletion read's three false facts, each now what the detection records or
    gone: an order fixed by lengths but unproven by the model is "cannot establish the
    order", in the order refusal and an unordered use alike; a node whose list Manim
    emptied is restructured with no claim about its drawing; and an owner whose lists are
    tracked apart names no call that started the tracking."""
    from palladion.timeline.scenelist import OrderRefused

    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    out, back = FadeOut(c), FadeIn(m)
    s = scene(m, E, timeline=Sequential(Parallel(out, Sequential(Wait(3), back), Hold()), ReplacementTransform(s_, t)))
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    _order_facts(e.value, out, back)

    p, r, t, dot = Square(), Circle(), Triangle(), Dot()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    s = scene(g, dot, timeline=Parallel(rt, Sequential(Wait(3), dot.animate.next_to(g)), Hold()))
    e = refused(s)
    assert e.kind == "unordered" and "the model cannot establish the order of that replacement against this " \
        ".animate from the timeline's structure" in str(e)
    _facts_only(e)

    p, t = Square(), Triangle()
    h = Square().add(t)
    s = scene(h, VGroup(p), timeline=Sequential(ReplacementTransform(p, t), FadeOut(h)))
    e = refused(s)
    assert e.kind == "restructure" and e.drawn == [h] and e.members == ()
    _facts_only(e)

    for again in (False, True):
        p, t, q, u, w, z = Square(), Triangle(), Dot(), Star(), Circle(), Square()
        g = VGroup(p, w) if again else VGroup(p)
        s = TL.Scene(fps=30)
        s.add(g)
        s.replace(p, t), (line := sys._getframe().f_lineno)
        g.submobjects.append(q)
        if again:
            s.replace(w, z)
        s.timeline = Sequential(ReplacementTransform(q, u), FadeOut(g))
        e = refused(s)
        assert e.kind == "unfollowed" and str(e).startswith(
            f"Manim's member list of {made(g)} is tracked apart from the SDK's"), str(e)
        assert f"{__file__}:{line}" not in str(e)
        assert "holding other members" not in str(e)
        _facts_only(e)


def test_a_node_that_draws_itself_inside_the_listed_structure_is_restructured_and_the_correct_scene_draws_manims(
        pld_ir):
    """The read's P1: `h` (a Square that draws itself) inside `g`'s structure, both written
    into. Writing the listed structure in `g`'s place would leave `h`'s own square on
    screen where Manim's fade takes it off, so the refusal is "restructure", naming `h`. A
    correct scene written by hand (`h` a VGroup of its square and `a`) draws Manim's
    picture: nothing is left (`review4`'s `inner_drawn`)."""
    want = R4["inner_drawn"]
    assert want["g"] == ["q", "h"] and want["h"] == ["t"]
    s, h, _ = _inner_drawn()
    assert refused(s).kind == "restructure"
    s, h, _ = _inner_drawn(True)
    ev, last = _evaluated(pld_ir, s)
    on = want["on"]
    assert {k: ev.visible(k, last) for k in ("p", "q", "a", "t", "hsq")} == \
        {"p": on["p"], "q": on["q"], "a": on["a"], "t": on["t"], "hsq": on["h"]}


def test_a_copy_is_named_by_the_line_that_copied_it():
    """A handle made by `copy()` is named by the copy's line, for every handle class that
    stamps one: a group (no node), a leaf (its node), and a selection of an equation."""
    original = VGroup(Dot())
    copied, line = original.copy(), sys._getframe().f_lineno
    assert O.made_at(copied) == (__file__, line) != O.made_at(original)
    leaf = Square()
    twin, line = leaf.copy(), sys._getframe().f_lineno
    assert O.made_at(twin) == (__file__, line) != O.made_at(leaf)
    with using_measure_provider(FakeStructures()):
        eq = MathTex("a", "+", "b")
        part = eq[1]
        again, line = part.copy(), sys._getframe().f_lineno
        assert O.made_at(again) == (__file__, line) != O.made_at(part)
    s = scene(copied, timeline=Sequential(ReplacementTransform(copied[0], Square()), FadeOut(copied)))
    e = refused(s)
    assert e.owner is copied and f"names, as its subject, {made(copied)}" in str(e)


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
    """`LaggedStart(ind)`'s argument is an animation, not a handle: the refusal of the
    indication in it names the owner by its class and line, never by an argument's text."""
    x = Square()
    y = Circle()
    tgt = Triangle()
    grp = VGroup(x, y)
    ind = Indicate(grp)
    err = refused(scene(grp, timeline=Sequential(ReplacementTransform(x, tgt), LaggedStart(ind))))
    assert err.owner is grp and made(grp) in str(err) and f"The Indicate at {at(ind)}" in str(err)
    _no_source(str(err), "ind", "grp", "tgt", "Indicate(grp)", "LaggedStart(ind)")


def test_events_not_proven_after_a_raise_are_judged(windows_route):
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


def test_p1_3_a_bring_to_back_of_a_group_off_the_lists_leaves_h_listed_as_manims():
    """`bring_to_back(VGroup(y))` removes by identity, as Manim's: the new group is on no
    list, so `h` stays listed, and the replace before the timeline finds `x` in `h` in the
    SDK's search as in Manim's (`h` holds `[p, y]`, the record's). The replacements
    `p -> u -> p` leave Manim's `h` as it was, which is the SDK's: the fade of `h` builds.
    (Before `bring_to_back` removed by identity, it dissolved `h` in the SDK's lists, the
    SDK's search missed `x`, and the fade of `h` was refused.)"""
    x, y, p, u = Square(), Circle(), Triangle(), Star()
    h = VGroup(x, y)
    s = TL.Scene(fps=30)
    s.add(h)
    s.bring_to_back(VGroup(y))
    s.replace(x, p)
    names = {id(x): "x", id(y): "y", id(p): "p", id(u): "u", id(h): "h"}
    assert [names.get(id(m)) for m in h.submobjects] == R3["p1_3"]["before"] == R3["p1_3"]["h"]
    assert [id(m) for m in s._handles] == [id(m) for m in s._manim.mobjects]
    s.timeline = Sequential(ReplacementTransform(p, u), ReplacementTransform(u, p), FadeOut(h))
    s.to_wire()


def test_bring_to_back_of_a_group_off_the_lists_takes_none_of_its_members_off():
    """Manim's `bring_to_back` is its `remove` (by identity) then a prepend: with `r, p, q`
    listed, `bring_to_back(VGroup(p))` lists `[h, r, p, q]` and paints `r, p, q`, `p` at its
    last entry (the pinned Manim's, run by hand under the recorders' rule). The SDK's list
    and its root's paint order are those."""
    r, p, q = Square(key="r"), Circle(key="p"), Triangle(key="q")
    s = TL.Scene(fps=30)
    s.add(r, p, q)
    h = VGroup(p)
    s.bring_to_back(h)
    assert [id(m) for m in s._handles] == [id(m) for m in s._manim.mobjects] == [id(h), id(r), id(p), id(q)]
    assert [c.key for c in s.core.root.children] == ["r", "p", "q"]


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
    assert _tree(err.structure, dict(t=t, r=r)) == ["t", "r"]


def _two_owners(written: str, fixed: bool = False):
    p, r, q, w, t, u, d = Square(), Circle(), Square(), Circle(), Triangle(), Star(), Dot()
    g, h = VGroup(p, r), VGroup(q, w)
    if written == "variadic":
        out = (FadeOut(VGroup(t, r), d, target_position=VGroup(u, w)) if fixed
               else FadeOut(g, d, target_position=h))
    else:
        out = (FadeOut(VGroup(t, r), target_position=VGroup(t, r)) if fixed
               else FadeOut(g, target_position=g))
    _two_owners.handles = dict(p=p, r=r, q=q, w=w, t=t, u=u, d=d, g=g, h=h)
    return scene(g, h, d, timeline=Sequential(ReplacementTransform(p, t), ReplacementTransform(q, u), out))


@pytest.mark.parametrize("written, call, first", [
    ("variadic", "FadeOut(g, d, target_position=h)", "FadeOut(VGroup(t, r), d, target_position=h)"),
    ("repeated", "FadeOut(g, target_position=g)", "FadeOut(VGroup(t, r), target_position=VGroup(t, r))"),
])
def test_p2_7_the_structure_stands_for_the_owner_wherever_the_call_names_it(written, call, first, pld_ir):
    """Satisfied by hand, Manim's members stand in place of the owner wherever the call
    names it (a repeated owner, both places); another owner the call names is refused in
    its turn."""
    assert MANIM["held"]["r3_g"] == ["t", "g[1]"] and MANIM["held"]["r3_h"] == ["u", "h[1]"]
    err = refused(_two_owners(written))
    assert _by_hand(call, err, _two_owners.handles) == first
    _package(pld_ir, _two_owners(written, fixed=True))


def test_p2_8_an_unnamed_target_is_carried_as_the_replacements_member():
    """`h`'s new member is a `Star()` the author gave no name: once `g` is satisfied by
    hand, the refusal of `h` carries the replacement that wrote that star as data, and
    says nothing of an owner drawing itself."""
    def make(fix=None):
        p, r, q, w, t = Square(), Circle(), Square(), Circle(), Triangle()
        g, h = VGroup(p, r), VGroup(q, w)
        rq = ReplacementTransform(q, Star())
        return scene(g, h, timeline=Sequential(ReplacementTransform(p, t), rq,
                                               _ev(fix) if fix else FadeOut(g, target_position=h))), \
            dict(p=p, r=r, q=q, w=w, t=t, g=g, h=h), rq

    s, ns, _ = make()
    err = refused(s)
    assert err.owner is ns["g"]
    s, ns, rq = make(_by_hand("FadeOut(g, target_position=h)", err, ns))
    err = refused(s)
    msg = str(err)
    assert err.owner is ns["h"] and "draws itself" not in msg
    assert [e.item for _, run, _ in err.structure for e in run] == [rq], msg


def _crossed(ordered: bool, unpin: bool = False):
    """The shared case, its first branch anchored to the second's start."""
    s, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s, b), VGroup(b, c)
    out, back = Sequential(Hold(), FadeOut(c)), Sequential(Hold(), FadeIn(m))
    if not unpin:
        out.at(back.start)
    both = Sequential(out, back) if ordered else Parallel(out, back)
    return scene(m, E, timeline=Sequential(both, ReplacementTransform(s, t))), (out, back)


def test_p2_9_an_anchor_that_crosses_the_branches_is_not_named_by_the_order_refusal(pld_ir, windows_route):
    """The first branch is anchored to the second's start: the refusal states the property
    for the two fades and names no anchor; satisfied by hand (in order, the anchor taken
    off), it builds a package."""
    from palladion.timeline.scenelist import OrderRefused

    s, (out, back) = _crossed(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    _order_facts(e.value, *(i for x in (out, back) for i in x.items if not isinstance(i, Hold)))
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


def test_a3_an_anchor_from_outside_into_a_parallel_turns_its_windows_off(windows_route):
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


def test_a4_a_succession_in_a_parallel_turns_its_windows_off(windows_route):
    """The group's rate function moves its member's set-up from 3 s (its linear clock) to
    about 1.4 s, before the other branch's fade at 2 s: the model keeps Manim's clock
    (`ported.json`'s `a4_shape`, one play of Manim's), but where the solve places the two
    branches is not fixed before it, so a `Succession` turns the windows off and the pair
    is refused."""
    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    s = scene(m, E, timeline=Sequential(Parallel(Sequential(Wait(1), FadeOut(c)),
                                                 Succession(Wait(3), FadeIn(m), rate_func=R.rush_from)),
                                        ReplacementTransform(s_, t)))
    with pytest.raises(SL.OrderRefused):
        s.to_wire()


# Scenes an alignment under a Parallel stops (`scenelist._guard`: a play with a `Par` above it records at
# family level): the price C3 rules on, not a named limit. Each built at 1e3c4e22 and matched the pinned
# Manim's lists there (gen0183 up to Manim's raise, where the model raises too).
PARALLEL_PRICE = {"gen0183", "gen0286", "gen0478"}
_UNDER_PARALLEL = pytest.mark.xfail(strict=True, raises=O.ModelStopped, reason=(
    "padding guard: an alignment under a Parallel records at family level (PARALLEL_PRICE)"))


@pytest.mark.parametrize("name", [pytest.param("gen0183", marks=_UNDER_PARALLEL), "own0311", "gen0362"])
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


def test_a_raise_in_every_order_with_writes_before_it_that_depend_on_the_order_is_refused(tmp_path, monkeypatch, windows_route):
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


def test_a5_a_parallels_pinned_leaves_are_unordered_and_the_property_builds(pld_ir, windows_route):
    """Both leaves pinned at 2 s: nothing proves which begins or ends first, so the pair is
    refused with the property that one ends before the other begins; satisfied by hand
    (in order, both pins taken off), it builds a package."""
    from palladion.timeline.scenelist import OrderRefused

    def make(ordered, unpin=False):
        s_, b, c, t = Square(), Circle(), Dot(), Triangle()
        E, m = VGroup(s_, b), VGroup(b, c)
        out, back = (FadeOut(c), FadeIn(m)) if unpin else (FadeOut(c).at(2), FadeIn(m).at(2))
        both = Sequential(out, back) if ordered else Parallel(out, back)
        return scene(m, E, timeline=Sequential(both, ReplacementTransform(s_, t))), (out, back)

    s, (out, back) = make(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    _order_facts(e.value, out, back)
    _no_source(str(e.value), "out", "back")
    assert pld_ir.build(make(True)[0]).returncode != 0  # both pins kept: the solve cannot meet them
    _package(pld_ir, make(True, unpin=True)[0])


def test_an_order_refusal_of_a_use_pinned_to_the_replacements_start_states_the_property(pld_ir, windows_route):
    """`FadeOut(g).at(rt.start)` beside `ReplacementTransform(p, t)`: the two edit the
    lists in an order the solve decides. The property names the pair by class and line and
    says nothing of the anchor or of a Sequential; satisfied by hand (the replacement
    ends before the fade begins, the anchor taken off, and the fade then naming Manim's
    members of `g`), it builds a package."""
    from palladion.timeline.scenelist import OrderRefused

    def make(fix: bool):
        p, r, t = Square(), Circle(), Triangle()
        g = VGroup(p, r)
        rt = ReplacementTransform(p, t)
        out = FadeOut(VGroup(t, r)) if fix else FadeOut(g)
        return scene(g, timeline=Sequential(rt, out) if fix else Parallel(rt, out.at(rt.start))), (rt, out)

    s, (rt, out) = make(False)
    with pytest.raises(OrderRefused) as e:
        s.to_wire()
    _order_facts(e.value, rt, out)
    _no_source(str(e.value), "rt.start", "out", "rt", *_texts("FadeOut(g)"))
    _package(pld_ir, make(True)[0])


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
    `add` is frame 0's here), or after a play where the record reads the lists right after
    (an `add` or `remove` step then a `lists` step: `Scene.add` or `Scene.remove` between
    plays, which the SDK writes as an `Add` of no length standing alone or as V5's
    `Remove`, `Script`), and no `Transform` (refused here) or replacement with its flag set
    off."""
    steps = case["steps"]
    first = next((i for i, (s, _) in enumerate(steps) if s == "play"), len(steps))
    for i in range(first, len(steps)):
        step = steps[i][0]
        if step in ("add", "remove") and i + 1 < len(steps) and steps[i + 1][0] == "lists" or \
                step == "lists" and steps[i - 1][0] in ("add", "remove") or step == "play":
            continue
        return False

    def ok(a):
        return a["a"] != "Transform" and a.get("replace") is not False and all(ok(x) for x in a.get("anims", ()))

    return all(ok(a) for s, arg in steps[first:] if s == "play" for a in arg)


class Script:
    """A recorded timeline as an SDK scene script, each item on a line of its own (so a
    refusal's line names one item), with the refusals' remedies applied."""

    def __init__(self, case, fps: int = 30):
        self.case, self.fps = case, fps
        self.fixed: dict[str, str] = {}  # item label -> its call, as a remedy words it
        self.after: set[str] = set()  # items a remedy plays after their play's replacements
        self.ordered: set[str] = set()  # items whose play a remedy orders with a Sequential
        self.leading: set[str] = set()  # items a remedy plays first in their play's Sequential
        self.unforeground: list[str] = []  # entries a remedy takes out of the foreground before the timeline

    def source(self) -> tuple[str, dict]:
        c, lines, at_line = self.case, [], {}
        lines += ["from palladion import *", "import palladion.timeline as TL"]
        if _PORTED_KINDS & _kinds(c):  # the guard table's kinds (`ported.json`), from their modules
            lines += ["import palladion.rate as R", "from palladion.animation import ChangeSpeed, "
                      "ShowSubmobjectsOneByOne, Unwrite, Write",
                      "from palladion.morph import ClockwiseTransform, CounterclockwiseTransform"]
        if any(st == "remove" and k > next((i for i, (x, _) in enumerate(c["steps"]) if x == "play"), k)
               for k, (st, _) in enumerate(c["steps"])):  # V5's, or the tests' stand-in (`remove_standin`)
            lines.append("from palladion.animation.remove import Remove")
        lines.append(f"s = TL.Scene(fps={self.fps})")
        for n, cls in c["leaves"].items():
            lines.append(f"{n} = {cls}()")
        for n, cls, members in c.get("parents", ()):
            lines += [f"{n} = {cls}()"] + ([f"{n}.add({', '.join(members)})"] if members else [])
        for n, members in c["groups"]:
            lines.append(f"{n} = VGroup({', '.join(members)})")
        plays = []
        opened = next((i for i, (s, _) in enumerate(c["steps"]) if s == "play"), len(c["steps"]))
        for k, (step, arg) in enumerate(c["steps"]):
            if step == "lists":  # the record's read of the lists after `Scene.add` or `Scene.remove` between plays
                continue
            if step in ("add", "remove") and k > opened:  # between plays: an `Add` of no length, V5's `Remove`
                lines.append(f"i_{step}{k} = {step.capitalize()}({', '.join(arg)})")
                at_line[len(lines)] = f"{step}{k}"
                plays.append(f"i_{step}{k}")
            elif step == "add":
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
        timing = "".join(f", {k}={a[k]}" for k in ("run_time", "lag_ratio") if k in a)
        timing += f", rate_func=R.{a['rate_func']}" if "rate_func" in a else ""
        if kind in ("AnimationGroup", "LaggedStart", "Succession"):
            members = [self._item(x, lines, at_line) for x in a["anims"]]
            call = f"{kind}({', '.join(members)}{timing})"
        elif kind == "ChangeSpeed":
            [held] = [self._item(x, lines, at_line) for x in a["anims"]]
            call = f"ChangeSpeed({held}, {{{', '.join(f'{float(k)}: {v}' for k, v in a['speedinfo'].items())}}})"
        elif kind == "Wait":
            call = f"Wait({a.get('run_time', 1)})"
        elif kind in ("FadeIn", "FadeOut", "Indicate", "ShowSubmobjectsOneByOne", "Add"):
            ms = a["m"] if isinstance(a["m"], list) else [a["m"]]
            call = f"{kind}({', '.join(ms)}{timing})"
        elif kind == "animate":  # its timing given to `.animate(...)`, then its methods (vectors as lists)
            chain = "".join(f".{m}({', '.join(repr(x) for x in args)})" for m, args in a["methods"])
            call = f"{a['m']}.animate{f'({timing[2:]})' if timing else ''}{chain}"
        elif kind in ("Write", "Unwrite"):
            call = f"{kind}({a['m']}{''.join(f', {k}={a[k]}' for k in ('reverse', 'remover') if k in a)}{timing})"
        elif kind in SUBJECT_KINDS:  # `generate.SUBJECT_KINDS`: one subject, then Manim's other arguments
            args = a.get("args", [])
            if kind == "ApplyMatrix":
                call = f"ApplyMatrix({args[0]!r}, {a['m']}{timing})"
            elif kind == "MoveAlongPath":
                call = f"MoveAlongPath({a['m']}, Line({args[0]!r}, {args[1]!r}){timing})"
            else:
                call = f"{kind}({a['m']}{''.join(f', {x!r}' for x in args)}{timing})"
        else:
            options = "".join(f", {k}=True" for k in ("transform_mismatches", "fade_transform_mismatches") if a.get(k))
            if "key_map" in a:  # by handle, which names its part's key
                options += f", key_map={{{', '.join(f'{x}: {y}' for x, y in a['key_map'].items())}}}"
            call = f"{kind}({a['m']}, {a['t']}{options}{timing})"
        lines.append(f"i_{label} = {self.fixed.get(label, call)}")
        at_line[len(lines)] = label
        return f"i_{label}"


# the rows record's kinds of one subject (`scenelist_gen/generate.py`'s `SUBJECT_KINDS`)
SUBJECT_KINDS = ("Create", "Uncreate", "DrawBorderThenFill", "ShowPassingFlash", "GrowFromCenter", "GrowArrow",
                 "GrowFromEdge", "GrowFromPoint", "Rotate", "Wiggle", "MoveAlongPath", "ApplyMatrix")

# what a script imports beyond `palladion`'s names: the guard table's kinds, a rate function
_PORTED_KINDS = {"ChangeSpeed", "ShowSubmobjectsOneByOne", "Write", "Unwrite", "ClockwiseTransform",
                 "CounterclockwiseTransform", "rate_func"}


def _kinds(case) -> set:
    out: set = set()

    def walk(a):
        out.add(a["a"])
        out.update(k for k in ("rate_func", "lag_ratio", "key_map", "transform_mismatches",
                               "fade_transform_mismatches") if k in a)
        for x in a.get("anims", ()):
            walk(x)

    for st, arg in case["steps"]:
        if st == "play":
            for a in arg:
                walk(a)
    return out


def _sdk_length(a) -> float:
    """An animation's length here, as the record's Manim gives it (a leaf 1 s unless its
    `run_time` is set)."""
    kind = a["a"]
    if kind == "ChangeSpeed":
        from palladion.animation.speedmodifier import _segments

        return _segments({float(k): v for k, v in a["speedinfo"].items()})[1] * _sdk_length(a["anims"][0])
    if kind not in ("AnimationGroup", "LaggedStart", "Succession"):
        return float(a.get("run_time", 0.0 if kind == "Add" else 1.0))
    lag = a.get("lag_ratio", {"AnimationGroup": 0.0, "LaggedStart": 0.05, "Succession": 1.0}[kind])
    end, start = 0.0, 0.0
    for x in a["anims"]:
        n = _sdk_length(x)
        end = max(end, start + n)
        start += n * lag
    return float(a.get("run_time", end))


def _ends_as_given(case) -> bool:
    """Every play whose leaves end apart lists them in the order both Manim (at the play's
    end, in the order given) and the model (each at its own end) clean them up: by length,
    after a reversed `Write` that stays (which cleans up nothing); and Manim raises nowhere."""
    def ordered(arg) -> bool:
        rest = [a for a in arg if not (a["a"] == "Write" and a.get("reverse") and a.get("remover") is False)]
        return [_sdk_length(a) for a in rest] == sorted(_sdk_length(a) for a in rest)

    return all(ordered(arg) for s, arg in case["steps"] if s == "play") and not any("raises" in a for a in case["after"])


def _ended_apart(case) -> bool:
    return any(len({_sdk_length(a) for a in arg}) > 1 for s, arg in case["steps"] if s == "play")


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


def _top(case, label: str) -> str:
    """The label of the play's own item that holds item `label` (itself, or a group)."""
    def holds(a):
        return a["label"] == label or any(holds(x) for x in a.get("anims", ()))

    return next(a["label"] for st, arg in case["steps"] if st == "play" for a in arg if holds(a))


def _items_in(ns: dict) -> dict:
    """The script's items, those inside its groups included, keyed by name or path."""
    out, stack = {}, [(k, v) for k, v in ns.items() if not k.startswith("_")]
    stack.append(("s.timeline", getattr(ns.get("s"), "timeline", None)))
    while stack:
        k, v = stack.pop()
        if isinstance(v, (list, tuple)):
            stack.extend((f"{k}[{i}]", x) for i, x in enumerate(v))
            continue
        if not isinstance(v, TL.Item) or any(v is x for x in out.values()):
            continue
        out[k] = v
        for attr in ("items", "animations"):
            got = getattr(v, attr, None)
            if isinstance(got, (list, tuple)):  # a group's members (`items` is a method on some)
                stack.extend((f"{k}.{attr}[{i}]", x) for i, x in enumerate(got))
    return out


def _remedied(script: Script, path: Path, name: str) -> tuple[dict, list, Exception | None]:
    """Builds the script, satisfying each refusal's property by hand until it builds (an
    order: the play's items in a Sequential, the one the property has first leading; the
    foreground entries out; Manim's structure named in the call): the script's names, the
    refusals met, and another refusal a remedied scene met (a limit of the SDK elsewhere
    that the picture Manim draws reaches, or a step the model does not port), else None."""
    import linecache

    met, worded = [], set()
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
        except SL.OrderRefused as e:  # the model's order refusal: one of the pair ends before the other begins
            _no_source(str(e), *(k for k, v in ns.items() if not isinstance(v, type) and hasattr(v, "_submobjects")))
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
        # a remedy applied as its concrete text words it ends this item's refusal
        assert label not in worded or label in script.after, f"{name}: refused again after its remedy as worded: {err}"
        _no_source(str(err), *(k for k, v in ns.items() if not isinstance(v, type) and hasattr(v, "_submobjects")))
        if isinstance(err, O.ModelStopped) and err.kind == "unported":
            return ns, met, err  # a step the model does not port (a named limit: `BLOCKED`)
        if isinstance(err, O.ModelStopped):
            assert err.kind in ("neighbour", "foreground"), f"{name}: {err}"
            if err.kind == "foreground":  # every entry the property names, taken out
                named = {id(v): k for k, v in ns.items() if not k.startswith("_")}
                for x in err.entries:
                    entry = named[id(x)]
                    assert O._desc(x) in str(err) and entry not in script.unforeground, f"{name}: {err}"
                    script.unforeground.append(entry)
            else:  # the taker begins after the transform ends: the transform's item first
                top = _top(script.case, label)
                assert top not in script.leading, f"{name}: refused twice: {err}"
                script.ordered.add(label)
                script.leading.add(top)
            met.append((label, err, ns))
            continue
        if err.kind == "unordered":  # the use ends before the replacement begins: the use first
            top = _top(script.case, label)
            assert top not in script.leading, f"{name}: refused twice: {err}"
            script.ordered.add(label)
            script.leading.add(top)
            met.append((label, err, ns))
            continue
        if err.kind == "in_play":  # it begins after the replacement ends: after its play
            script.after.add(_top(script.case, label))
            met.append((label, err, ns))
            continue
        assert err.kind == "ordered", f"{name}: no property satisfied by hand here: {err}"
        call = text.splitlines()[err.site[1] - 1].split(" = ", 1)[1]
        fix = str(err).split(O.REMEDY, 1)[1]
        if all(_CONCRETE.match(c + ".") for c in fix[:-1].split("; ")):  # the printed remedy, built as worded
            names = {k: v for k, v in ns.items()
                     if not k.startswith("_") and not isinstance(v, type) and hasattr(v, "_submobjects")}
            fixed = _worded_call(err, call, _items_in(ns), names)
            worded.add(label)
        else:  # the rule: its property by hand
            fixed = _by_hand(call, err, ns)
        # an item refused again after an earlier item's remedy changed what Manim's owner holds by its start
        assert script.fixed.get(label) != fixed or label in script.after, f"{name}: refused twice: {err}"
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


def _compiled_as_in_manim(case, tmp_path, fps: int = 30) -> int:
    """`case` written as an SDK script, its timings included, and its timeline played by
    the compile's model, guards on, one play at a time from the scene's own lists: the
    lists and every recorded group's members after each play are the record's (Manim's;
    a case's `copies`, the faded copies Manim's alignment pads a member list with, which
    the model never adds, left out). Returns the number of plays."""
    plays = 0
    for want, seen in zip(case["after"], _compiled_states(case, tmp_path, fps), strict=True):
        plays += 1
        if case.get("copies"):
            want = {**want, "members": {g: [x for x in m if x != "?"] for g, m in want["members"].items()}}
        want = {k: v for k, v in want.items() if k != "made"}  # TransformMatchingShapes' groups: the replay's
        assert seen == want, (case["name"], plays, seen, want)
    return plays


def _compiled_states(case, tmp_path, fps: int = 30):
    """`case` written as an SDK script and its timeline played by the compile's model,
    guards on, one play at a time from the scene's own lists: yields the lists and the
    members of every group the record holds after each play (a play the model stops or
    raises in raises from here)."""
    path = tmp_path / f"{case['name']}.py"
    path.write_text(Script(case, fps).source()[0])
    ns = runpy.run_path(str(path))
    s = ns["s"]
    authored = [*case["leaves"], *(n for n, _, _ in case.get("parents", ())), *dict(case["groups"])]
    names = {id(ns[k]): k for k in authored}
    objs = {k: ns[k] for k in authored}
    label = {id(v): k[2:] for k, v in ns.items() if k.startswith("i_")}

    def label_of(item) -> str:  # a stand-in or a copy (a ChangeSpeed's) by the item it copies
        while id(item) not in label and getattr(item, "_copy_of", None) is not None:
            item = item._copy_of
        return label[id(item)]

    root = SL.from_timeline(s.timeline, s.core.frame, scene_adds=True)  # as the model's verdicts play it
    steps = root.children if isinstance(root, SL.Seq) else [root]
    assert all(isinstance(p, (SL.Play, SL.Par)) for p in steps), case["name"]

    def plays(node):  # a Parallel whose leaves end apart: the model's overlapping plays
        return [node] if isinstance(node, SL.Play) else [p for c in node.children for p in plays(c)]

    recorded = [n for n, _, _ in case.get("parents", ())] + [g for g, _ in case["groups"]]
    spec: dict = {}

    def walk(a):
        spec[a["label"]] = a
        for x in a.get("anims", ()):
            walk(x)

    for st, arg in case["steps"]:
        for a in arg if st == "play" else ():
            walk(a)
    for play in (p for step in steps for p in plays(step)):
        for anim in SL._all_animations(play.animations):
            if anim.item is None:  # TransformMatchingShapes' members, whose groups no case records
                continue
            at, kind = label_of(anim.item), type(anim).__name__
            made = getattr(anim, "group", None) if kind in ("AnimationGroup", "LaggedStart", "Succession") else \
                anim.mobject if kind in ("FadeTransform", "FadeTransformPieces", "Wait", "ShowSubmobjectsOneByOne") or (
                    isinstance(spec.get(at, {}).get("m"), list)) else None  # a fade of several: the SDK's group of them
            if made is not None:
                names[id(made)], objs[at] = at, made
                if kind != "Wait":
                    recorded.append(at)
            if kind in ("FadeTransform", "FadeTransformPieces"):
                names[id(made.members[1])] = at + "'"
    manim = s._manim
    sl = SL.SceneList(list(manim.mobjects), list(manim.foreground), members=O._members_now)
    for play, want in zip(steps, case["after"], strict=True):
        got = SL.run(sl, play, fps=float(s.frame_rate), guard=True)[-1]  # a Parallel's: after its last
        n = lambda xs: [names.get(id(x), repr(x)) for x in xs]  # noqa: E731
        out = {"mobjects": n(got.mobjects), "foreground": n(got.foreground_mobjects)}
        if "members" in want:  # not after `Scene.add` between plays (a `lists` step reads the lists alone)
            out["members"] = {g: n(got.members(objs[g])) for g in recorded if g in want["members"]}
        yield out


def test_a_lagged_group_of_unequal_members_leaves_manims_lists(tmp_path):
    """`lagged.json`: a `LaggedStart` with its lag ratio set and members of unequal length,
    one of which brings an owner on, then a replacement that writes into that owner. The
    model leaves the pinned Manim's lists after every play (Manim's edits are made at the
    group's set-up and clean-up, so lengths move none), unguarded in the replay and guards on
    in the compile (an `Indicate` beside an alignment of its family never changes a member
    list: `scenelist._never_edits`)."""
    from palladion.timeline.tests.test_scenelist import Replay

    plays = sum(Replay(case).run() for case in LAGGED["cases"])
    compiled = collections.Counter(_stops_or_matches(case, _compiled_states(case, tmp_path)) for case in LAGGED["cases"])
    wrote = sum(case["after"][-1]["members"]["g"] != ["p", "r"] for case in LAGGED["cases"])
    assert len(LAGGED["cases"]) >= 100 and plays >= 300 and wrote == len(LAGGED["cases"]), (plays, wrote)
    assert set(compiled) == {"matched"}, compiled  # an Indicate beside an alignment of its family counts for none


def test_a_transform_whose_padding_reaches_only_copies_leaves_manims_lists(tmp_path):
    """`padding.json`: transforms between groups of unequal member counts where, at every
    depth of Manim's alignment that pads, the shorter list is a copy's (a Transform's or
    ReplacementTransform's longer source, a TransformFromCopy's longer target), flat and
    one level down, and hand row 14's equation shape; then a replacement into the
    transform's held side and a fade of its owner. Guard (e) spares every one, and the
    model, guards on, leaves the pinned Manim's lists after every play: in the replay of
    the record, and through the compile where the SDK writes the transform (not a
    `Transform`)."""
    from palladion.timeline.tests.test_scenelist import Replay

    kinds = set()
    plays = compiled = 0
    for case in PADDING["cases"]:
        plays += Replay(case).run(guard=True)
        kind = case["steps"][1][1][0]["a"]
        kinds.add((kind, "hl" in dict(case["groups"])))
        if _writable(case):
            compiled += _compiled_as_in_manim(case, tmp_path)
    assert {(k, nested) for k in ("Transform", "ReplacementTransform", "TransformFromCopy")
            for nested in (False, True)} <= kinds
    assert "pad_equation" in {c["name"] for c in PADDING["cases"]} and plays >= 250 and compiled >= 150, \
        (plays, compiled)


def _guarded(s) -> O.ModelStopped:
    """The refusal of a step the model does not port: facts alone."""
    e = _stopped(s)
    assert e.kind == "unported", str(e)
    _facts_only(e)
    assert str(e).endswith("So the model stops there, and whether Manim's replace writes into a group this scene "
                           "names after it is not known."), str(e)
    return e


# -- the guard table: the kinds the model ports, proved against the pinned Manim -------------
def _one_by_one():
    p, q, t = Square(), Circle(), Triangle()
    g = VGroup(p, q)
    return scene(g, timeline=Sequential(ShowSubmobjectsOneByOne(g), ReplacementTransform(p, t)))


def _rate():
    p, c, d, t = Square(), Circle(), Dot(), Triangle()
    g, h = VGroup(p, c), VGroup(p, d)
    eased = Succession(Wait(1), FadeIn(g), rate_func=R.rush_into)
    return scene(timeline=Sequential(Parallel(eased, Succession(Wait(1.2), FadeIn(h, run_time=.8))),
                                     ReplacementTransform(p, t)))


def _change_speed():
    p, q, t = Square(), Circle(), Triangle()
    g = VGroup(p, q)
    return scene(g, timeline=Sequential(AnimationGroup(ChangeSpeed(FadeIn(p), {0: 1})), ReplacementTransform(p, t)))


def _arc(cls):
    def make():
        p, q, t = Square(), Circle(), Triangle()
        g = VGroup(p, q)
        return scene(g, timeline=Sequential(cls(p, t), FadeOut(g)))
    return make


def _matching(option):
    def make():
        a, b, c, d, p, u = Square(), Circle(), Square(), Star(), Dot(), Star()
        src, tgt = VGroup(a, b), VGroup(c, d)
        kw = {"key_map": {b: d}} if option == "key_map" else {option: True}
        return scene(src, p, timeline=Sequential(TransformMatchingShapes(src, tgt, **kw), ReplacementTransform(p, u)))
    return make


def _succession_lag():
    a, b, t = VGroup(Dot(), Square()), Circle(), Triangle()
    succ = Succession(Wait(2), FadeIn(a, run_time=.5), FadeIn(b, run_time=1), lag_ratio=0)
    return scene(timeline=Sequential(succ, ReplacementTransform(a[0], t)))


PORTED_SHAPES = {"one_by_one": _one_by_one, "rate": _rate, "change_speed": _change_speed,
                 "clockwise": _arc(ClockwiseTransform), "counterclockwise": _arc(CounterclockwiseTransform),
                 "transform_mismatches": _matching("transform_mismatches"),
                 "fade_transform_mismatches": _matching("fade_transform_mismatches"),
                 "key_map": _matching("key_map"), "succession_lag": _succession_lag}


@pytest.mark.parametrize("name", list(PORTED_SHAPES))
def test_the_reads_shapes_of_the_ported_kinds_run_the_model_to_the_end(name):
    """The read's shape for each kind the model now ports (`ported.json` holds each, or its
    nearest recorded neighbour, against the pinned Manim): the compile's model runs to the
    end, guards on."""
    assert Compiler(PORTED_SHAPES[name]()).owners.stopped is None


def test_the_ported_kinds_leave_manims_lists_in_the_replay_and_the_compile(tmp_path):
    """`ported.json` (`scenelist_gen/ported.py`): timelines of the kinds the model ports
    (`ShowSubmobjectsOneByOne`; `ChangeSpeed`, in and out of groups and around a
    `Succession`; `ClockwiseTransform` and `CounterclockwiseTransform`;
    `TransformMatchingShapes`' mismatch options and `key_map`; a group's clock under a rate
    function, a lag ratio and a run time of its own, a Succession's among them, nested;
    `AnimationGroup` and `LaggedStart` under a rate function, which move no list), the
    spared side of the two narrowings, and generated races in which owners sharing one
    object come on at times their groups' clocks set, so the owner a later replacement
    writes into is the clock's. The model, guards on and off, leaves the pinned Manim's
    lists and members after every play in the replay of each, and guards on in the
    compile of each the SDK writes as one play per Manim play (at Manim's 60 fps)."""
    from palladion.timeline.tests.test_scenelist import Replay

    plays = compiled = 0
    kinds: set = set()
    writes = {"g": 0, "h": 0, "k": 0}
    for case in PORTED["cases"]:
        plays += Replay(case).run(guard=True)
        Replay(case).run()
        if _writable(case) and _plays_as_in_manim(case) and case["name"] != "tms_key_map_unmapped":
            compiled += _compiled_as_in_manim(case, tmp_path, fps=60)  # (the SDK refuses a key_map entry naming no key)
            kinds |= _kinds(case)
        if case["name"].startswith("race"):
            for owner, members in case["after"][1]["members"].items():
                writes[owner] = writes.get(owner, 0) + ("t" in members)
    assert kinds >= {"ShowSubmobjectsOneByOne", "ChangeSpeed", "ClockwiseTransform", "CounterclockwiseTransform",
                     "Unwrite", "Write", "rate_func", "lag_ratio", "transform_mismatches", "fade_transform_mismatches",
                     "key_map", "AnimationGroup", "LaggedStart", "Succession"}, kinds
    assert min(writes[o] for o in "ghk") >= 20, writes  # each owner first on the list in some races
    assert len(PORTED["cases"]) >= 220 and plays >= 650 and compiled >= 500, (plays, compiled)


def test_the_table_rows_leave_manims_lists_in_the_replay_and_the_compile(tmp_path, remove_class):
    """`rows.json` (`scenelist_gen/rows.py`): `.animate` (Manim's `_MethodAnimation`), `Add`
    and the one-subject rows (`Create`, plain `Write`, `ShowPassingFlash`, the `Grow...`
    kinds, `Uncreate`, `DrawBorderThenFill`, `Rotate`, `Wiggle`, `MoveAlongPath`,
    `ApplyMatrix`: `rows.subject_cases`) where their list effects show: on an object not yet on the scene, a group's
    member listed or not, an object already on, several at once, beside another animation
    in one play, inside an `AnimationGroup`, a `LaggedStart` and a `Succession`, each
    followed by a replacement that reads where the play left its subject; and `Scene.add`
    between plays (an `add` step after a play, its lists recorded), which the SDK writes as
    an `Add` of no length standing alone and the model's verdicts play as `SL.SceneAdd`:
    of an absent object, one already on, a listed group's member, an owner, with a
    foreground, twice in a row; and `Scene.remove` between plays, which the SDK writes as
    V5's `Remove` (or the tests' stand-in, `remove_standin`) and the verdicts play as
    `SL.SceneRemove`: C3's acceptance cases (a group not listed holding a listed object,
    alone or a listed group's member: nothing comes off; a listed group's member: the group
    split), a listed object, an object not on the lists, a listed owner and one not listed,
    several, a foreground object and beside one. The model, guards on and off, leaves the
    pinned Manim's lists and members at every play's start and after every play (and the
    lists after each `Scene.add` and `Scene.remove`) in the replay of each, and guards on in
    the compile of each (the SDK writes every one as one play per Manim play, and one per
    `Scene.add` and `Scene.remove`)."""
    from palladion.timeline.tests.test_scenelist import Replay

    plays = compiled = adds = 0
    kinds: set = set()
    for case in ROWS["cases"]:
        plays += Replay(case).run(guard=True)
        Replay(case).run()
        assert _writable(case) and _plays_as_in_manim(case), case["name"]
        compiled += _compiled_as_in_manim(case, tmp_path)
        kinds |= _kinds(case)
        adds += sum(st == "lists" for st, _ in case["steps"])
    assert kinds >= {"animate", "Add", "AnimationGroup", "LaggedStart", "Succession", "FadeOut",
                     "ReplacementTransform", "Write", *SUBJECT_KINDS}, kinds
    assert sum(st == "remove" for c in ROWS["cases"] for st, _ in c["steps"]) >= 11
    assert len(ROWS["cases"]) >= 45 and adds >= 18 and compiled == plays + adds >= 137 + 18, (plays, adds, compiled)


@pytest.mark.parametrize("name", [c["name"] for c in ROWS["removed"]])
def test_scene_remove_before_the_timeline_leaves_manims_list_and_draws_it(name, tmp_path):
    """`rows.json`'s `removed`: `Scene.remove` before the timeline, which Manim's
    `restructure_mobjects` makes by identity (`extract_families=False`): a group not on
    the lists takes nothing off, a listed group holding what is removed is split (an
    object with points of its own holding members too, as the SDK's `Square` with members
    added is). The scene's drawn list (`Scene._handles`) and Manim's (`_manim.mobjects`)
    are the record's."""
    from palladion.timeline.tests.test_scenelist import Replay

    case = next(c for c in ROWS["removed"] if c["name"] == name)
    Replay(case).run()
    path = tmp_path / f"{name}.py"
    path.write_text(Script(case).source()[0])
    ns = runpy.run_path(str(path))
    s = ns["s"]
    named = {id(ns[k]): k for k in [*case["leaves"], *(n for n, _, _ in case.get("parents", ())), *dict(case["groups"])]}
    want = case["after"][0]["mobjects"]
    assert [named.get(id(h), repr(h)) for h in s._manim.mobjects] == want
    assert [named.get(id(h), repr(h)) for h in s._handles] == want


def test_scene_remove_of_an_owners_member_keeps_the_owner_drawn_whole():
    """The named difference: an SDK owner (its node draws its members) whose member is
    removed before the timeline stays in the drawn list, the member pruned out of its
    tree, where Manim's list dissolves it into its other members (`removed_owner_member`'s
    record: `[r]`)."""
    from palladion.mobject.embed import InWorld

    p, r = Square(), Circle()
    o = InWorld(p, r, key="o")
    s = TL.Scene(fps=30)
    s.add(o)
    s.remove(p)
    assert s._handles == [o] and list(o.submobjects) == [r]
    assert s._manim.mobjects == [r]


def _from_record(case, tmp_path, fps: int = 60):
    path = tmp_path / f"{case['name']}.py"
    path.write_text(Script(case, fps).source()[0])
    return runpy.run_path(str(path))


def _record(name: str) -> dict:
    return next(c for c in [*PORTED["cases"], *PORTED["stopped"]] if c["name"] == name)


def _strip(members: list) -> list:
    return [x for x in members if x != "?"]


def _copy_edited(case) -> bool:
    """Whether Manim, in some play of `case`, edits a member list that holds a copy (or
    held one at the play's start) or puts a copy on a scene list (`_stops_or_matches`)."""
    before = {n: list(m) for n, _, m in case.get("parents", ())} | {n: list(m) for n, m in case["groups"]}
    for want in case["after"]:
        if "raises" in want:
            return False
        if "?" in want["mobjects"] + want["foreground"] or any(
                g in before and ("?" in m or "?" in before[g]) and _strip(m) != _strip(before[g])
                for g, m in want["members"].items()):
            return True
        before.update(want["members"])
    return False


def _stops_or_matches(case, states, refused: bool = False, lists: bool = True, counts: dict | None = None) -> str:
    """The guards' property on one case (`guarded.json`): with the guards on, at every play
    the model has stopped (`Unported`), or its lists and members are the record's, a member
    list's faded copies (Manim's "?") left out; and a play in which Manim edits a member
    list that holds a copy (or held one at the play's start), or puts a copy on a scene
    list, is one the model stopped at or before. Where Manim raises, the model raises or
    stops. Returns "matched", "stopped" or "raised"; with `refused`, "refused" where the
    model refuses (`Unmodelled`) at a step it does not port without what the compile does
    not know (a `TransformMatchingShapes`' keys). Without `lists`, only that the model stops
    at or before every play in which Manim edits a member list holding a copy or puts one
    on a scene list (a Parallel whose leaves end apart: its lists are the model's
    overlapping plays', each set up and cleaned up apart, which Manim's one play is not).
    The members of TransformMatchingShapes' groups the record holds (its `made`, copies
    stripped as from `members`) are compared where the states carry them (the replay's,
    `Replay.states`); `counts["made"]`, when given, counts the plays where they were."""
    authored = {n: list(m) for n, _, m in case.get("parents", ())} | {n: list(m) for n, m in case["groups"]}
    before = dict(authored)
    states = iter(states)
    for i, want in enumerate(case["after"]):
        try:
            got = next(states)
        except SL.Unmodelled as e:  # the run's stop carries the guard's `Unported`
            if not isinstance(e, SL.Unported) and getattr(e, "unported", None) is None:
                if refused:
                    return "refused"
                raise
            return "stopped"
        except SL.ManimRaises:
            assert "raises" in want, (case["name"], i)
            return "raised"
        except SL.OrderRefused:  # the model's refusal of an order it cannot establish
            if not refused:
                raise
            return "refused"
        assert "raises" not in want, (case["name"], i, "Manim raised here and the model did not")
        edited = [g for g, m in want["members"].items()
                  if g in before and ("?" in m or "?" in before[g]) and _strip(m) != _strip(before[g])]
        on_lists = "?" in want["mobjects"] + want["foreground"]
        assert not edited and not on_lists, (case["name"], i, "Manim edited a list holding a copy "
                                             "and the model did not stop", edited, want)
        stripped = {**want, "members": {g: _strip(m) for g, m in want["members"].items()}}
        if "made" in want:
            if "made" in got:
                stripped["made"] = {g: None if m is None else _strip(m) for g, m in want["made"].items()}
                if counts is not None:
                    counts["made"] = counts.get("made", 0) + 1
            else:  # the compile's states (`_compiled_states`) carry no TransformMatchingShapes groups: the replay's
                del stripped["made"]
        assert got == stripped or not lists, (case["name"], i, got, stripped)
        before.update(want["members"])
    return "matched"


def _met_shapes(case) -> tuple[bool, bool]:
    """Whether `case` (`guarded.json`) has an `Indicate`, `FadeIn` or `FadeOut` beside an
    alignment in its play whose operands' families meet either side's family, and whether a
    later play replaces a member of the partner's family of an alignment that another kind
    of its play meets (groups looked through)."""
    align = {"Transform", "ReplacementTransform", "TransformFromCopy", "FadeTransformPieces", "FadeTransform"}
    never = {"Indicate", "FadeIn", "FadeOut"}
    kids = {n: m for n, _, m in case.get("parents", ())} | {n: m for n, m in case["groups"]}

    def leaves(a):
        if a["a"] in ("AnimationGroup", "LaggedStart", "Succession", "ChangeSpeed"):
            for x in a["anims"]:
                yield from leaves(x)
        else:
            yield a

    def fam(x) -> set:
        return {x}.union(*(fam(m) for m in kids.get(x, ())))

    def ops(a) -> set:
        ms = a["m"] if isinstance(a.get("m"), list) else [a.get("m")]
        return set().union(*(fam(x) for x in [*ms, a.get("t")] if isinstance(x, str)))

    plays = [[x for a in arg for x in leaves(a)] for s, arg in case["steps"] if s == "play"]
    beside = later = False
    for k, anims in enumerate(plays):
        for a in (a for a in anims if a["a"] in align):
            met = [b for b in anims if b is not a and ops(b) & (fam(a["m"]) | fam(a["t"]))]
            beside |= any(b["a"] in never for b in met)
            if any(b["a"] not in never for b in met):
                partner = a["m"] if a["a"] == "TransformFromCopy" else a["t"]
                inner = fam(partner) - {partner}
                later |= any(b["a"] == "ReplacementTransform" and b["m"] in inner for p in plays[k + 1:] for b in p)
    return beside, later


def test_with_the_guards_on_the_model_stops_or_leaves_manims_lists(tmp_path):
    """`guarded.json` (`scenelist_gen/guarded.py`): the read's repros, by name, and
    generated timelines over subjects with points of their own and without, nesting of
    unequal depth on either side of each kind that aligns (`Transform`,
    `ReplacementTransform`, `TransformFromCopy`, `FadeTransformPieces`, `FadeTransform`),
    partners fresh and on the scene, members shared and not, a reversed `Write`,
    `ShowSubmobjectsOneByOne`, `TransformMatchingShapes`, and beside an alignment in its
    play a write or a split, a reversed `Write`, a second alignment, or a `Succession` that
    begins it late. With the guards on, the model stops or leaves
    the pinned Manim's lists, in the replay of each and the compile of each the SDK
    writes as one play per Manim play (`_stops_or_matches`)."""
    from palladion.timeline.tests.test_scenelist import Replay

    outcomes: dict = {}
    compiled = apart = 0
    par: dict = {}
    made: dict = {}  # plays where the replay's TransformMatchingShapes groups were compared with the record's
    for case in GUARDED["cases"]:
        got = _stops_or_matches(case, Replay(case).states(guard=True), counts=made)
        outcomes.setdefault(got, []).append(case["name"])
        if _writable(case) and (_plays_as_in_manim(case) or _ends_as_given(case)):
            # a Parallel whose leaves end apart: the model's overlapping plays, its copies checked after the last
            out = _stops_or_matches(case, _compiled_states(case, tmp_path, fps=60), refused=True,
                                    lists=not _ended_apart(case))
            matching = any(a["a"] == "TransformMatchingShapes" for s, arg in case["steps"] if s == "play" for a in arg)
            if _ended_apart(case):
                apart += _copy_edited(case)
                par[case["name"]] = out
            else:
                assert out == got or (out == "refused" and matching and got != "raised"), (case["name"], out, got)
            compiled += 1
    # the population holds the shapes the record's cut turns on: a kind that never changes a member list
    # beside an alignment in its play, meeting its families, and a later write into the partner's family
    # of an alignment met in its play
    assert made.get("made", 0) > 0, "no play compared a TransformMatchingShapes group with the record's `made`"
    shapes = [_met_shapes(case) for case in GUARDED["cases"]]
    assert sum(a for a, _ in shapes) >= 150 and sum(b for _, b in shapes) >= 60, \
        (sum(a for a, _ in shapes), sum(b for _, b in shapes))
    stopped = set(outcomes.get("stopped", ()))
    assert {"read_unwrite_replace", "read_unwrite_split", "read_nested_padding", "read_pieces_padding",
            "read_same_play_padding", "read2_unwrite_aligner", "read2_succession_aligner",
            "read2_matching_after_push", "read2_matching_after_push_alone", "read2_pieces_restore",
            "read2_fade_restore"} <= stopped, outcomes
    assert "read2_unwrite_raise" in outcomes.get("raised", ()), outcomes  # a replace that finds nothing raises
    # the third read's: an alignment in one of a Parallel's overlapping plays records at family level
    assert all(par[f"read3_par_{n}"] == "stopped" for n in ("unwrite_aligner", "fade_restore", "pieces_restore",
                                                            "late_succession")), par
    assert apart >= 90, apart  # Parallels whose leaves end apart, where Manim then edits a copy's list
    assert {"read_one_by_one_pointed", "read_one_by_one_bare"} <= set(outcomes.get("matched", ())), outcomes
    assert "align_again" in stopped, outcomes
    counts = {k: len(v) for k, v in outcomes.items()}
    assert len(GUARDED["cases"]) >= 550 and counts.get("matched", 0) >= 200 and counts.get("stopped", 0) >= 100 \
        and compiled >= 200, (counts, compiled)


def _first_stop(states) -> tuple:
    """The play the model stops at, and its `Unported`."""
    k = 0
    try:
        for _ in states:
            k += 1
    except SL.Unmodelled as e:
        return k, e if isinstance(e, SL.Unported) else e.unported
    raise AssertionError("the model did not stop")


def test_an_alignment_another_step_of_its_play_meets_records_its_held_sides_family(tmp_path):
    """The model does not order the begins inside a play: an alignment met in its play by
    another animation of either side's family (of a kind that can change a member list)
    records the family of the object it holds, with no pairing, and a
    `TransformMatchingShapes` stops where its source's family holds a recorded object. The
    second read's shapes, each recorded under the pinned Manim (`guarded.json`): a
    `Transform` beside a reversed `Write` of its family (Manim aligns the reversed lists and
    pads `B` at its front), a `Transform` in a `Succession` that begins after another
    alignment padded its partner, a matching after an alignment pushed a part of its source
    (Manim raises with a replacement beside it), and the clean-up of a `FadeTransformPieces`
    or a `FadeTransform` that restores its source after a replacement in the play took a
    member out (Manim pads it again). The stop's play and step, and the refusal's sentence
    for a step in the same play (no order word)."""
    from palladion.timeline.tests.test_scenelist import Replay

    named = {c["name"]: c for c in GUARDED["cases"]}
    assert named["read2_unwrite_aligner"]["after"][0]["members"]["B"] == ["?", "b1"]
    assert named["read2_pieces_restore"]["after"][0]["members"]["h"] == ["b", "?"]
    assert named["read2_matching_after_push"]["after"][1] == {"raises": "Could not find"}
    for name, at_play, how in (("read2_unwrite_aligner", 1, "write"), ("read2_succession_aligner", 1, "write"),
                               ("read2_matching_after_push", 1, "match"),
                               ("read2_matching_after_push_alone", 1, "match"),
                               ("read2_pieces_restore", 0, "write"), ("read2_fade_restore", 0, "write")):
        k, u = _first_stop(Replay(named[name]).states(guard=True))
        assert (k, u.kind, u.data["how"]) == (at_play, "padding", how), (name, k, u.kind, u.data)
    for name, kind in (("read2_pieces_restore", "FadeTransformPieces"), ("read2_fade_restore", "FadeTransform")):
        ns = _from_record(named[name], tmp_path)
        e = _guarded(ns["s"])
        assert e.item is ns["i_a2"], str(e)
        assert str(e).startswith(f"The {kind} at {at(ns['i_a2'])} plays from ") and \
            ", and Manim's alignment in that play can change the members of " in str(e) and \
            f"; the ReplacementTransform at {at(ns['i_a1'])} writes into the members of " in str(e), str(e)


def test_a_reversed_write_stops_the_model_where_a_replace_or_a_split_comes_between_its_begin_and_its_finish(
        tmp_path):
    """Guard (c), cut to its plain condition: Manim's `Write` played reversed (`Unwrite`'s
    default) inverts its subject's member lists at its begin and back at its finish, and
    any replace, or any step that takes an object apart, between the two stops the model
    (who shares what is not tested). Stopped: a replacement listed before the Unwrite in
    one play, whose clean-up comes between the two (Manim writes into `right`, where the
    model, unguarded, writes into `left`), and a member's set-up inside the interval that
    takes the Write's group apart. Spared, each reaching the interval or beside it: the
    same scene with the Unwrite listed first, the Unwrite alone, a reversed Write that
    stays, one not reversed, an Indicate inside the interval, and a set-up inside it that
    adds an object no group holds: each leaves Manim's lists (replayed and compiled)."""
    from palladion.timeline.tests.test_scenelist import Replay

    stop = _record("stop_unwrite")
    with pytest.raises(AssertionError):  # the model, unguarded, writes where Manim does not
        Replay(stop).run()
    ns = _from_record(stop, tmp_path)
    e = _guarded(ns["s"])
    assert e.guard == "unwrite" and e.item is ns["i_a2"], str(e)
    assert str(e).startswith(
        f"The Unwrite at {at(ns['i_a2'])} plays {made(ns['g'])}, and Manim reverses the member lists of its family "
        f"from its begin to its finish; between the two the ReplacementTransform at {at(ns['i_a1'])} calls Manim's "
        "replace, which the model of Manim's scene lists does not port while those lists are reversed. "), str(e)
    # the replace takes its target out of a list it visits before it finds the source, and the stop is there;
    # which list Manim's reversed search reaches is not the model's, so the refusal names none
    p, t, w, c = Dot(), Triangle(), Square(), Circle()
    left, right = VGroup(t, w), VGroup(p, c)
    g = VGroup(left, right)
    rt = ReplacementTransform(p, t)
    e = _guarded(scene(g, timeline=Parallel(rt, Unwrite(g, run_time=1))))
    assert e.guard == "unwrite" and f"between the two the ReplacementTransform at {at(rt)} calls Manim's replace, " \
        "which the model" in str(e) and made(left) not in str(e) and made(right) not in str(e), str(e)
    split = _record("stop_unwrite_beside_split")  # no replacement: the compile's model, run on its own
    assert split["after"][0]["mobjects"][:2] == ["c", "w"]  # Manim leaves the pieces reversed
    with pytest.raises(AssertionError):
        Replay(split).run()
    with pytest.raises(SL.Unmodelled) as stopped:
        list(_compiled_states(split, tmp_path, fps=60))
    ns = _from_record(split, tmp_path)
    e = O._unported(stopped.value.unported)
    assert e.guard == "unwrite" and e.item.site == ns["i_a1"].site, str(e)
    _facts_only(e)
    assert f"between the two the FadeIn at {at(ns['i_a4'])} takes {made(ns['g'])} apart, which the model of " \
        "Manim's scene lists does not port while those lists are reversed. " in str(e), str(e)
    first = _record("unwrite_first")
    assert [a["a"] for a in first["steps"][1][1]] == ["Unwrite", "ReplacementTransform"] and \
        {k: v for k, v in first.items() if k not in ("name", "steps", "after", "start")} == \
        {k: v for k, v in stop.items() if k not in ("name", "steps", "after", "start")}  # the nearest neighbour: the order alone
    for name in ("unwrite_first", "unwrite_alone", "unwrite_kept", "unwrite_unreversed", "unwrite_beside_quiet",
                 "unwrite_beside_add"):
        Replay(_record(name)).run(guard=True)
        _compiled_as_in_manim(_record(name), tmp_path, fps=60)


def _padded_scene(third: str):
    """A shorter source `h` (two members) replaced by `c` (three) inside `g`: Manim pads
    `h`'s own member list with a copy. Then `h` is faded in again, and a third play."""
    x0, x1, z, u = Square(), Dot(), Triangle(), Square()
    h, c = VGroup(x0, x1), VGroup(Circle(), Star(), Dot())
    g = VGroup(h, z)
    last = {"write": lambda: ReplacementTransform(x0, u), "split": lambda: FadeOut(x0),
            "fade": lambda: FadeOut(h), "indicate": lambda: Indicate(h)}[third]()
    rt = ReplacementTransform(h, c)
    return scene(g, timeline=Sequential(rt, FadeIn(h), last)), rt, last, dict(h=h, c=c, x0=x0)


def test_a_padded_member_list_stops_the_model_only_where_a_play_writes_into_it_or_takes_it_apart(tmp_path):
    """Guard (e), narrowed: Manim's `Transform.begin` pads the shorter member list of the
    pair it aligns with faded copies, and where that list is the scene's own (a shorter
    source, a TransformFromCopy's shorter target) the copies stay in it. Stopped: a play
    from the alignment's on that writes into that list (the read's TransformFromCopy then a replacement of its
    target's member; a replacement into the source faded in again) or takes it apart (a
    fade of one of its members, after which Manim's scene list holds the copy, which the
    model does not). Spared: the source faded in again and out, animated again, or
    transformed again with no write into it (replayed: the SDK refuses `Transform`), and the
    `padding.json` corpus: each leaves Manim's lists, its copies left out."""
    from palladion.timeline.tests.test_scenelist import Replay

    e = _guarded(_padded()[0])
    assert e.guard == "padding" and "; the ReplacementTransform at " in str(e), str(e)
    for third, how in (("write", "writes into the members of"), ("split", "takes")):
        s, rt, last, h = _padded_scene(third)
        e = _guarded(s)
        assert e.guard == "padding" and e.item is rt, str(e)
        assert str(e).startswith(f"The ReplacementTransform at {at(rt)} plays from {made(h['h'])} to {made(h['c'])}, "
                                 "and Manim's alignment in that play can change the members of "
                                 f"{made(h['h'])}'s family, which the model of Manim's scene lists does not port; the "
                                 f"{type(last).__name__} at {at(last)}, in another play, {how} {made(h['h'])}"), str(e)
    split = _record("stop_pad_split")
    assert "?" in split["after"][2]["mobjects"]  # Manim's list holds the copy the split put there
    with pytest.raises(AssertionError):
        Replay(split).run()
    for third in ("fade", "indicate"):
        assert Compiler(_padded_scene(third)[0]).owners.stopped is None
    for name in ("pad_added_back", "pad_animated_again", "pad_chain"):
        case = _record(name)
        assert any("?" in m for a in case["after"] for m in a["members"].values()), name  # Manim padded it
        Replay(case).run(guard=True)
        if _writable(case):
            _compiled_as_in_manim(case, tmp_path, fps=60)


def _padded():
    """The read's: the copy's target `g` (two members) aligned with a copy of three, then
    its last member replaced (`owners_manim.json`'s `guards`: Manim pads `g` to three, the
    copy in the middle, and the replacement writes the third slot)."""
    x, y, z, p, q, t = Dot(), Square(), Star(), Circle(), Triangle(), Dot()
    g = VGroup(p, q)
    tfc = TransformFromCopy(VGroup(x, y, z), g)
    return scene(timeline=Sequential(tfc, ReplacementTransform(q, t))), tfc, dict(g=g)


def _unwrite():
    p, t = Dot(), Triangle()
    left, right = VGroup(p, Square()), VGroup(p, Circle())
    g = VGroup(left, right)
    out = Unwrite(g, run_time=1)
    return scene(g, timeline=Parallel(ReplacementTransform(p, t), out)), out, dict(g=g, left=left, right=right, p=p,
                                                                                    t=t)


def _self_containing():
    p = Square()
    g = VGroup(p)
    t = VGroup(g)
    rt = ReplacementTransform(p, t)
    return scene(g, timeline=Sequential(rt)), rt, dict(g=g, t=t, p=p)


def _annotated():
    """The read's P1 #2: a square `s` holding a small dot `p`; in one play the dot replaced,
    then the square matched to a square holding a triangle (the replacement's alignment
    meets the matching, so the matching stops at its parts)."""
    s_, p, t_, u = Square(), Dot(), Square(), Star()
    s_.add(p)
    t_.add(Triangle())
    rt = ReplacementTransform(p, u)
    return scene(s_, timeline=Parallel(rt, TransformMatchingShapes(s_, t_))), rt, dict(s=s_, p=p)


GUARDS = {"unwrite": _unwrite, "self_containing": _self_containing, "padding": _padded,
          "padding_matched": _annotated}


@pytest.mark.parametrize("name", list(GUARDS))
def test_a_step_the_model_does_not_port_stops_it_with_the_facts(name):
    """Each guard the table keeps, on the read's shape for it: the scene is refused as one
    the model stops in, naming the item by its class and line, with the facts its
    detection records and no source expression."""
    s, item, handles = GUARDS[name]()
    e = _guarded(s)
    assert e.guard == ("padding" if name.startswith("padding") else name) and e.item is item, str(e)
    msg = str(e)
    assert msg.startswith(f"The {type(item).__name__} at {at(item)} "), msg
    _no_source(msg, *handles)
    if name == "padding":
        assert MANIM["guards"]["padded"] == {"g": ["p", "Circle", "q"], "after": ["p", "Circle", "t"]}
        g = made(handles["g"])
        assert f" to {g}, and Manim's alignment in that play can change the members of {g}'s family, which the " \
            "model of Manim's scene lists does not port; the ReplacementTransform at " in msg and \
            f", in another play, writes into the members of {g}. So the model stops" in msg, msg
    if name == "padding_matched":  # in the same play: no order word
        p = made(handles["p"])
        assert msg.startswith(f"The ReplacementTransform at {at(item)} plays from {p} to ") and \
            f", and Manim's alignment in that play can change the members of {p}'s family, which the model of " \
            "Manim's scene lists does not port; the TransformMatchingShapes at " in msg and \
            f" sorts the parts of {p}'s family into groups. So the model stops" in msg and "another play" not in msg, msg
    if name == "unwrite":
        assert msg.startswith(f"The Unwrite at {at(item)} plays {made(handles['g'])}, and Manim reverses the member "
                              "lists of its family from its begin to its finish; between the two the "
                              f"ReplacementTransform at ") and \
            " calls Manim's replace, which the model of Manim's scene lists does not port while those lists are " \
            "reversed." in msg and made(handles["left"]) not in msg, msg
    if name == "self_containing":  # Manim's family walk recurses without end (row 7 of the table)
        g, t, p = (made(handles[k]) for k in ("g", "t", "p"))
        assert msg.startswith(f"The ReplacementTransform at {at(item)} writes {t} in place of {p} in the members of "
                              f"{g}, and the family of {t} holds {g}: {g}'s family then holds itself, and Manim "
                              "raises at its next walk of that family (a RecursionError). So the model stops"), msg


def test_a_replacement_that_replaces_nothing_beside_a_matching_is_not_stopped():
    """The read's P1 #2 shape with the replacement's `replace_mobject_with_target_in_scene`
    off writes nothing, and is not stopped."""
    s, rt, _ = _annotated()
    rt.replace_mobject_with_target_in_scene = False
    assert Compiler(s).owners.stopped is None


@pytest.mark.parametrize("reverse", [True, False])
def test_the_reversal_guard_is_keyed_on_reverse(reverse):
    """Manim inverts the member lists of a `Write` played with `reverse` (`Unwrite`'s
    default): `Write(reverse=True)` of the shared-member shape is stopped, and
    `Unwrite(reverse=False)` of it is not."""
    from palladion.animation import Write

    p, t = Dot(), Triangle()
    left, right = VGroup(p, Square()), VGroup(p, Circle())
    g = VGroup(left, right)
    play = Write(g, reverse=True) if reverse else Unwrite(g, reverse=False)
    s = scene(g, timeline=Parallel(ReplacementTransform(p, t), play))
    if reverse:
        assert _guarded(s).guard == "unwrite"
    else:
        assert getattr(Compiler(s).owners.stopped, "unported", None) is None


@_MET_BESIDE_MATCHING
def test_p1_2_a_replacement_inside_a_group_the_matching_plays_builds_and_draws_manims_picture(pld_ir, tmp_path):
    """own0844: its replacement's source is in the matching's source family under groups
    with no points of their own. It builds, and what is on the scene at the end is the
    pinned Manim's (`owners_manim.json`'s `guards`)."""
    case = next(c for c in MANIM["cases"] if c["name"] == "own0844")
    path = tmp_path / "own0844.py"
    path.write_text(Script(case).source()[0])
    ns = runpy.run_path(str(path))
    for k in case["leaves"]:
        ns[k].node.key = k
    owners = Compiler(ns["s"]).owners
    assert owners.stopped is None
    ev, last = _evaluated(pld_ir, ns["s"])
    want = MANIM["guards"]["own0844"]
    assert {k: ev.visible(k, last) for k in want} == want


# A remedied generated scene that a named limit of the SDK elsewhere refuses, with that
# refusal's words: every other remedy builds as worded.
_MET = "and Manim's alignment in that play can change the members of"
BLOCKED: dict[str, str] = {
    # V5's morph of a star into a dot whose fill and stroke opacities keep no one ratio
    "own0081": "whose node opacities differ when it starts, or are not proved equal",
    # an alignment met in its play by another animation of either side's family (`scenelist._never_edits`
    # aside) records its held side's family, and a matching its parts' (`scenelist._guard`); a later step
    # through one stops the model
    "gen0158": _MET,
    "gen0372": _MET,
    "own0173": _MET,
    "own0223": _MET,
    "own0446": _MET,
    "own0457": _MET,
    "own0609": _MET,
    "own0644": _MET,
    "own0687": _MET,
    "own0827": _MET,
    "own0844": _MET,
    "own0868": _MET,
    "own0893": _MET,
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
        if name in PARALLEL_PRICE:
            assert getattr(e, "guard", None) == "padding" and _MET in str(e), f"{name}: {e!r}"
            continue
        assert name in BLOCKED and BLOCKED[name] in str(e), f"{name}: the remedied scene does not build: {e!r}"
    assert PARALLEL_PRICE <= set(blocked), f"no longer stopped: {PARALLEL_PRICE - set(blocked)}"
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
    for case in [RECORD_CASES[n] for n in GENERATED] + MANIM["cases"] + ROWS["cases"]:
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
