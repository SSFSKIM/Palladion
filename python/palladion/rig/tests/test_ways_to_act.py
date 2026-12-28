"""An act comes to be in many ways: made where it is played or before that, one of several in a play, as long as its poses take or not, timed by words
or by another thing's edges, told as a list. Whichever it is, it is as long as its last pose says and comes to rest on that, what it holds is held, and all that one pose says is there on one frame."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.drawings import along, changes_at, largest
from palladion.rig.reads import now

from .evaluation import iter_values
from .test_drawn import runs, sheet, shown
from .test_figure import girl, place, values, watched
from .test_gaze import Seen, subject
from .test_head import face

FPS = 24
REST = 2.75  # what comes after an act: time for all of it to have come, a head that goes on coming round to what it looks at last


class Case:
    """Something that acts: two poses of it, and what is seen of it on each frame, in numbers."""

    def __init__(self, kind: str, fps: int = FPS):
        self.s, self.kind = P.Scene(fps=fps), kind
        s = self.s
        if kind == "limb":
            self.it, self.a, self.b = (g := girl()), {"left arm": 1.6, "left elbow": .4}, g.rest
            s.add(g)
            self.at = watched(s, g["left hand"], g["left elbow"])
        elif kind == "hand":
            self.it, self.a, self.b = (g := girl()), {"left hand": {"at": (1.6, 2.6)}}, {"left hand": {"at": (.4, 2.2)}}
            s.add(g)
            self.at = watched(s, g["left hand"])
        elif kind.startswith("holding"):  # takes a thing, and carries it on or puts it down
            cup, self.it = P.Square(.2, key="cup").move_to((1.6, 2.6, 0)), (g := girl())
            self.a, self.b = {"left hand": {"at": cup, "holds": cup}}, {"left hand": {"at": (.6, 2.2)} | ({"holds": None} if kind == "holding once" else {})}
            s.add(g, cup, P.Dot(key="on the cup").move_to(cup.live.get_center()))
            self.at = [*watched(s, g["left hand"]), "on the cup"]
        elif kind == "round":  # closes on what goes along with it
            self.it = (g := girl())
            rope = P.Line((1.5, 4, 0), g["left hand"].live.get_center(), key="rope")
            self.a, self.b = {"left hand": {"at": (1.6, 2.6), "round": rope}}, {"left hand": {"at": (1.3, 2.2), "round": None}}
            s.add(rope, g)
            self.at = watched(s, g["left hand"])
        elif kind == "face":
            self.it, self.a, self.b = (f := face()), {"surprised": 1, "nod": .1}, f.rest
            s.add(f)
            Seen(s, f)
            s.add(P.Dot(key="mouth").move_to(f["mouth"].live.get_center()))
            self.at = ["pupil", "open", "mouth"]
        elif kind.startswith("gaze"):
            (self.it, f) = subject(kind.partition(" ")[2] or "face")
            clock, bird = (P.Dot().move_to(f.get_center() + d) for d in (2 * P.RIGHT, 3 * P.LEFT + P.UP))
            self.a, self.b = {"gaze": {"at": clock, "head": .5}}, {"gaze": {"at": bird, "head": .5}}
            s.add(self.it, clock, bird)
            Seen(s, f)
            self.at = ["pupil", "open"]
        elif kind == "row":
            self.it, self.a, self.b = sheet(), 3, 1
            s.add(self.it)
        else:
            self.it, self.a, self.b = (v := P.ValueTracker(0)), 1, .25
            s.add(P.Dot(key="v").move_to((v.value, 0, 0)))
            self.at = ["v"]

    def film(self, tmp, pld_ir) -> np.ndarray:  # noqa: F811
        """What is seen: frames x numbers, until all has come to rest."""
        if self.s._timeline is None:
            self.s.wait(REST)
        if self.kind == "row":
            return np.array(shown(self.s, self.it, tmp, pld_ir), float)[:, None]
        rows = values(self.s, tmp, pld_ir)
        return np.array([np.concatenate([place(r, k) for k in self.at]) for r in rows])


def where_played(c, act):
    c.s.play(act(c.a))
    c.s.play(act(c.b))


def ahead(c, act):
    second = act(c.b)
    c.s.play(act(c.a))
    c.s.play(second)


def both_first(c, act):
    first, second = act(c.a), act(c.b)
    c.s.play(first)
    c.s.play(second)


def in_a_succession(c, act):
    c.s.play(P.Succession(act(c.a), act(c.b)))


def in_a_group(c, act):
    c.s.play(P.AnimationGroup(act(c.a), act(c.b), lag_ratio=1), P.Wait(.1))


def in_a_sequence(c, act):
    c.s.play(P.Sequential(act(c.a), act(c.b)))


def in_a_sequence_beside(c, act):
    c.s.play(P.Parallel(P.Sequential(act(c.a), act(c.b)), P.Wait(.1)))


def in_a_timeline(c, act):
    c.s.timeline = P.Sequential(act(c.a), act(c.b), P.Wait(REST))


def twice(c, act):
    first, second = act(c.a), act(c.b)
    for a in (second, first, second):
        c.s.play(a)


WAYS = (ahead, both_first, in_a_succession, in_a_group, in_a_sequence, in_a_sequence_beside, in_a_timeline, twice)
KINDS = ("limb", "hand", "holding", "holding once", "round", "face", "gaze", "gaze views", "gaze figure", "row", "value")


_ENDS: dict = {}


@pytest.fixture
def ends(kind, tmp_path_factory, pld_ir) -> np.ndarray:  # noqa: F811
    """What is seen where every act is made on the line that plays it."""
    if kind not in _ENDS:
        c = Case(kind)
        where_played(c, lambda p: P.Act(c.it, {.5: p}))
        _ENDS[kind] = c.film(tmp_path_factory.mktemp("ends"), pld_ir)
    return _ENDS[kind]


@pytest.mark.parametrize("way", WAYS, ids=lambda w: w.__name__)
@pytest.mark.parametrize("kind", KINDS)
def test_it_comes_to_rest_on_its_last_pose(kind, way, ends, pld_ir, tmp_path) -> None:  # noqa: F811
    """And it is over at that: what comes to rest after it holds up nothing."""
    assert len(ends) == round((.5 + .5 + REST) * FPS) + 1
    for i, how in enumerate(({}, {"run_time": .8})):
        c = Case(kind)
        way(c, lambda p, it=c.it, how=how: P.Act(it, {.5: p}, **how))
        (at := tmp_path / str(i)).mkdir()
        film = c.film(at, pld_ir)
        assert np.allclose(film[-1], ends[-1], atol=1e-5), how
        assert np.ptp(film, axis=0).max() > .05  # and it went there
        if not how and way in (ahead, both_first, in_a_sequence):  # it lasts as long as where it is played
            assert len(film) == len(ends)
            assert np.allclose(film, ends, atol=1e-5)


@pytest.mark.parametrize("kind", KINDS)
def test_an_act_timed_by_other_things_ends_on_its_last_pose(kind, ends, pld_ir, tmp_path) -> None:  # noqa: F811
    """Two moments of one thing's edge, near and far, and two that the script can't tell apart."""
    for i, (near, apart) in enumerate(((.1, "one"), (1.5, "one"), (.1, "two"))):
        c, a, b = Case(kind), P.Wait(.3), P.Wait(.3 + near)
        first, second = a.end, a.end + near if apart == "one" else b.end
        c.s.play(a, b, P.Act(c.it, {first: c.a, second: c.b}))
        (at := tmp_path / str(i)).mkdir()
        assert np.allclose(c.film(at, pld_ir)[-1], ends[-1], atol=1e-5), (near, apart)


@pytest.mark.memory
@pytest.mark.parametrize("by", ["words", "one edge", "two edges"])
def test_an_act_on_words_is_over_at_the_last_and_all_that_has_begun_comes(by, pld_ir, tmp_path) -> None:  # noqa: F811
    """A look at one word takes longer than a mouth at the next, and is not cut off by the end of that; what is played after the act begins with it."""
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store

    def film(later: float):
        (it, f), s = subject("face"), P.Scene(fps=50)
        s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", fake_store(tmp_path / f"blobs {later}")
        clock, voice = P.Dot().move_to(f.get_center() + 2 * P.RIGHT), s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
        s.add(it, clock, after := P.Dot(key="after"))
        seen, a, b = Seen(s, f), P.Wait(.4), P.Wait(.4 + later)
        first, second = {"words": (w := voice.cue("curve", 1), w + later), "one edge": (a.end, a.end + later), "two edges": (a.end, b.end)}[by]
        s.play(voice, a, b, P.Sequential(P.Act(it, {first: {"gaze": {"at": clock, "head": 1}}, second: {"mouth": "oh"}}), after.animate(run_time=.5).shift(P.UP)))
        s.wait(REST)
        (to := tmp_path / str(later)).mkdir()
        rows = iter_values(s, to, pld_ir)
        eye, lids, next_ = np.array([[place(r, k) for k in (seen.eye, "open", "after")] for r in rows]).transpose(1, 0, 2)
        return eye[:, 0] - eye[0, 0], lids[:, 0], int(np.flatnonzero(next_[:, 1])[0])

    (far, open_, _), (near, lids, after) = film(2.0), film(.1)
    assert far[-1] > .02 and near[-1] == pytest.approx(far[-1], abs=1e-6) and lids[-1] == pytest.approx(open_[-1], abs=1e-6)
    comes, sets_out = (np.flatnonzero(np.abs(near - near[k]) > 1e-3 * far[-1])[k] for k in (-1, 0))
    assert sets_out < after < comes, (sets_out, after, comes)


@pytest.mark.parametrize("kind", [k for k in KINDS if not k.startswith("holding")])  # what a hand has put down lies there when the pose comes again
def test_a_list_holds_each_pose_and_changes_on_one_frame(kind, pld_ir, tmp_path) -> None:  # noqa: F811
    """All that is seen of a pose is there on its frame and stands until the next, the last one of a list until the next moment, which changes at once too."""
    for i, (say, at) in enumerate(((lambda a, b: [a, (b, 4), a, (b, 6)], (0, 2, 6, 8)), (lambda a, b: {.25: [a, (b, 4)], 1: a}, (6, 8, 24)),
                                   (lambda a, b: {0: [(a, 12)], 1: b, 1.5: [a]}, (0, 24, 36)))):
        c = Case(kind)
        c.s.play(P.Act(c.it, say(c.a, c.b)))
        c.s.wait(.5)
        (to := tmp_path / str(i)).mkdir()
        film = c.film(to, pld_ir)
        changes = np.flatnonzero(np.abs(np.diff(film, axis=0)).max(1) > 1e-7) + 1
        assert changes.tolist() == [k for k in at if k], i


def test_the_end_of_a_list_stands_though_the_next_moment_is_of_something_else(pld_ir, tmp_path) -> None:  # noqa: F811
    c = Case("limb")
    c.s.play(P.Act(c.it, {0: [{"left arm": 1.0}], .5: {"right arm": 1.0}, 1: {"left arm": 0.0}, 1.5: c.it.rest}, push=0, overlap=0))
    film = c.film(tmp_path, pld_ir)
    assert np.ptp(film[:13], axis=0).max() < 1e-7 and np.ptp(film[12:25], axis=0).max() > .3
    c = Case("row")
    c.s.play(P.Act(c.it, {.5: [2, 3], 1.25: 5}))
    assert runs(shown(c.s, c.it, tmp_path, pld_ir)) == [(0, 12), (2, 2), (3, 16), (5, 1)]
    c = Case("row")
    c.s.play(P.Act(c.it, {0: [(1, 4)], (.75, 1): 5}))  # told when it begins, it goes from there
    them = runs(shown(c.s, c.it, tmp_path, pld_ir))
    assert them[0][0] == 1 and 18 <= them[0][1] < 23 and them[1][0] in (2, 3) and them[-1][0] == 5


@pytest.mark.parametrize("places", [(0, 1, 2, 3), (0, .4, 1.57), (0, .4, 1), (0, .1, .8, .9, 3), (-1, 2)])
def test_a_row_changes_drawings_where_the_next_comes_to_weigh_more(places) -> None:
    x = np.linspace(places[0] - .3, places[-1] + .3, 3001)
    most = np.array([now([largest(along(float(v), places))], "which")[0] for v in x[::10]])
    assert np.array_equal(np.searchsorted(changes_at(places), x[::10]), most)
    if len(places) == 3 and places[-1] == 1.57:
        assert changes_at(places)[1] == pytest.approx(1.16, abs=.005)


def test_a_hand_held_by_two_poses_leaves_as_it_did(pld_ir, tmp_path) -> None:  # noqa: F811
    """Where two poses say that a hand stands, its arcs about that are as flat as ever; where `within` or a moment's beginning has it wait, they are whole."""
    from palladion.rig.pose import act

    g = girl()
    a, b, c = (g.pose({"left hand": {"at": p}}) for p in ((1.6, 2.6), (-.2, 3.0), (1.2, 1.4)))
    start, about = g._starts([a]), {"left hand": g._round("left hand")}
    plain, told = act({.5: a, 1: a, 1.5: b}, start, about=about), act({.5: a, 1.5: b}, start, about=about, begins={1.5: 1.0})
    way = "left hand", "at y"
    (flat, _), (whole, there) = (w.much[-2:] for w in (plain[way], told[way]))
    assert plain[way].times[-2] == told[way].times[-2] == 1 and flat == 0 < whole == there
