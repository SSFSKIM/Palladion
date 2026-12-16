"""Manim's composition of animations, frame by frame (C3 V3's timeline acceptance; golden
`tests/parity/goldens/timeline.json`, made by `tests/parity/generators/timeline.py`; both
sides build the case with the interpreter `tests/parity/programs.py`).

What is checked is the wire the compile writes: its clips' expressions evaluated at
frame k's progress (`wiremodel.py`), against Manim's state after `interpolate(k / n)`,
and its state after `finish()` at frame n.
"""

from __future__ import annotations

import base64
import importlib.util
import json
import types
from pathlib import Path

import numpy as np
import pytest

from palladion import mobject as M
from palladion import rate as R
from palladion import timeline as TL
from palladion.core import Tracker
from palladion.ir import schema_fb as fb
from palladion.theme.colors import Color
from palladion.timeline.animation import Animation, Change

from .wiremodel import Model

PARITY = Path(__file__).resolve().parents[4] / "tests" / "parity"
GOLDEN = json.loads((PARITY / "goldens" / "timeline.json").read_text())
_spec = importlib.util.spec_from_file_location("parity_programs", PARITY / "programs.py")
PROGRAMS = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(PROGRAMS)
TOL = 1e-12


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


class Probe(Animation):
    """A member whose subject's opacity is its own progress, before its rate function."""

    def changes(self):
        return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.subjects()]


def namespace():
    ns = types.SimpleNamespace(**{k: getattr(M, k) for k in M.__all__})
    for k in ("AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession"):
        setattr(ns, k, getattr(TL, k))
    ns.Subject = lambda: M.Mobject(Tracker())
    ns.Wait = TL.Wait
    ns.rate_eight_tenths = lambda: (lambda t: 0.8 * t)
    ns.Probe = Probe
    ns.ProbeMap = lambda group, **kw: TL.LaggedStartMap(Probe, group, **kw)
    for name in ("linear", "smooth", "there_and_back", "rush_into", "double_smooth", "ease_in_quad"):
        setattr(ns, f"rate_{name}", (lambda f: lambda: f)(getattr(R, name)))
    ns.Change = lambda mob, method, *args, **kw: getattr(mob.animate(**kw), method)(*args)
    ns.Follow = _follow
    return ns


def _follow(f, lead):
    from palladion.theme import constants as C

    f.always.next_to(lead, C.UP)
    return f


def build(case):
    objs = PROGRAMS.run(case["steps"], namespace(), Color, lambda step, v: None)
    s = TL.Scene(fps=case["fps"])
    handles = [v for v in objs.values() if isinstance(v, M.Mobject) and v.node is not None]
    s.add(*handles)
    s.timeline = objs[case["play"]]
    return objs, s, Model(s.to_wire())


def _probes(anim) -> list:
    if isinstance(anim, Probe):
        return [anim]
    return [p for a in getattr(anim, "animations", []) for p in _probes(a)]


MEMBERS = [c for c in GOLDEN["cases"] if c["kind"] == "members"]


@pytest.mark.parametrize("case", MEMBERS, ids=[c["name"] for c in MEMBERS])
def test_member_progress_equals_manims_at_every_frame(case) -> None:
    objs, s, model = build(case)
    n = case["frames"]
    (group,) = [i for i, lab in enumerate(model.labels) if lab]
    spans = {group: (0, n)}
    expected = decode(case["results"])
    probes = _probes(objs[case["play"]])
    assert len(probes) == expected.shape[1]
    for j, p in enumerate(probes):
        node = _index_of(model, s, p.mobjects[0].node)
        got = [model.value(node, fb.PropertyId.Opacity, k, spans, unset=(1.0,))[0] for k in range(n + 1)]
        np.testing.assert_allclose(got, expected[:, j], rtol=0, atol=TOL, err_msg=f"{case['name']}: member {j}")


def _index_of(model, scene, node) -> int:
    """A node's index in the wire: the emitter writes the scene's tree in preorder."""
    order, stack = [], [scene.root]
    while stack:
        x = stack.pop()
        order.append(x)
        stack.extend(reversed(x.children))
    for i, x in enumerate(order):
        if x is node:
            return i
    raise KeyError(node)


