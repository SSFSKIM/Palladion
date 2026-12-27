"""What is about an object goes on with whatever draws it since its shape changed: a view that looks at it or shows it alone, the
distance it stands at, the frame it is held in, a line that places by it, the layer it is the clip or the mask of."""

import numpy as np
import pytest

import palladion as P
from palladion import DOWN, LEFT, RIGHT, UP
from palladion.ir import schema_fb as fb
from palladion.ir.container import read
from palladion.ir.diagnostics import DiagnosticError

from .ink import ink, middle, run
from .test_transform_typeset_build import daemon, release  # noqa: F401 (fixtures)
from .test_what_stands import ci, sq, three, two

CHANGES = {"more": (two, three), "fewer": (three, two), "from one": (sq, three), "from none": (P.VGroup, three)}


def _views(scene) -> tuple:
    comp = fb.ScenePackage.GetRootAs(read(scene.to_wire()).ir).Composition()
    out = []
    for i in range(comp.NodesLength()):
        if (n := comp.Nodes(i)).KindType() == fb.NodeKind.Footage:
            (f := fb.Footage()).Init(n.Kind().Bytes, n.Kind().Pos)
            if f.View() is not None:
                out.append(f.View())
    return comp, out


def _above(ev, i: int) -> list:
    out = [i]
    while (i := ev.nodes[i]["parent"]) >= 0:
        out.append(i)
    return out


def _corners(points) -> np.ndarray:
    return np.array([points[:, :2].min(0), points[:, :2].max(0)])


def _box(x) -> np.ndarray:
    return np.array([x.get_corner(c)[:2] for c in (P.DL, P.UR)])


def _played(*things, plays) -> P.Scene:
    s = P.Scene(fps=10)
    s.add(*things)
    for play in plays:
        s.play(*play if isinstance(play, tuple) else (play,), run_time=.3)
    s.wait(.3)
    return s


def _looks_at(ev, scene, frame: int) -> np.ndarray:
    """The middle of what the one view of a part of the picture shows."""
    _, (v,) = _views(scene)
    w = [float.fromhex(x) for x in ev.frames[frame][str(ev.nodes[v.Frame()]["id"])]["world"]]
    return np.array([-w[12] / w[0], -w[13] / w[0]])


@pytest.mark.parametrize("change", ["more", "fewer", "from one"])
def test_a_view_of_where_it_is_follows_all_that_draws_it(change, release, tmp_path, pld_ir):
    old, new = (f() for f in CHANGES[change])
    s = _played(old, P.View(old, width=3).move_to((5, 3, 0)), plays=[P.Transform(old, new)])
    ev = run(s, tmp_path, pld_ir)
    for frame in (0, 1, 2, 4):
        drawn = _corners(np.concatenate([p for _, p, _ in ink(ev, frame, old)]))
        np.testing.assert_allclose(_looks_at(ev, s, frame), drawn.mean(0), atol=.06)


@pytest.mark.parametrize("play", [P.ReplacementTransform, P.FadeTransform, P.TransformMatchingShapes])
def test_a_view_of_where_it_is_goes_over_to_what_takes_its_place(play, release, tmp_path, pld_ir):
    old, new = two(), three().shift(DOWN)
    s = _played(old, P.View(old, width=3).move_to((5, 3, 0)), plays=[play(old, new)])
    ev = run(s, tmp_path, pld_ir)
    np.testing.assert_allclose([_looks_at(ev, s, 0), _looks_at(ev, s, 4)], [(0, 1), (0, -1)], atol=1e-3)


@pytest.mark.parametrize("change", CHANGES)
def test_a_view_of_it_alone_shows_all_that_draws_it(change, release, tmp_path, pld_ir):
    old, new = (f() for f in CHANGES[change])
    s = _played(sq(9), old, inset := P.View(only=old, width=3).move_to((5, 3, 0)), plays=[P.Transform(old, new)])
    assert _seen(s, run(s, tmp_path, pld_ir), inset) == sorted(map(_said, new))


def _said(x) -> list:
    return np.round(_box(x), 1).tolist()


def _seen(scene, ev, inset) -> list:
    _, (v,) = _views(scene)
    only, but = ({at(i) for i in range(n())} for n, at in ((v.Sees().OnlyLength, v.Sees().Only), (v.Sees().ButLength, v.Sees().But)))
    its = [(set(_above(ev, i)), p) for i, p, _ in ink(ev, 4)]
    return sorted(np.round(_corners(p), 1).tolist() for up, p in its if up & only and not up & but)


def test_a_view_of_a_part_shows_none_of_what_the_whole_became(release, tmp_path, pld_ir):
    for k, now in ((0, 0), (1, 2)):  # the square in the middle comes out of the first, and is the whole's
        old = two()
        s = _played(old, inset := P.View(only=old[k], width=3).move_to((5, 3, 0)), plays=[P.Transform(old, three())])
        assert _seen(s, run(s, tmp_path, pld_ir), inset) == [_said(three()[now])]
    old = two()
    with pytest.raises(DiagnosticError, match="drew more shapes out of a part that is left out"):
        _played(old, P.View(exclude=old[0], width=3), plays=[P.Transform(old, three())]).to_wire()


