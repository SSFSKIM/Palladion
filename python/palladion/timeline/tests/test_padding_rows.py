"""The lens plan's R3 table, pinned at the model (`scenelist`, with no `Transform` class of
the SDK): for each of AD15's acceptance timelines, whether the padding stop
(`Unported("padding")`, `SceneList._padded_edit`) fires on the compile's run of the model
(`run(..., guard=True)`, `_guard`). The row of a target that moves during the play has no
test here: `V5` refuses it before the model runs."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.timeline import scenelist as SL


def _run(scene, timeline):
    """The compile's run of the model; the padding records it made (`_pads`)."""
    SL.run(scene, timeline, guard=True)
    return scene._pads


def _stops(scene, timeline) -> SL.Unported:
    """The padding stop the run reports (`run` carries it as the stop's `unported`)."""
    with pytest.raises(SL.Unmodelled) as e:
        SL.run(scene, timeline, guard=True)
    got = e.value.unported
    assert got is not None and got.kind == "padding", e.value
    return got


def _group(n: int):
    return P.VGroup(*(P.Dot() for _ in range(n)))


def _seq(*animations):
    return SL.Seq(*(SL.Play(a) for a in animations))


def test_chains_of_two_and_three_do_not_stop():
    """As `Sequential` leaves and as `Succession` members, kept sources and replacements:
    each alignment pads the source's list, and no later play edits a list."""
    for n in (2, 3):
        a = _group(2)
        assert _run(SL.SceneList([a]), _seq(*(SL.Transform(a, _group(3 + k)) for k in range(n))))
        a = _group(2)
        _run(SL.SceneList([a]), SL.Seq(SL.Play(SL.Succession(*(SL.Transform(a, _group(3 + k)) for k in range(n))))))
        chain = [_group(2 + k) for k in range(n + 1)]
        assert _run(SL.SceneList([chain[0]]),
                    _seq(*(SL.ReplacementTransform(chain[k], chain[k + 1]) for k in range(n))))


def test_families_that_grow_and_that_shrink_do_not_stop():
    a, b = _group(2), _group(3)
    assert _run(SL.SceneList([a, b]), _seq(SL.Transform(a, _group(4)), SL.Transform(b, _group(1)),
                                           SL.FadeOut(a), SL.FadeOut(b)))


def test_a_source_in_one_plain_group_and_in_two_does_not_stop():
    a = _group(2)
    g = P.VGroup(a, P.Square())
    assert _run(SL.SceneList([g]), _seq(SL.Transform(a, _group(3)), SL.FadeOut(g)))
    a = _group(2)
    g1, g2 = P.VGroup(a, P.Square()), P.VGroup(a, P.Circle())
    assert _run(SL.SceneList([g1, g2]), _seq(SL.Transform(a, _group(3)), SL.FadeOut(g1), SL.FadeOut(g2)))


def test_a_replacement_through_a_group_holding_one_member_of_a_padded_source_stops():
    """R3's case: `a = VGroup(x, y)` aligned with three, then `ReplacementTransform(x, t)`
    with `x` also in `g`: the replacement's search writes into `a`'s padded list. Equal
    counts of matching structure record nothing, and it builds; the same equal counts
    under a `Par` take the fallback record, which holds `a`'s family, and it stops."""
    x, y, w, t = P.Dot(), P.Dot(), P.Square(), P.Triangle()
    a, g = P.VGroup(x, y), P.VGroup(x, w)
    rt = SL.ReplacementTransform(x, t)
    e = _stops(SL.SceneList([a, g]), _seq(SL.Transform(a, _group(3)), rt))
    assert (e.data["owner"], e.data["how"], e.data["fact"]) == (a, "write", "pad"), e.data

    x, y, w, t = P.Dot(), P.Dot(), P.Square(), P.Triangle()
    a, g = P.VGroup(x, y), P.VGroup(x, w)
    scene = SL.SceneList([a, g])
    assert not _run(scene, _seq(SL.Transform(a, _group(2)), SL.ReplacementTransform(x, t)))
    assert scene.submobjects(a) == (t, y) and scene.submobjects(g) == (x, w)  # the first entry holding x

    x, y, w, t = P.Dot(), P.Dot(), P.Square(), P.Triangle()
    a, g = P.VGroup(x, y), P.VGroup(x, w)
    beside = SL.Par(SL.Play(SL.Transform(a, _group(2))), SL.Play(SL.Wait(2)))
    e = _stops(SL.SceneList([a, g]), SL.Seq(beside, SL.Play(SL.ReplacementTransform(x, t))))
    assert (e.data["how"], e.data["fact"]) == ("write", "unknown"), e.data


def test_a_remover_does_not_stop():
    """A removal of the top-level source splits nothing."""
    a = _group(2)
    scene = SL.SceneList([a])
    assert _run(scene, _seq(SL.Transform(a, _group(3), remover=True)))
    assert scene.mobjects == []


def test_a_reversed_rate_does_not_stop():
    """The model's `Transform` carries no rate; a group's reversed clock moves no list edit."""
    a = _group(2)
    group = SL.AnimationGroup(SL.Transform(a, _group(3)), rate_func=lambda u: 1 - u)
    assert _run(SL.SceneList([a]), _seq(group, SL.FadeOut(a)))


@pytest.mark.parametrize("after", ["fade source", "fade owner", "animate source", "indicate source",
                                   "indicate owner"])
def test_a_fade_an_animate_or_an_indicate_after_the_play_does_not_stop(after):
    """A fade of a whole entry splits nothing; an `.animate` (Manim's base `Animation` of
    its subject) and an `Indicate` edit no list. The source is an entry of its own for its
    fade, a member of its owner otherwise."""
    a = _group(2)
    g = P.VGroup(a, P.Square())
    top = after == "fade source"
    then = {"fade source": lambda: SL.FadeOut(a), "fade owner": lambda: SL.FadeOut(g),
            "animate source": lambda: SL.Animation(a), "indicate source": lambda: SL.Indicate(a),
            "indicate owner": lambda: SL.Indicate(g)}[after]()
    assert _run(SL.SceneList([a] if top else [g]), _seq(SL.Transform(a, _group(3)), then))


def test_a_write_of_a_source_whose_family_grew_does_not_stop():
    """The SDK's `Write` is Manim's base `Animation` there, an introducer."""
    a = _group(2)
    assert _run(SL.SceneList([a]), _seq(SL.Transform(a, _group(3)), SL.Animation(a, introducer=True)))


def test_the_loop_idiom_through_a_helper_does_not_stop():
    def morph_through(source, sizes):
        return [SL.Transform(source, _group(n)) for n in sizes]

    a = _group(2)
    assert _run(SL.SceneList([a]), _seq(*morph_through(a, (3, 5, 1)), SL.Indicate(a), SL.FadeOut(a)))
