"""Choose against the sweep, not just the endpoints; revisit on the solved clock."""

import json

import numpy as np
import pytest

import palladion as P
from palladion import runner
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401


def square(key):
    return P.Square(side_length=.4, stroke_width=0, fill_opacity=1, key=key)


def setup(height):
    scene = P.Scene(fps=30)
    obstacle = square("train")
    obstacle.node.translation = (-3., height, 0.)
    label = P.avoid(square("sign"), obstacle, candidates=[(.5, .7), (.5, -.7)], clearance=.1)
    scene.add(obstacle, label)
    return scene, obstacle, label


@pytest.mark.parametrize("play", [False, True])
@pytest.mark.parametrize("track", [.7, -.7])
def test_a_crossing_only_midway_changes_the_initial_slot_not_the_return(track, play, release, pld_ir, tmp_path):
    scene, obstacle, label = setup(track)
    move = obstacle.animate(run_time=1, rate_func=P.linear).shift((6., 0., 0.))
    slide = P.Rechoose(label, run_time=.6, rate_func=lambda p: p*p, key="return")
    if play:
        scene.play(move)
        scene.play(slide)
        scene.wait(.2)
    else:
        scene.timeline = P.Sequential(move, slide, P.Wait(.2))

    ev = _run(scene, tmp_path, pld_ir)
    assert ev.spans["return"] == (30, 48)
    for f in range(55):
        p = min(1., max(0., (f - 30)/18))
        expected = .7 if track < 0 else -.7 + 1.4*p*p
        center = ev.points("sign", f).mean(0)
        np.testing.assert_allclose(center, [.5, expected, 0.], atol=1.e-6)
        other = ev.points("train", f).mean(0)
        assert max(abs(center - other)) >= .5 - 1.e-6
    # Another hand-over must not accumulate poses on the scene.
    assert scene.to_wire() == scene.to_wire()


def test_a_spring_is_not_a_proven_sweep(release, tmp_path):
    scene, obstacle, _ = setup(.7)
    scene.timeline = P.SpringTo(obstacle, (3., .7, 0.), stiffness=40, damping=6, run_time=1)
    out = tmp_path / "out"
    assert runner.run(scene, ["--build", "--out", str(out)], script=tmp_path / "sample.py") != runner.EXIT_OK
    report = json.loads((out / "report.json").read_text())
    assert any(d["code"] == "BAKE_INPUT_UNAVAILABLE" and
               all(word in d["message"] for word in ("Spring", "train", "sign"))
               for job in report["jobs"] for d in job["diagnostics"]), report


def test_an_updater_may_not_move_a_label_from_the_start_of_the_score():
    from palladion.ir.diagnostics import DiagnosticError

    scene, obstacle, label = setup(.7)
    before = label.node.avoid

    def rewrite(m, dt):
        P.avoid(label, obstacle, candidates=[(0, 2)], clearance=.1)
        m.shift(P.RIGHT * dt)

    dot = P.Dot()
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
        dot.add_updater(rewrite)
        scene.add(dot)
        scene.timeline = P.Wait(.2)
        scene.to_wire()
    assert label.node.avoid is before


def test_missing_candidates_cannot_clear_a_declared_placement():
    _, obstacle, label = setup(.7)
    with pytest.raises(ValueError, match="candidate"):
        P.avoid(label, obstacle, candidates=None, clearance=.1)
    P.Rechoose(label)
