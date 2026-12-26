"""A rig made of an imported picture: its parts stay where they are in the file's tree, and go with the joints a layer names."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.mobject.tests.test_svg import tool  # noqa: F401  (a fixture: what reads the file)
from palladion.rig.acting import Act

from .test_figure import place, values, watched

D = P.DEGREES
FOX = """<svg xmlns="http://www.w3.org/2000/svg" xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape" width="400" height="300" viewBox="0 0 400 300">
  <g id="fox" transform="translate(20 10) scale(1.5)">
    <path id="tail" fill="#c63" d="M20 100 Q50 90 80 110 L80 120 Q50 105 20 110 Z"/>
    <g id="far"><path id="left-leg" fill="#842" d="M150 120 h12 v50 h-12 Z"/></g>
    <path id="body" fill="#d84" d="M75 90 h95 v40 h-95 Z"/>
    <g id="head" transform="rotate(5 190 80)"><circle id="skull" cx="190" cy="80" r="22" fill="#d84"/><circle id="eye" cx="198" cy="76" r="3"/></g>
    <path id="shadow" fill="#0003" d="M60 172 h120 v4 h-120 Z"/>
  </g>
  <g inkscape:groupmode="layer" inkscape:label="joints" id="joints">
    <circle inkscape:label="hips" cx="140" cy="175" r="2"/><circle inkscape:label="chest" cx="265" cy="170" r="2"/><circle inkscape:label="neck" cx="290" cy="145" r="2"/>
    <circle inkscape:label="t1" cx="100" cy="172" r="2"/><circle inkscape:label="t2" cx="55" cy="168" r="2"/>
    <circle inkscape:label="left hip" cx="254" cy="195" r="2"/><circle inkscape:label="left foot" cx="254" cy="262" r="2"/>
  </g>
</svg>"""


@pytest.fixture
def art(tmp_path, tool):  # noqa: F811
    (tmp_path / "fox.svg").write_text(FOX)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        return P.SVGMobject(tmp_path / "fox.svg", height=3)


def fox(art, **kw) -> P.Rig:
    return P.Rig(art, joints=art["joints"], chains={"back": "hips chest neck", "tail": "hips t1 t2", "leg": "chest hip foot"}, sides=("leg",), profile="right",
                 parts={"back": "body", "tail": "tail", "neck": "head", "left foot": "left-leg"}, **kw)


def boxes(art) -> dict:
    return {n: (art[n].get_center(), art[n].width, art[n].height) for n in ("tail", "left-leg", "body", "head", "eye", "shadow")}


def test_the_parts_stay_where_they_are_in_the_file(art) -> None:
    before, tree = boxes(art), [e for e in str(art.parts()).split() if "fox" in e or "head" in e]
    rig = fox(art)
    for n, (at, w, h) in boxes(art).items():
        assert np.allclose(at, before[n][0], atol=1e-6) and w == pytest.approx(before[n][1], abs=1e-5) and h == pytest.approx(before[n][2], abs=1e-5), n
    assert tree and [e for e in str(art.parts()).split() if "fox" in e or "head" in e] == tree
    order = [m for m in art.get_family() if m.node is not None and m._has_own_points() and not m._owns_members()]
    names = [m._element.id for m in order if m.__dict__.get("_element")]
    assert names == ["tail", "left-leg", "body", "skull", "eye", "shadow"]  # as they lie over one another in the file, and no dots
    assert rig["eye"] is art["eye"]


def test_they_go_with_their_joints(art, pld_ir, tmp_path) -> None:  # noqa: F811
    rig, s = fox(art), P.Scene(fps=10)
    s.add(rig)
    eye, neck = art["eye"].get_center(), rig["neck"].get_center()
    away = np.linalg.norm(eye - neck)
    s.play(rig.animate.shift(P.RIGHT))
    s.play(Act(rig, {.5: {"neck": 90 * D, "tail": 40 * D}}, push=0))
    turned = neck + P.RIGHT + (np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]]) @ (eye - neck))
    assert np.allclose(art["eye"].get_center(), turned, atol=1e-5)
    assert np.linalg.norm(art["eye"].get_center() - rig["neck"].get_center()) == pytest.approx(away, abs=1e-6)
    dot, = watched(s, type("At", (), {"name": "eye", "live": art["eye"].live})())
    s.wait(.2)
    assert np.allclose(place(values(s, tmp_path, pld_ir)[-1], dot), turned[:2], atol=1e-5)


def test_a_part_joins_a_figure_that_has_moved(art) -> None:
    """What goes on a joint stays where it is seen, wherever the figure is and however it stands."""
    rig = fox(art)
    rig.shift(2 * P.UP).set_pose({"neck": 30 * D})
    hat = P.Square(.3).move_to(rig["neck"].get_center() + .5 * P.UP)
    at = hat.get_center()
    rig.add(hat, on="neck")
    assert np.allclose(hat.get_center(), at, atol=1e-6)
    rig.set_pose({"neck": 120 * D})
    assert np.allclose(hat.get_center(), rig["neck"].get_center() + .5 * P.LEFT, atol=1e-6)


def test_parts_are_found_by_the_names_of_joints_and_chains(art) -> None:
    rig = P.Rig(art, joints={"hips": (-1, 0), "t": (-2, 0), "chest": (0, 0), "head": art["head"].get_center()},
                chains={"tail": "hips t", "body": "hips chest head"})
    assert art["body"]._bent is not None and art["tail"]._bent is not None
    at = art["eye"].get_center()
    rig.set_pose({"head": 180 * D})
    assert np.allclose(art["eye"].get_center(), 2 * rig["head"].get_center() - at, atol=1e-5)
