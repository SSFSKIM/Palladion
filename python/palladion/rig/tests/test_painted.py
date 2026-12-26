"""Painted pictures on a figure: they bend by an outline close round what is painted of them."""

import json
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.core import ImagePaint, LinearPath
from palladion.core.tests.test_dash_bytes import pld_ir, tables  # noqa: F401 (fixture)
from palladion.paint.opaque import outline


def leaning(h=300, w=200) -> np.ndarray:
    """A bar that leans across an empty picture, and a dot beside it."""
    y, x = np.mgrid[:h, :w]
    on = (np.abs(x - 40 - y * .35) < 14) & (y > 20) & (y < h - 20) | (np.hypot(x - 160, y - 40) < 9)
    return np.dstack([np.full((h, w, 3), 180, np.uint8), on.astype(np.uint8) * 255])


def inside(rings, points) -> np.ndarray:
    """By the winding of closed polygons, as a fill has it."""
    turns = np.zeros(len(points))
    for r in rings:
        a, b = r, np.roll(r, -1, 0)
        for (x0, y0), (x1, y1) in zip(a, b):
            up, down = (y0 <= points[:, 1]) & (y1 > points[:, 1]), (y1 <= points[:, 1]) & (y0 > points[:, 1])
            left = (x1 - x0) * (points[:, 1] - y0) - (points[:, 0] - x0) * (y1 - y0)
            turns += (up & (left > 0)).astype(int) - (down & (left < 0)).astype(int)
    return turns != 0


def test_the_outline_keeps_all_that_is_painted_and_little_else() -> None:
    a = leaning()[..., 3]
    h, w = a.shape
    rings = outline(a)
    y, x = np.nonzero(np.ones_like(a))
    held = inside(rings, np.column_stack([(x + .5) / w, 1 - (y + .5) / h])).reshape(h, w)
    assert held[a > 0].all() and held.sum() < 1.9 * (a > 0).sum() and sum(map(len, rings)) < 60


def test_what_is_painted_up_to_the_frame_is_kept_up_to_it() -> None:
    y, x = np.mgrid[:640, :480]
    for on in (np.hypot(x - 309, y - 320) < 320, np.hypot(x - 20, y - 320) < 170, np.abs(x * 1.3 - y + 90) < 40, x < 130 + 60 * np.sin(y / 28),
               np.abs(np.hypot(x - 240, y - 240) - 235) < 13):  # the first comes to it over a few squares only
        rings = outline(np.where(on, 255, 0))
        held = inside(rings, np.column_stack([(x.ravel() + .5) / 480, 1 - (y.ravel() + .5) / 640])).reshape(on.shape)
        assert held[on].all() and held.sum() < 1.9 * on.sum() and sum(map(len, rings)) < 60
        assert min(r.min() for r in rings) >= 0 and max(r.max() for r in rings) <= 1  # past the picture its outermost pixels go on


def test_a_full_picture_keeps_its_frame_and_a_ring_its_hole() -> None:
    assert outline(np.full((40, 60), 255)) is None and outline(np.zeros((40, 60))) is None
    y, x = np.mgrid[:200, :200]
    d = np.hypot(x - 100, y - 100)
    assert len(outline(np.where((d < 80) & (d > 40), 255, 0))) == 2


def test_a_part_of_a_sheet_and_where_a_pixel_of_it_is() -> None:
    sheet = np.zeros((100, 200, 4), np.uint8)
    sheet[20:60, 50:90] = 255
    part = P.ImageMobject(sheet, crop=(50, 20, 40, 40), height=4).shift(P.RIGHT)
    assert part.get_pixel_array().shape == (40, 40, 4) and part.get_pixel_array().min() == 255
    assert part.at_pixel(50, 20) == pytest.approx([-1, 2, 0]) and part.at_pixel(70, 60) == pytest.approx([1, -2, 0])
    part.rotate(P.PI / 2)
    assert part.at_pixel(50, 20) == pytest.approx([-1, -2, 0])
    with pytest.raises(ValueError, match="200 by 100 pixels"):
        P.ImageMobject(sheet, crop=(150, 0, 100, 20))


def test_a_painted_arm_bends_by_its_painting_and_its_picture_stays_on_it(pld_ir, tmp_path) -> None:  # noqa: F811
    arm = P.ImageMobject(leaning(), height=3)
    shoulder, hand = arm.at_pixel(47, 20), arm.at_pixel(138, 280)
    elbow = (shoulder + hand) / 2
    rig = P.Rig(joints={"shoulder": shoulder[:2], "elbow": elbow[:2], "hand": hand[:2]}, chains={"arm": "shoulder elbow hand"}).add(arm, on="arm")
    s = P.Scene(fps=4)
    s.add(rig)
    s.play(rig["elbow"].animate.set_angle(1.4), run_time=.5)
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    node = arm.node
    assert type(node) is LinearPath and isinstance(node.fill_paint.node, ImagePaint)
    subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], check=True, capture_output=True)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(tmp_path / "s.pldn")], check=True, capture_output=True, text=True).stdout)
    assert len(tables(dump, "RestMesh")) == 1 and sum(p["rest"] != 4294967295 for p in tables(dump, "Path2D")) == 1  # the picture lies on its net
    assert arm.width < 3 and node.terms[0][0].reshape(-1, 2)[:, 1].min() > -1.5  # the frame's empty corners are no part of it
    with pytest.raises(ValueError, match="on a figure"):
        arm.at_pixel(0, 0)


