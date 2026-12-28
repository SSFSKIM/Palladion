"""How what flies uses its wings (`figures/wingbeats.py`)."""
import numpy as np
import pytest

import palladion as P
from palladion.figures import wingbeats as W
from palladion_materializer import bodies, standin_figures

T = np.linspace(0, 8, 961)


def flown(hard=.43, slow=0.0, much=1.0, hurry=1.0, each=.25, bounds=False, seed=(1, 1), **more):
    whole = lambda v: np.broadcast_to(np.asarray(v, float), T.shape)  # noqa: E731
    return W.beats(T, whole(hard), whole(slow), whole(much), whole(hurry), each, bounds, seed, **more)


def test_it_works_hardest_slow_and_climbing_and_not_at_all_sinking():
    level, slow, fast, climbs, sinks = (float(W.effort(*map(np.array, v))) for v in ((1.0, 0, 0), (.4, 0, 0), (1.8, 0, 0), (.9, .3, 0), (1.1, -.25, 0)))
    assert sinks < .1 < .35 < level < .5 < min(slow, fast, climbs) and climbs > .9
    assert W.effort(np.array(.4), np.array(-.2), np.array(-.4)) > .9  # as it comes to a stand it beats against its way


def test_harder_beats_are_deeper_and_quicker_and_none_is_like_the_last():
    cruise, climb = flown(.43), flown(1.1, 1.0)
    down = lambda B: B.kind == 0  # noqa: E731
    long = lambda B: (B.ends - B.begins)[down(B)]  # noqa: E731
    depth = lambda B: (B.high - B.low)[down(B)]  # noqa: E731
    assert depth(climb).mean() > 1.3 * depth(cruise).mean() and down(climb).sum() > 1.5 * down(cruise).sum()
    assert (cruise.kind == 3).sum() > 2 and not (climb.kind[:-1] == 3).any()  # it glides where it has power to spare
    assert np.ptp(depth(climb)) > .05 and np.ptp(long(cruise)) > .01
    up = (climb.ends - climb.begins)[climb.kind == 1]
    assert long(climb).mean() > 1.4 * up.mean()  # slow, the way down takes longer
    for B in (cruise, climb):  # one piece goes on where the other ends
        assert np.allclose(B.begins[1:], B.ends[:-1]) and np.allclose(B.high[1:], B.low[:-1])
    again, other = flown(.43), flown(.43, seed=(1, 2))
    assert all(np.array_equal(getattr(cruise, k), getattr(again, k)) for k in ("begins", "high", "low")) and len(other.begins) + other.begins.sum() != len(cruise.begins) + cruise.begins.sum()


def test_let_down_on_still_wings_and_with_no_beat_where_none_is_asked():
    still, sinks = flown(much=0.0), flown(.05)
    assert set(still.kind) == {3} and 0 < (sinks.kind == 0).sum() < 14
    small = flown(bounds=True)
    assert (small.shut > 0).any() and not (flown().shut > 0).any()


def dove(**card):
    form = {"extent": ["0.72", "0.4", "0.3"], "exact": "x", "origin": "ground", "front": "-y", "card": "songbird", "parts": [{"name": "it"}], "limits": {"triangles": 60000, "picture": 1024}, "wings": 2, "lands": False}
    from palladion.assets.figures import _made

    said = standin_figures.card(form)
    said["goes"] = {**said["goes"], **card}
    return P.Figure(str(_made("dove", standin_figures.figure(form), said, 1, {}, "dove")))


def lies(F, way, *bones):
    rows, n = {("walk", k): v for k, v in way.rows.items() if k[0] != "place"}, len(way.t)
    S = F.rig(F.said(rows, n, looks=False), n)
    return [S.matrix(b) for b in bones]


def beat_alone(v, way):
    """What of a row goes as fast as the wings beat."""
    from palladion.figures.walking import _blurred

    return v - _blurred(v, .5 * way.wings.each / way.t[1])


def test_a_wing_is_folded_as_it_comes_up_and_the_body_goes_with_the_stroke_under_a_still_head():
    bird = dove()
    way = P.Walk(bird, to=(0, -5, 2.0), through=[(0, -.5, 0)])._way
    k = np.searchsorted(way.wings.beats.begins, way.t, "right") - 1
    kind, busy = way.wings.beats.kind[k], (way.t > .6) & (way.t < way.t[-1] - .8)
    drawn, turned = way.rows["word", "wings drawn"], way.rows["word", "wings turned"]
    assert drawn[(kind == 1) & busy].max() > .5 > .2 > drawn[(kind == 0) & busy].max()
    assert turned[(kind == 0) & busy].mean() > .1 > -.1 > turned[(kind == 1) & busy].mean()  # its front edge leads down, and goes up first
    M = lies(bird.plain, way, "left wing 2", "head", "hips")
    tip = lies(bird.plain, way, "left wing 5")[0]
    out = (tip[:, 0, 3] - M[0][:, 0, 3])
    assert out[(kind == 1) & busy].min() < .75 * out[(kind == 0) & busy].max()
    z = way.wings.heave
    v = np.gradient(z, way.t)
    begins, ends = (way.wings.beats.begins, way.wings.beats.ends)
    rises = [np.interp(b, way.t, v) - np.interp(a, way.t, v) for a, b, kind_ in zip(begins, ends, way.wings.beats.kind) if kind_ == 0 and .6 < a < b < way.t[-1] - .8]
    assert len(rises) > 3 and min(rises) > 0  # each stroke down throws it up
    head, hips = (np.std(beat_alone(m[:, 2, 3], way)[busy]) for m in M[1:])
    assert head < .75 * hips