def test_the_golden_holds_each_kind_of_group() -> None:
    names = {c["name"] for c in GOLDEN["cases"]}
    assert {"a LaggedStart of three", "a nested group", "a member of no length",
            "a LaggedStartMap over a group's parts", "a group rescaled to its run time"} <= names
    assert GOLDEN["manim"] == "0.20.1" and GOLDEN["generator"] == "tests/parity/generators/timeline.py"


OBJECTS = [c for c in GOLDEN["cases"] if c["kind"] == "object"]


@pytest.mark.parametrize("case", OBJECTS, ids=[c["name"] for c in OBJECTS])
def test_a_successions_members_on_one_object_equal_manims_state_at_every_frame(case) -> None:
    from .test_animate import Played

    objs = PROGRAMS.run(case["steps"], namespace(), Color, lambda step, v: None)
    group = objs[case["play"]]
    keys = []
    for k, a in enumerate(group.animations):
        a.key = f"m{k}"
        keys.append(a.key)
    sq = objs["sq"]
    s = TL.Scene(fps=case["fps"])
    s.add(sq)
    s.timeline = group
    pl = Played(s, *keys).watch(sq)
    n = case["frames"]
    assert max(e for _, e in pl.spans.values()) == n
    expected = decode(case["results"])
    got = np.array([pl.points(sq, k) for k in range(n + 1)])
    np.testing.assert_allclose(got, expected, rtol=0, atol=1e-12, err_msg=case["name"])


UPDATED = [c for c in GOLDEN["cases"] if c["kind"] == "updated"]
# The rows whose play, written here as `.animate`, the follow-on-copies boundary refuses
# (`animation/copies.py`): the lead moves while f's play runs. The row's Manim form is
# ApplyMethod, whose target the group's begin makes once it has suspended f, so the release
# draws the play alone, as this build's freeze does; Manim's `.animate` makes its target at its
# line, before that, and its copies follow the lead.
REFUSES_ON_COPIES = {"an AnimationGroup freezes a followed object until the group's end"}


@pytest.mark.parametrize("case", UPDATED, ids=[c["name"] for c in UPDATED])
def test_a_followed_object_is_suspended_where_manims_updaters_are(case) -> None:
    """Manim suspends a mobject's updaters from its animation's begin to its finish: an
    AnimationGroup's members finish at the group's end, a Succession's at each hand-off."""
    from .test_animate import Played

    objs = PROGRAMS.run(case["steps"], namespace(), Color, lambda step, v: None)
    group = objs[case["play"]]
    f, lead = objs["f"], objs["lead"]
    s = TL.Scene(fps=case["fps"])
    s.add(f, lead)
    s.timeline = group
    if case["name"] in REFUSES_ON_COPIES:
        # refused by name, on what the follow reads (`animation/copies.py`, (ii)), the text saying
        # what the remedy changes for either Manim form; the remedy as worded, f suspended around
        # the play, builds and draws the row (its ApplyMethod form)
        from palladion import ResumeUpdating, SuspendUpdating
        from palladion.ir.diagnostics import DiagnosticError

        with pytest.raises(DiagnosticError) as got:
            s.to_wire()
        text = str(got.value)
        assert got.value.code == "FOLLOW_ON_PLAY_COPY" and "writes while the play may run" in text
        assert "Written as ApplyMethod, the target is made as the group begins" in text
        s.timeline = TL.Sequential(SuspendUpdating(f), group, ResumeUpdating(f))
    n = case["frames"]
    if isinstance(group, TL.Succession):
        keys = []
        for k, a in enumerate(group.animations):
            a.key = f"m{k}"
            keys.append(a.key)
        pl = Played(s, *keys).watch(f, lead)
    else:
        group.key = "g"
        pl = Played(s, "g").watch(f, lead)
        pl.spans = {pl.model.labels.index("g"): (0, n)}
    assert max(e for _, e in pl.spans.values()) == n
    expected = decode(case["results"])
    got = np.array([pl.points(f, k) for k in range(n + 1)])
    np.testing.assert_allclose(got, expected, rtol=0, atol=1e-12, err_msg=case["name"])
