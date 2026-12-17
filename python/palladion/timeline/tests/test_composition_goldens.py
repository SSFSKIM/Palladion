"""Manim's composition of animations, frame by frame (C3 V3's timeline acceptance; golden
`tests/parity/goldens/timeline.json`, made by `tests/parity/generators/timeline.py` through
the release's own `Scene.play`; both sides build the case with the interpreter
`tests/parity/programs.py`).

What is checked is the wire the compile writes: its clips' expressions evaluated at
frame k's progress (`wiremodel.py`), against the release's state after frame k's
`update_to_time`, and its state after `play` returns at frame n. A case the golden marks
`refuses` is refused by name here, and nothing of it is compared.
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
    ns.Animate = ns.Change  # Manim's own `.animate`: the SDK's one form for both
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


def _manims_animate(case) -> bool:
    """A row of Manim's own `.animate` (`Animate` in its program), whose target is made at its line."""
    return any(len(st) > 2 and st[0] == "new" and st[2] == "Animate" for st in case["steps"])


def _copies_boundary() -> bool:
    import importlib.util

    return importlib.util.find_spec("palladion.animation.copies") is not None


def _updated(case):
    if _manims_animate(case) and case.get("refuses") and not _copies_boundary():
        return pytest.param(case, marks=pytest.mark.xfail(
            strict=True, reason="no copies boundary here: this build draws ApplyMethod's freeze, where Manim's "
                                ".animate keeps the follower's copy on the lead"))
    return case


@pytest.mark.parametrize("case", [_updated(c) for c in UPDATED], ids=[c["name"] for c in UPDATED])
def test_a_followed_object_is_suspended_where_manims_updaters_are(case) -> None:
    """Manim suspends a mobject's updaters from its animation's begin to its finish: an
    AnimationGroup's members finish at the group's end, a Succession's at each hand-off."""
    from .test_animate import Played

    def made():
        objs = PROGRAMS.run(case["steps"], namespace(), Color, lambda step, v: None)
        group, f, lead = objs[case["play"]], objs["f"], objs["lead"]
        s = TL.Scene(fps=case["fps"])
        s.add(f, lead)
        s.timeline = group
        return group, f, lead, s

    group, f, lead, s = made()
    if case.get("refuses"):
        # The SDK refuses this row's play by name (the golden's `refuses`): its `mob.animate` is
        # either Manim form. Where it is refused, an ApplyMethod row (the release freezes f: its
        # copies are made once the group has suspended it) is drawn by the remedy, f suspended
        # around the play; a row of Manim's own `.animate` (its copy follows the lead) is drawn
        # by nothing here, and compares nothing. Where the refusal is not raised (no copies
        # boundary), the play builds ApplyMethod's freeze, compared as it stands.
        from palladion import ResumeUpdating, SuspendUpdating
        from palladion.ir.diagnostics import DiagnosticError

        try:
            s.to_wire()
        except DiagnosticError as e:
            assert e.code == case["refuses"], str(e)
            if _manims_animate(case):
                return
            s.timeline = TL.Sequential(SuspendUpdating(f), group, ResumeUpdating(f))
        else:
            group, f, lead, s = made()  # built: compared below from a scene not yet handed over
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