def test_an_author_turns_it_up_and_down_and_an_even_beat_stays_for_who_asks():
    bird = dove()
    go = lambda f=bird, **how: P.Walk(f.copy(), to=(0, -5, .1), **how)._way  # noqa: E731
    depth = lambda way: np.ptp(way.rows["word", "flaps"])  # noqa: E731
    assert depth(go(much=.5)) < .8 * depth(go()) < .8 * depth(go(much=1.5)) and depth(go(much=0)) < .2
    old = go(dove(strokes=False))
    assert old.wings is None and set(k for k in old.rows if k[0] == "word") <= {("word", "flaps"), ("word", "wings bent")}
    with pytest.raises(KeyError, match="span, weight"):
        go(dove(strokes={"wide": 2}))


def test_two_that_set_out_side_by_side_do_not_beat_as_one_and_one_flight_goes_on_in_the_next():
    bird = dove().shift((0, 0, 2))
    other = bird.copy().shift((1, 0, 0))
    a, b = (P.Walk(f, by=5)._way for f in (bird, other))
    n = min(len(a.t), len(b.t))
    assert np.abs(a.rows["word", "flaps"][:n] - b.rows["word", "flaps"][:n]).max() > .3
    assert np.linalg.norm([np.gradient(a.rows["place", k], a.t)[0] for k in "xyz"]) > .5 * a.pace  # it is on its way as the shot begins
    after = P.Walk(bird, by=3)._way
    for n in {*a.rows, *after.rows}:
        if n[0] != "place":
            assert abs(a.rows.get(n, [0.0])[-1] - after.rows.get(n, [0.0])[0]) < .06, n


@pytest.mark.parametrize("across", [0, 2])
def test_a_climb_runs_into_a_descent_without_a_jump_or_a_stop(across):
    bird = dove()
    climb = P.Walk(bird, to=(0, -3, 3))
    descent = P.Walk(bird, to=(across, -6, 0))
    assert np.allclose(climb.stands(climb.seconds)[1], descent.stands(0)[1])
    for walk, end, sign in ((climb, -1, 1), (descent, 0, -1)):
        way = walk._way
        assert np.linalg.norm([np.gradient(way.rows["place", k], way.t)[end] for k in "xyz"]) > .5 * way.pace
        assert (sign * way.rows["hips", "nod"]).max() > .3
        for part in ("hips", "head"):
            for angle in ("nod", "tilt"):
                row = way.rows.get((part, angle), 0 * way.t)
                assert abs(row[end]) < 1e-6 and abs(np.diff(row)[end]) < .02, (part, angle)


def test_a_tiny_flight_needs_no_great_blur(monkeypatch):
    from palladion.figures import walking

    blur = walking._blurred

    def bounded(v, wide):
        assert wide < 100 * len(v)  # fail before allocating millions of samples for a handful of moments
        return blur(v, wide)

    bird = dove()
    monkeypatch.setattr(walking, "_blurred", bounded)
    way = P.Walk(bird, to=(0, 0, 1.1e-6))._way
    assert way.far[0][2] == pytest.approx(1.1e-6)
    assert all(np.isfinite(v).all() for v in way.rows.values())


def test_a_large_one_is_slow_about_it_and_a_card_grows_with_its_bird():
    spots = lambda span: {"left wing's tip": (span / 2, 0, 0), "right wing's tip": (-span / 2, 0, 0)}  # noqa: E731
    bones = {"hips": (None, (0, 0, 0)), "head": ("hips", (0, -.1, 0)), **{f"{s} wing {k}": ("hips", (0, 0, 0)) for s in ("left", "right") for k in range(1, 6)}}
    how = standin_figures.SHUT["bird"]
    small, large = (bodies.card("bird", bones, spots(v), how)["goes"] for v in (.25, 2.0))
    assert large["beats"]["flaps"]["seconds"] > 3 * small["beats"]["flaps"]["seconds"] and large["strokes"]["weight"] > 100 * small["strokes"]["weight"]
    stout = bodies.card("bird", bones, spots(2.0), {**how, "volume": .08})["goes"]
    assert stout["strokes"]["weight"] > large["strokes"]["weight"] and stout["beats"]["flaps"]["seconds"] < large["beats"]["flaps"]["seconds"]
    twice = bodies.scaled({"goes": large}, 2)["goes"]
    assert twice["strokes"]["span"] == pytest.approx(4.0) and twice["strokes"]["weight"] == pytest.approx(8 * large["strokes"]["weight"], rel=.01)
