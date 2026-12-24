"""What hangs loose on a figure and what follows on a spring, in a script."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.acting import Act
from palladion.rig.figure import Limb, Rig
from palladion.rig.spring import Spring
from palladion.rig.tests.test_figure import FPS, keys, place, values, watched

D = P.DEGREES


def fox(**loose) -> Rig:
    f = Rig(joints={"hips": (0, 1), "chest": (1.2, 1.1), "head": (1.8, 1.6), "t1": (-.4, 1.2), "t2": (-.8, 1.3), "t3": (-1.2, 1.3)},
            chains={"back": "hips chest head", "tail": "hips t1 t2 t3"}, loose={"tail": Spring(1.6, .25, weight=0, **loose)})
    f.add(Limb(width=(.5, .5, .3), key="coat"), on="back")
    f.add(Limb(width=(.2, .3, .3, .05), key="brush"), on="tail")
    return f


def test_a_value_follows_another_on_a_spring(pld_ir, tmp_path) -> None:  # noqa: F811
    x, s = P.ValueTracker(0), P.Scene(fps=FPS)
    dot = P.Dot(key="dot").move_to(Spring(2, .3).follow((x.value, 1.0, 0.0)))
    s.add(dot)
    s.play(x.animate.set_value(2), run_time=.5)
    assert np.allclose(dot.get_center(), (2, 1, 0))  # a line reads where it comes to rest
    s.wait(6)
    p = np.array([place(f, "dot") for f in values(s, tmp_path, pld_ir)])
    assert p[2, 0] < .6 and p[:, 0].max() > 2.2 and np.allclose(p[-1, 0], 2, atol=1e-5)
    assert np.array_equal(p[-1], p[-2])  # and there it stands


def moving(play, *of, fps: int, tmp, pld_ir) -> np.ndarray:  # noqa: F811
    """A script's figure at so many frames a second: where the joints and marks `of` it are, against the first, every 12th of a second."""
    f, s = Rig(joints={"hips": (0, 1), "t1": (-.4, 1.2), "t2": (-.8, 1.3), "t3": (-1.2, 1.3)}, chains={"tail": "hips t1 t2 t3"},
               loose={"tail": Spring(1.6, .25)}), P.Scene(fps=fps)
    f.mark(tuft=(.2, 1.6), on="hips", loose=Spring(3, .32))
    s.add(f)
    seen = watched(s, *(f[n] for n in of))
    play(s, f)
    p = np.array([[place(g, k) for k in seen] for g in values(s, tmp, pld_ir)][::fps // 12])
    return p[:, 1:] - p[:, :1]


def test_it_moves_the_same_at_any_number_of_frames_a_second(pld_ir, tmp_path) -> None:  # noqa: F811
    def dash(s, f):
        s.play(f.animate.shift(4 * P.RIGHT), run_time=.75)
        s.wait(2)

    at = {fps: moving(dash, "hips", "t3", "tuft", fps=fps, tmp=tmp_path, pld_ir=pld_ir) for fps in (24, 60, 120)}
    for k in (0, 1):  # the tail's tip, a tuft of hair
        far = np.ptp(at[24][:, k], axis=0).max()
        for fps in (60, 120):
            n = min(len(at[24]), len(at[fps]))
            off = np.linalg.norm(at[24][:n, k] - at[fps][:n, k], axis=1)
            assert far > .05 and off.max() < .07 * far and off.mean() < .035 * far, (k, fps)
    x = {}
    for fps in (8, 24, 120):
        v, s = P.ValueTracker(0), P.Scene(fps=fps)
        s.add(P.Dot(key="dot").move_to(Spring(2, .3).follow((v.value, 0.0, 0.0))))
        s.play(v.animate.set_value(2), run_time=.5)
        s.wait(1)
        x[fps] = np.array([place(f, "dot")[0] for f in values(s, tmp_path, pld_ir)])[::fps // 8]
    assert np.abs(x[24] - x[120]).max() < .02 and np.abs(x[8] - x[120]).max() < .11
    assert abs(x[24][3] - 1.656) < .01  # as it was at 24 a second when a frame's whole step went to the target's new place


def test_a_stiff_one_is_as_steady_at_few_frames(pld_ir, tmp_path) -> None:  # noqa: F811
    for fps in (12, 24):
        f, s = Rig(joints={"hips": (0, 1), "t1": (-.4, 1.2), "t2": (-.8, 1.3)}, chains={"tail": "hips t1 t2"}, loose={"tail": Spring(40, .02)}), P.Scene(fps=fps)
        s.add(f)
        tip, root = watched(s, f["t2"], f["hips"])
        s.play(f.animate(rate_func=P.linear).shift(5 * P.RIGHT), run_time=.5)
        s.wait(3)
        off = np.array([place(g, tip) - place(g, root) for g in values(s, tmp_path, pld_ir)])
        assert np.abs(off - (-.8, .3)).max() < .1 and np.allclose(off[-1], (-.8, .3), atol=1e-3)


@pytest.mark.parametrize("weight", [0, .15, .45, .5, .6, 1])
def test_a_figure_goes_round_and_its_tail_does_not_whip(weight, pld_ir, tmp_path) -> None:  # noqa: F811
    f, s = Rig(joints={"hips": (0, 0), "t1": (-.4, .1), "t2": (-.8, .1), "t3": (-1.2, 0)}, chains={"tail": "hips t1 t2 t3"},
               loose={"tail": Spring(weight=weight)}), P.Scene(fps=30)
    s.add(f)
    seen = watched(s, *(f[n] for n in ("hips", "t1", "t2", "t3")))
    s.play(P.Rotate(f, -2 * P.TAU, about_point=P.ORIGIN), run_time=4, rate_func=P.linear)  # 6 degrees a frame
    s.wait(4)
    d = np.diff([[place(g, k) for k in seen] for g in values(s, tmp_path, pld_ir)], axis=1)
    turn = np.arctan2(d[..., 1], d[..., 0])
    step = np.abs(np.angle(np.exp(1j * np.diff(turn, axis=0)))) / D
    assert step.max() < (15 if weight == .45 else 11) and (weight < .5 or step[:, 0].max() < 7)
    assert np.allclose(np.angle(np.exp(1j * (turn[-1] - turn[0]))), 0, atol=1e-2)  # it hangs as it did before


def test_a_tail_feels_the_figure_go_through_the_scene(pld_ir, tmp_path) -> None:  # noqa: F811
    f, s = fox(), P.Scene(fps=FPS)
    s.add(f)
    tip = watched(s, f["t3"], f["hips"])
    s.play(f.animate.shift(4 * P.RIGHT), run_time=.6)
    assert np.allclose(f["t3"].get_center(), (2.8, 1.3, 0))
    s.wait(5)
    frames = values(s, tmp_path, pld_ir)
    off = np.array([place(g, tip[0]) - place(g, tip[1]) for g in frames])
    assert np.allclose(off[0], (-1.2, .3)) and np.allclose(off[-1], (-1.2, .3), atol=1e-3)
    assert np.abs(off - off[0]).max() > .15
    long = np.linalg.norm(off, axis=1)
    assert long.max() < np.linalg.norm([.4, .2]) + np.linalg.norm([.4, .1]) + .4 + 1e-6


def test_it_hangs_down_in_the_scene_whichever_way_the_figure_is_turned(pld_ir, tmp_path) -> None:  # noqa: F811
    for flip in (False, True):
        f, s = Rig(joints={"top": (0, 0), "a": (0, -1), "b": (0, -2)}, chains={"rope": "top a b"}, loose={"rope": Spring(weight=1.0, bend=3)}), P.Scene(fps=FPS)
        if flip:
            f.flip()
        f.rotate(70 * D, about_point=P.ORIGIN)
        s.add(f)
        end = watched(s, f["b"])[0]
        s.wait(.5)
        assert np.allclose(place(values(s, tmp_path, pld_ir)[0], end), (0, -2), atol=1e-6), flip


def test_put_elsewhere_at_once_it_is_not_thrown_about(pld_ir, tmp_path) -> None:  # noqa: F811
    f, s = fox(), P.Scene(fps=FPS)
    f.mark({"tuft": (1.9, 1.9)}, on="head", loose=Spring(3, .3))
    s.add(f)
    seen = watched(s, f["t3"], f["tuft"], f["hips"])
    s.wait(.5)
    f.shift(40 * P.RIGHT)
    s.wait(.5)
    p = [np.array([place(g, k) for g in values(s, tmp_path, pld_ir)]) for k in seen]
    assert np.allclose(p[0] - p[2], (-1.2, .3), atol=1e-9) and np.allclose(p[1] - p[2], (1.9, .9), atol=1e-9)
    assert p[2][-1, 0] == 40


def test_a_drawing_bends_by_marks_that_go_with_the_joints(pld_ir, tmp_path) -> None:  # noqa: F811
    f, s = fox(), P.Scene(fps=FPS)
    f.mark({"collar": (1.2, 1.3), "low": (1.2, .8)}, on="chest").mark(hem=(.2, .7), on={"hips": .5, "chest": .5}).mark({"tip": (1.9, 2.0)}, on="head", loose=Spring(3, .4))
    f.add(P.Rectangle(width=1.4, height=.6, key="cloth").move_to((.8, 1, 0)), on=("collar", "low", "hem"))
    s.add(f)
    seen = watched(s, f["hem"], f["collar"], f["tip"], f["chest"], f["head"])
    NOD = f.pose({"head": -40 * D, "back": 20 * D, "hem": (0, -.2)})
    s.play(Act(f, {.5: NOD}, push=0, overlap=0))
    reads = [f[n].get_center()[:2] for n in ("hem", "collar", "tip")]
    s.play(f["hem"].animate.shift(.3 * P.LEFT))
    left = f["hem"].get_center()[:2]
    s.play(f["hem"].animate.reach((.5, .2, 0)))
    s.wait(3)
    frames = values(s, tmp_path, pld_ir)
    at = lambda k, i: place(frames[i], seen[k])  # noqa: E731
    assert np.allclose(at(0, 5), reads[0], atol=1e-6) and np.allclose(at(1, 5), reads[1], atol=1e-6)
    assert np.allclose(left, reads[0] - (.3, 0), atol=1e-6) and np.allclose(at(0, 15), left, atol=1e-6)
    assert np.allclose(at(0, -1), (.5, .2), atol=1e-9)
    assert np.ptp([np.linalg.norm(at(2, k) - at(4, k)) for k in range(6)]) > .01 and np.allclose(at(2, -1), reads[2], atol=1e-4)  # late, and then there
    g = f.copy()
    assert g["hem"].rig is g and np.allclose(g["hem"].get_center(), f["hem"].get_center())


def test_one_frame_is_the_films(pld_ir, tmp_path) -> None:  # noqa: F811
    def scene():
        f, s = fox(flutter=.2), P.Scene(fps=FPS)
        f.mark({"tip": (1.9, 2.0)}, on="head", loose=Spring(3, .4))
        f.add(P.Circle(.3, key="hair").move_to((1.8, 1.9, 0)), on=("head", "tip"))
        s.add(f)
        s.play(f.animate(path_arc=-P.PI / 2).shift(3 * P.RIGHT), Act(f, {.4: f.pose({"back": 30 * D}), 1.0: f.rest}))
        s.wait(1)
        return s

    whole = keys(scene(), tmp_path, pld_ir)
    for k in (0, 3, 9, 14, len(whole) - 1):
        assert keys(scene(), tmp_path, pld_ir, "--frames", f"{k}:{k + 1}", at=k / FPS)[-1] == whole[k], k


def test_what_is_said_wrongly() -> None:
    f = fox()
    with pytest.raises(TypeError, match="tail.*Spring"):
        Rig(joints={"a": (0, 0), "b": (0, 1)}, chains={"tail": "a b"}, loose={"tail": 2})
    with pytest.raises(KeyError, match="tial.*tail"):
        Rig(joints={"a": (0, 0), "b": (0, 1)}, chains={"tail": "a b"}, loose={"tial": Spring()})
    with pytest.raises(ValueError, match="already"):
        f.mark(head=(0, 0), on="hips")
    with pytest.raises(ValueError, match="together 1"):
        f.mark(hem=(0, 0), on={"hips": .5, "chest": .2})
    f.mark(hem=(0, 0), on="hips")
    with pytest.raises(TypeError, match="hem.*out of its place"):
        f.pose({"hem": 3 * D})
    with pytest.raises(TypeError, match="no size"):
        f["hem"].rotate(1)
    with pytest.raises(ValueError, match="frequency"):
        Spring(0)
