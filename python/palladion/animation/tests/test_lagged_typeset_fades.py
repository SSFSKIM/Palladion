"""Lagged fades of groups that hold texts and equations against Manim CE 0.20.1 (C3 V5;
the golden `v5_lagged_typeset_fades`).

The release staggers `family_members_with_points()` (animation.py:284, transform.py:239),
where a text's letters and an equation's glyphs are the members. Here a declared text or
equation is walked by its glyphs, each glyph's node fading at its own progress (an
undeclared one of several glyphs is refused, `reveal.refuse_lagged_glyphs`). Compared as compiled wire values (`wiremodel`), with composed structures (one
glyph per letter or character, none for a space): the members' owners in the release's
family order, the glyphs of one typeset by the order of their centres, and each member's
drawn fill and stroke opacity (its own times every ancestor's opacity) at every frame.
"""

from __future__ import annotations

import json

import numpy as np
import pytest

from palladion.glyphs.parts import TypesetGlyph
from palladion.animation import Add
from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline.tests.wiremodel import Model

from . import golden
from .test_lag_glyphs import _Composed
from .test_typeset_reveals import _in_succession, _spans

P = fb.PropertyId
STEM = "v5_lagged_typeset_fades"
PATH = golden.PARITY / "goldens" / f"{STEM}.json"
CASES = golden.load(STEM) if PATH.exists() else []
_UNSET = {P.Opacity: (1.0,), P.FillOpacity: (0.0,), P.StrokeOpacity: (1.0,)}


def _owner_names(objs: dict, units: list) -> list:
    """The program's name each drawn member belongs to (the generator's `owners_of`)."""
    from palladion.glyphs.typeset import GlyphTypeset

    by_id = {id(o): n for n, o in objs.items()}
    out = []
    for u in units:
        if isinstance(u, TypesetGlyph):
            out.append(by_id[id(u._equation)])
        else:
            assert not isinstance(u, GlyphTypeset), f"{u!r} is walked whole"
            out.append(by_id[id(u)])
    return out


def _compare(case, declare: bool) -> None:
    """`declare`: every text and equation of the program declares its glyphs first (as an
    earlier `Write` or an index does), so the fade walks them whatever it names itself."""
    from palladion.glyphs.typeset import GlyphTypeset

    with using_measure_provider(_Composed()):
        objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(), golden.Color, lambda step, v: None)
        if declare:
            for o in objs.values():
                if isinstance(o, GlyphTypeset):
                    o.declare_glyphs()
        anim, subject = objs["f"], objs[case["subject"]]
        anim.key = "f"
        fps, frames = case["fps"], case["frames"]
        assert anim.run_time == case["run_time"] and anim.rate_func.__name__ == case["rate_func"]
        assert anim.lag_ratio == case["lag_ratio"]
        scene = Scene(fps=fps)
        if case["add"]:
            scene.add(subject)
        again = [Add(subject)] if case["add_after"] else []
        scene.timeline = Sequential(Wait(1 / fps, key="before"), anim, *again, Wait(1 / fps, key="after"))
        scene.to_wire()  # the hand-over declares the glyphs; written again below with the members keyed
        units = subject.family_members_with_points()
        assert _owner_names(objs, units) == case["owners"], f"{case['name']}: the members' owners in family order"
        for owner in set(case["owners"]):
            mine = [i for i, o in enumerate(case["owners"]) if o == owner]
            got = [float(units[i].get_center()[0]) for i in mine]
            want = [case["x"][i] for i in mine]
            assert list(np.argsort(got)) == list(np.argsort(want)), f"{case['name']}: {owner}'s glyph order"
        for i, u in enumerate(units):
            u.node.key = f"m{i}"
        model = Model(scene.to_wire())
        laid = _in_succession(model, fps, ("before", "f", "after") if not again else ("before", "f"))
        spans = _spans(model, fps, laid)
        style = golden.decode(case["style"])

        def drawn(n: int, pid: int, k: int) -> float:
            v = model.value(n, pid, k, spans, unset=_UNSET[pid])[0]
            while n >= 0:
                v *= model.value(n, P.Opacity, k, spans, unset=_UNSET[P.Opacity])[0]
                n = model.parents[n]
            return v

        for i in range(len(units)):
            n = model.node(f"m{i}")
            for k in range(frames + 1):
                if k == frames and not case["after"][i]:
                    continue
                where = f"{case['name']}: member {i} ({case['owners'][i]}), frame {k}"
                m = style[k, i]
                np.testing.assert_allclose(drawn(n, P.FillOpacity, 1 + k), m[3], rtol=0, atol=golden.TOL,
                                           err_msg=f"{where}: fill opacity")
                if m[8] > 0:
                    np.testing.assert_allclose(drawn(n, P.StrokeOpacity, 1 + k), m[7], rtol=0, atol=golden.TOL,
                                               err_msg=f"{where}: stroke opacity")


@pytest.mark.skipif(not CASES, reason=f"the golden {STEM} is not written yet: its generator runs on the pinned "
                                      "release (tests/parity/generators/v5_lagged_typeset_fades.py)")
@pytest.mark.parametrize("case", CASES or [None], ids=[c["name"] for c in CASES] or ["missing"])
def test_each_member_of_declared_typesets_fades_at_manims_progress(case) -> None:
    """The texts and equations declared before the fade: their glyphs are the members, the
    release's in count and order (`owners`), each at the release's alpha at every frame."""
    _compare(case, declare=True)


def test_the_golden_names_every_case_of_its_generator() -> None:
    """The golden, once written, holds the generator's cases (none dropped by a release without TeX)."""
    if not PATH.exists():
        pytest.skip(f"the golden {STEM} is not written yet")
    doc = json.loads(PATH.read_text())
    assert len(doc["cases"]) == 5