def arm_picture(size=300) -> P.ImageMobject:
    y, x = np.mgrid[:size, :size // 3]
    on = np.hypot(x - 50, y - np.clip(y, 40, size - 40)) < 20
    return P.ImageMobject(np.dstack([np.full((*on.shape, 3), 180, np.uint8), on.astype(np.uint8) * 255]), height=3)


def arm_of(size=300) -> P.Rig:
    """A painted arm that hangs, its picture empty for some way about it."""
    arm = arm_picture(size)
    joints = {n: arm.at_pixel(50, k)[:2] for n, k in (("shoulder", 45), ("elbow", 150), ("hand", 250))}
    return P.Rig(joints=joints, chains={"arm": "shoulder elbow hand"}).add(arm, on="arm")


@pytest.mark.parametrize("a", [.8, 1.4, 1.9, 2.3, -1.9])
def test_a_painted_elbow_has_no_hole(a) -> None:
    """The picture's empty rim lies over nothing that is painted, and no light comes through where the forearm lies on the upper arm."""
    from palladion.rig.sheet import _nets, _seen

    rig = arm_of()
    (net, sheet), = _nets(rig).values()
    seen, chain, r = _seen([h for h in rig.get_family() if getattr(h, "_bent", None) is not None]), sheet.way, .2
    assert chain.hinges == (1,) and chain.edges[0] == pytest.approx((r, r), abs=.02) and chain.across[0] > r + .02
    s, d = (v.ravel() for v in np.meshgrid(np.linspace(.05, chain.start[-1], 90), np.linspace(-.9 * r, .9 * r, 41)))
    p = chain.joints[0] + np.c_[d, -s]
    assert (seen(p) > .9).all()
    pose = chain.joints.copy()
    c, k = np.cos(a), np.sin(a)
    pose[2] = pose[1] + (pose[2] - pose[1]) @ np.array([[c, k], [-k, c]])
    go = chain.moved(pose)
    assert (seen(np.nan_to_num(net.at_rest(p + chain.weights(p) @ go, go), nan=9)) > .9).mean() > .999
    # Along the line on which the two bones meet it is whole from the elbow out to where they part, and empty from there.
    line = pose[1] + np.linspace(.3 * r, 2.4 * r, 100)[:, None] * np.sign(a) * (np.cos(a / 2), np.sin(a / 2))
    whole = seen(np.nan_to_num(net.at_rest(line, go), nan=9)) > .9
    assert whole[:33].all() and (np.diff(whole.astype(int)) <= 0).all()


def test_painted_drawings_change_places_and_bend_by_their_marks() -> None:
    a, b = (P.ImageMobject(np.roll(leaning(), k, 1), height=3) for k in (0, 20))
    at = lambda d, k: {"top": d.at_pixel(47 + k, 20)[:2], "foot": d.at_pixel(138 + k, 280)[:2]}  # noqa: E731
    two = P.Drawings({"one": a, "two": b}, marks={"one": at(a, 0), "two": at(b, 20)})
    s = P.Scene(fps=4)
    s.add(two)
    s.play(two.animate.set(drawing="two"), run_time=.5)
    assert two["foot"].get_center()[:2] == pytest.approx(((138 + 20) / 200 * 2 - 1, 1.5 - 280 / 300 * 3))
    s.to_wire()


def test_drawings_from_files_stand_in_a_row_by_the_numbers_in_their_names(tmp_path, monkeypatch) -> None:
    monkeypatch.setattr("palladion.mobject.picture._decoded", lambda _: leaning())
    for k in (1, 2, 10):
        (tmp_path / f"splash-{k}.png").touch()
    splash = P.Drawings(tmp_path / "splash-*.png", height=2)
    assert splash.names == (0, 1, 2) and [splash._ones[k][0]._name[-6:] for k in (0, 1, 2)] == ["-1.png", "-2.png", "10.png"]
    splash.set(drawing=2)
    with pytest.raises(FileNotFoundError, match="splish"):
        P.Drawings(tmp_path / "splish-*.png")
    with pytest.raises(TypeError, match="height"):
        P.Drawings([P.Circle(), P.Square()], height=2)


def test_painted_drawings_that_change_places_keep_their_frames() -> None:
    a, b = (P.ImageMobject(np.roll(leaning(), k, 1), height=2) for k in (0, 20))
    corner = a.at_pixel(0, 0)
    two = P.Drawings([a, b])
    assert "picture" in two.apart and a.height == b.height == pytest.approx(2) and np.allclose(a.at_pixel(0, 0), corner)


def test_a_shaded_arm_bends_as_the_arm_does() -> None:
    """The colour lies on it wherever it is painted, by the same outline and the same net, and costs no pixels."""
    size = []
    for shade in (0, .4):
        arm = arm_picture()
        if shade:
            arm.fade_to("#3b2145", shade)
        joints = {n: arm.at_pixel(50, k)[:2] for n, k in (("shoulder", 45), ("elbow", 150), ("hand", 250))}
        rig = P.Rig(joints=joints, chains={"arm": "shoulder elbow hand"}).add(arm, on="arm").set_pose({"elbow": 1.4})
        s = P.Scene()
        s.add(rig)
        size.append(len(s.to_wire()))
    film, = arm.submobjects
    assert type(arm.node) is type(film.node) is LinearPath and film.node.fill_paint.node.tinted
    assert all(np.array_equal(a[0], b[0]) for a, b in zip(arm.node.terms, film.node.terms))
    assert size[1] - size[0] < 3000
    with pytest.raises(NotImplementedError, match="before it joins the figure"):
        arm.fade_to(P.BLACK, .5)