def test_a_group_of_one_is_told_from_its_member_in_a_view(release, tmp_path, pld_ir):
    both = [_said(sq().shift(2 * LEFT)), _said(sq().shift(2 * RIGHT))]
    for k, (names, want) in enumerate(((lambda g: g[0], both[:1]), (lambda g: g, both))):
        g = P.VGroup(sq())
        s = _played(g, inset := P.View(only=names(g), width=3).move_to((5, 3, 0)), plays=[P.Transform(g, P.VGroup(sq().shift(2 * LEFT), sq().shift(2 * RIGHT)))])
        (at := tmp_path / str(k)).mkdir()
        assert _seen(s, run(s, at, pld_ir), inset) == want
    g = P.VGroup(sq())
    with pytest.raises(DiagnosticError, match="drew more shapes out of a part that is left out"):
        _played(g, P.View(exclude=g[0], width=3), plays=[P.Transform(g, two())]).to_wire()


def test_a_box_read_before_a_part_is_drawn_more_of_has_what_it_drew_before(release, tmp_path, pld_ir):
    g = P.VGroup(sq())
    s = P.Scene(fps=10)
    s.add(g, d := P.Dot().move_to(g[0].live.get_center()))
    s.play(P.Transform(g[0], P.VGroup(sq(), sq().shift(4 * RIGHT))), run_time=.3)
    s.wait(.2)
    s.play(P.Transform(g, P.VGroup(*(sq().shift(x * RIGHT) for x in range(4)))), run_time=.3)
    np.testing.assert_allclose(middle(run(s, tmp_path, pld_ir), 4, d)[:2], (2, 0), atol=1e-6)


@pytest.mark.parametrize("change", CHANGES)
def test_it_stays_at_its_distance_and_in_the_frame(change, release, tmp_path, pld_ir):
    for play in (P.Transform, P.ReplacementTransform):
        old, new = (f() for f in CHANGES[change])
        s = P.Scene(fps=10)
        s.add(P.Square(9).at_distance(50), old.at_distance(20))
        s.play(play(old, new), run_time=.3)
        s.play(s.camera.frame.animate.shift(RIGHT), run_time=.2)
        ev = run(s, tmp_path, pld_ir)
        its = [i for i, _, _ in ink(ev, 4)][1:]
        assert len(its) == len(new)
        for i in its:
            far = [float.fromhex(ev.frames[4][str(ev.nodes[k]["id"])]["properties"]["distance"][0]) for k in _above(ev, i)]
            assert next(filter(None, far), 0) == 20
    old, new = (f() for f in CHANGES[change])
    s = P.Scene(fps=10)
    s.add(P.Square(9), old.fix_in_frame())
    s.play(P.Transform(old, new), run_time=.3)
    s.play(s.camera.frame.animate.scale(.5), run_time=.2)
    ev = run(s, tmp_path, pld_ir)
    comp, _ = _views(s)
    held = [comp.ViewGroup() not in _above(ev, i) for i, _, _ in ink(ev, 4)]
    assert held == [False] + [True] * len(new)


def test_a_line_places_by_a_group_that_drew_nothing(release, tmp_path, pld_ir):
    g, d = P.VGroup(), P.Dot()
    s = P.Scene(fps=10)
    s.add(d, g)
    s.play(P.Transform(g, three().shift(UP)), run_time=.3)
    d.next_to(g, DOWN, buff=0)
    said = d.get_center()[:2]
    assert np.allclose(d.get_top(), (0, .5, 0))
    s.wait(.3)
    ev = run(s, tmp_path, pld_ir)
    np.testing.assert_allclose(middle(ev, 4, d)[:2], said, atol=1e-6)


def test_the_clip_and_the_mask_of_a_layer(release, tmp_path, pld_ir):
    layer = P.Layer(sq(6), mask=sq())
    s = _played(layer, plays=[P.Transform(layer.mask, three())])
    assert len(ink(run(s, tmp_path, pld_ir), 4, layer.mask)) == 3
    layer = P.Layer(sq(6), clip=sq())
    with pytest.raises(NotImplementedError, match="makes several of it: join them into one"):
        _played(layer, plays=[P.Transform(layer.clip, three())]).to_wire()
    for part in ("clip", "mask"):
        layer = P.Layer(sq(6), **{part: sq()})
        with pytest.raises(NotImplementedError, match=f"Transform\\(layer.{part}, y\\)"):
            _played(layer, plays=[P.ReplacementTransform(getattr(layer, part), ci().shift(LEFT))]).to_wire()
