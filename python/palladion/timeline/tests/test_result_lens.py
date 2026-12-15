"""A handle at an item, before any geometry is baked. AD15 has two clocks:
results at finish, writes into a plain owner's list at play clean-up.
"""

from __future__ import annotations

import pytest

import palladion as P
from palladion.morph import family
from palladion.timeline import Sequential, Scene
from palladion.timeline.animation import Animation
from palladion.timeline.compile import Compiler


class Give(Animation):
    """A result producer without a morph bake. Use real alignment and distinct path
    nodes so the reader can distinguish padding copies from their originals."""

    def __init__(self, source, target):
        super().__init__(source)
        self._result_source = source
        self.target = target

    def give(self, lens):
        from palladion.timeline.lens import ResultRecord

        source = family.tree(lens.view(self, self.mobject))
        target = family.tree(lens.view(self, self.target))
        pairs = family.align(source, target, "Give")
        nodes = tuple(P.Dot().node for _ in pairs)
        lens.give(self, source, [ResultRecord(self, i, n) for i, n in enumerate(nodes)])
        return nodes


def lens_for(*added, timeline):
    scene = Scene(fps=30)
    scene.add(*added)
    scene.timeline = timeline
    return Compiler(scene).lens


@pytest.mark.parametrize("sequence", [Sequential, P.Succession])
def test_a_later_link_aligns_the_tree_the_first_left_not_either_authored_end(sequence):
    a, b, c = P.Circle(), P.VGroup(P.Dot(), P.Square(), P.Triangle()), P.Square()
    t, u, read = Give(a, b), Give(a, c), P.FadeOut(a)
    lens = lens_for(a, timeline=sequence(t, u, read))
    assert lens.at(t, a).nodes == (a.node,)
    first = t.give(lens)
    assert len(first) == 3
    assert lens.at(u, a).nodes == first
    second = u.give(lens)
    assert len(second) == 3  # the now shorter target pads, not the source
    assert lens.at(read, a).nodes == second
    assert lens.at(read, c).nodes == (c.node,)
    assert lens.at(u, a).nodes == first  # a later plan has not rewritten history
    assert a.family_nodes() == [a.node]


def test_an_empty_source_gains_a_drawable_everywhere_its_handle_is_held():
    source, x, y = P.VGroup(), P.Circle(), P.Square()
    left, right = P.VGroup(source, x), P.VGroup(y, source)
    play, fade = Give(source, P.Triangle()), P.FadeOut(left)
    lens = lens_for(left, right, timeline=Sequential(play, fade))
    result, = play.give(lens)
    assert lens.at(fade, left).nodes == (result, x.node)
    assert lens.at(fade, right).nodes == (y.node, result)
    assert not source.submobjects


def test_a_whole_entry_of_another_group_follows_its_member_across_padding():
    x, y = P.Dot(), P.Circle()
    source, other = P.VGroup(x, y), P.VGroup(y)
    play = Give(source, P.VGroup(P.Square(), P.Dot(), P.Triangle()))
    fade = P.FadeOut(other)
    lens = lens_for(source, timeline=Sequential(play, fade))
    results = play.give(lens)
    assert lens.at(fade, other).nodes == (results[2],)
    with pytest.raises(NotImplementedError, match="ReplacementTransform"):
        lens.at(fade, y)


def test_a_replacement_writes_into_one_plain_group_only_at_cleanup():
    x, y, z = P.Square(), P.Circle(), P.Triangle()
    g, also = P.VGroup(x, y), P.VGroup(x)
    replace = P.ReplacementTransform(x, z)
    inside, after = P.Indicate(g), P.FadeOut(g)
    lens = lens_for(g, timeline=Sequential(P.Succession(replace, inside), after))
    assert lens.at(inside, g).nodes == (x.node, y.node)
    assert lens.at(after, g).nodes == (z.node, y.node)
    assert lens.at(after, also).nodes == (x.node,)
    assert g.submobjects == [x, y]


def test_before_an_earlier_producer_has_given_no_authored_answer_can_escape():
    source = P.Circle()
    play, read = Give(source, P.Triangle()), P.FadeOut(source)
    lens = lens_for(source, timeline=Sequential(play, read))
    with pytest.raises(RuntimeError, match=r"Give.*FadeOut|FadeOut.*Give"):
        lens.at(read, source)
    with pytest.raises(RuntimeError, match="Give"):
        lens.give(play, family.tree(source), [])
    assert lens.at(read, play.target).nodes == (play.target.node,)


def test_an_unordered_read_names_the_pair_and_the_order_that_builds():
    source = P.Circle()
    play, read = Give(source, P.Triangle()), P.FadeOut(source)
    lens = lens_for(source, timeline=P.Parallel(play, read))
    with pytest.raises(NotImplementedError, match="Sequential") as e:
        lens.at(read, source)
    assert "Give" in str(e.value) and "FadeOut" in str(e.value)
    source = P.Circle()
    play, read = Give(source, P.Triangle()), P.FadeOut(source)
    lens = lens_for(source, timeline=Sequential(play, read))
    result = play.give(lens)
    assert lens.at(read, source).nodes == result
