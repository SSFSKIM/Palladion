"""The drawing of a body goes with the limbs it carries: from the side an armhole stays round its arm, and the waist takes up the rest."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.rig.figure import Limb, Rig
from palladion.rig.skeleton import HIPS, SHOULDERS
from palladion.rig.walk import Walk

JOINTS = {"hips": (0, .54), "chest": (0, .73), "neck": (0, .9), "head": (.01, .98), "shoulder": (.004, .855), "elbow": (0, .69), "hand": (.01, .56),
          "hip": (0, .52), "knee": (-.01, .32), "foot": (-.025, .06), "toe": (.05, .03), "knot": (0, .62), "end": (-.05, .4)}
CHAINS = {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot toe", "sash": "hips knot end"}
OUTLINE = [(-.10, .95), (.08, .95), (.10, .8), (.09, .62), (.17, .33), (-.18, .33), (-.10, .62), (-.11, .8)]


def boy(profile="right") -> Rig:
    return Rig(joints=JOINTS, chains=CHAINS, sides=("arm", "leg"), profile=profile)


def dressed(profile="right", **kw) -> tuple[Rig, dict]:
    """A boy, and small pieces of cloth on his body at places one can ask for."""
    b = boy(profile)
    b.add(P.Polygon(*((x, y, 0) for x, y in OUTLINE), fill_opacity=1), on="body")
    out = {}
    for name, (x, y) in {"armhole": JOINTS["shoulder"], "front of it": (.05, .855), "front edge": (.102, .82), "back edge": (-.112, .82), "waist": (0, .68), "belt": JOINTS["knot"],
                         "hip": JOINTS["hip"]}.items():
        out[name] = P.Dot((x, y, 0), radius=.0005)
        b.add(out[name], on="body")
    return b, out


def went(b: Rig, cloth: dict, pose: dict) -> dict:
    was = {n: d.get_center()[:2] for n, d in cloth.items()}
    b.set_pose(pose)
    return {n: d.get_center()[:2] - was[n] for n, d in cloth.items()}


@pytest.mark.parametrize("profile", ["right", "left"])
@pytest.mark.parametrize("twist", [.5, -.5])
def test_the_armhole_goes_with_the_near_shoulder(profile: str, twist: float) -> None:
    b, cloth = dressed(profile)
    near = "right" if profile == "right" else "left"
    before = b[f"{near} shoulder"].get_center()[:2]
    by = went(b, cloth, {"chest": {"twist": twist}})
    way = b[f"{near} shoulder"].get_center()[:2] - before
    # Its left shoulder comes forward by a positive twist, and the near one is the right one of a boy who looks to the right.
    assert way[0] * twist < 0 and abs(way[0]) == pytest.approx(SHOULDERS * b.limbs.leg * math.sin(.5), rel=1e-6)
    assert np.allclose(by["armhole"], way, atol=2e-5)
    assert 0 < by["front of it"][0] / way[0] < .9
    for edge, side in (("front edge", 1), ("back edge", -1)):  # what goes round the edge isn't seen to; the body is a little wider
        assert abs(by[edge][0]) < .3 * abs(way[0])
    assert by["front edge"][0] - by["back edge"][0] > 0
    assert abs(by["hip"][0]) < 1e-6 and 0 < by["waist"][0] / way[0] < 1


def test_the_hips_turn_by_themselves_and_the_belt_and_its_knot_go_with_the_cloth() -> None:
    b, cloth = dressed()
    knot = b["knot"].get_center()[:2]
    by = went(b, cloth, {"chest": {"twist": .6}, "hips": {"twist": -.6}})
    assert by["hip"][0] == pytest.approx(HIPS * b.limbs.leg * math.sin(.6), abs=2e-5) and by["armhole"][0] < 0
    assert np.allclose(b["knot"].get_center()[:2] - knot, by["belt"], atol=2e-4)


def test_a_shrug_and_a_raised_arm_take_the_cloth_up() -> None:
    b, cloth = dressed()
    by = went(b, cloth, {"right shoulder": {"shift": (0, .02)}})
    assert np.allclose(by["armhole"], (0, .02), atol=1e-5) and abs(by["hip"][1]) < 1e-6


def test_a_body_that_faces_us_goes_with_both_its_shoulders() -> None:
    g = Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8), "shoulder": (.4, 3.0), "elbow": (.8, 2.4), "hand": (.95, 1.7),
                    "hip": (.2, 1.8), "knee": (.24, 1.0), "foot": (.22, .12)},
            chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))
    g.add(Limb(width=(.85, .75, .3)), on="body")
    seams = {"left": P.Dot((.4, 3.0, 0), radius=.001), "right": P.Dot((-.4, 3.0, 0), radius=.001), "middle": P.Dot((0, 3.0, 0), radius=.001)}
    g.add(*seams.values(), on="body")
    by = went(g, seams, {"chest": {"twist": .8}})
    assert by["left"][0] < 0 < by["right"][0] and by["left"][0] == pytest.approx(-by["right"][0], abs=1e-4)
    assert by["middle"][0] < -.05  # its left side comes to us, and it looks to its right
    assert g["left shoulder"].get_center()[0] == pytest.approx(.4 + by["left"][0], abs=1e-3)
    for side in ("left", "right"):
        assert by[side][0] ** 2 < .1 ** 2


def test_a_pose_says_the_twist_of_a_joint_or_of_the_back() -> None:
    b = boy()
    assert b.pose({"body": {"twist": .4}}) == b.pose({"chest": {"twist": .4}})
    assert dict(b.pose({"chest": {"twist": .4}, "hips": {"twist": .1}}).mirrored()) == dict(b.pose({"chest": {"twist": -.4}, "hips": {"twist": -.1}}))
    assert b.rest["chest", "twist"] == 0 and ("head", "twist") not in b.rest
    with pytest.raises(ValueError, match="'head': what carries two arms or two legs is twisted.*'hips', 'chest', 'body'"):
        b.pose({"head": {"twist": .4}})
    b.set_pose({"chest": {"twist": .4}})
    b.set_pose(b.rest)
    assert np.allclose(b["right shoulder"].get_center()[:2], JOINTS["shoulder"])


def test_toes_bend_at_the_last_joint_and_stay_on_the_ground() -> None:
    b = boy()
    foot = P.Polygon((-.05, .06, 0), (-.05, 0, 0), (.05, 0, 0), (.12, 0, 0), (.12, .03, 0), (0, .07, 0), fill_opacity=1)
    tip = P.Dot((.12, .0, 0), radius=.0002)
    b.add(foot, tip, on="right leg")
    b.set_pose({"right toe": .5})
    assert tip.get_center()[1] > .02 and abs(foot.get_critical_point(P.DL)[1]) < .002
    walk, low = Walk(b.skeleton, 3.0, "happy", sole=(sole := P.rig.walk.Sole(.06, .03, .075))), 0.0  # noqa: F841
    for q in np.linspace(0, walk.end, 200):
        p = walk.of.placed(walk.moves(q, m=np), np)
        for side in ("left", "right"):
            t = p[f"{side} toe"]
            low = min(low, t.y + math.sin(t.turn) * .07 - math.cos(t.turn) * .03)
    assert low > -.006


def test_all_that_lies_on_a_limb_bends_at_its_last_joint_with_it() -> None:
    """A nail on a foot, whichever comes first: the foot's drawing goes on past the last joint, and what bends there is the way they share."""
    foot = lambda: P.Polygon((-.05, .06, 0), (-.05, 0, 0), (.05, 0, 0), (.12, 0, 0), (.12, .03, 0), (0, .07, 0), fill_opacity=1)  # noqa: E731
    seen = []
    for first in (True, False):
        b, nail, shin = boy(), P.Dot((.11, .02, 0), radius=.002), P.Dot((-.01, .3, 0), radius=.02)
        for part in (nail, shin, foot()) if first else (foot(), shin, nail):
            b.add(part, on="right leg")
        assert len({h.node.bent.how for h in b.get_family() if getattr(h.node, "bent", None) is not None}) == 1
        b.set_pose({"right toe": .5, "right knee": -.6})
        seen.append(nail.get_center()[:2])
    assert np.allclose(*seen, atol=1e-6)


def test_a_foot_that_ends_at_its_ball_walks() -> None:
    row = Walk(boy().skeleton, 2.0, "happy", sole=P.rig.walk.Sole(.06, .03, 0)).rows(np.linspace(0, 3, 50))
    assert all(np.isfinite(v).all() for v in row.values())


def test_the_two_arms_of_a_walk_are_not_one_another_s_mirror() -> None:
    walk = Walk(boy().skeleton, 4.0, "usual")
    row = walk.rows(np.linspace(1, walk.steps - 1, 400))
    left, right = np.ptp(row["left arm"]), np.ptp(row["right arm"])
    assert 1.05 < left / right < 1.3 and np.ptp(row["left elbow"]) < np.ptp(row["right elbow"])
    even = Walk(boy().skeleton, 4.0, P.GAITS["usual"].but(uneven=0.0) if hasattr(P, "GAITS") else P.rig.walk.USUAL.but(uneven=0.0))
    row = even.rows(np.linspace(1, even.steps - 1, 400))
    assert np.ptp(row["left arm"]) == pytest.approx(np.ptp(row["right arm"]), rel=1e-3)
