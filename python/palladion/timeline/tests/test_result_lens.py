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
    # The default Succession makes its own Group(x, g); replace would
    # write x there instead of in g. Choose the list whose edit we observe.
    lens = lens_for(g, timeline=Sequential(P.Succession(replace, inside, group=g), after))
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


def test_a_later_member_update_is_seen_by_its_parent_and_only_authorizes_its_own_node():
    x, y = P.Circle(), P.Square()
    parent = P.VGroup(x, y)
    whole = Give(parent, P.VGroup(P.Square(), P.Circle()))
    member = Give(y, P.Triangle())
    earlier = P.Indicate(y)
    after = P.FadeOut(parent)
    lens = lens_for(parent, timeline=Sequential(whole, earlier, member, after))
    first = whole.give(lens)
    assert lens.at(earlier, y).nodes == (first[1],)
    assert lens.permits(earlier, first[1])
    assert not lens.permits(earlier, first[0])
    assert not lens.permits(after, first[0])  # not a reader until the view is taken
    second, = member.give(lens)
    assert lens.at(after, parent).nodes == (first[0], second)
    assert lens.permits(after, first[0]) and lens.permits(after, second)
    assert not lens.permits(after, first[1])
    assert lens.at(earlier, parent).nodes == first


def test_a_changed_group_can_be_morphed_then_have_a_member_replaced_again():
    x, y, z, w = P.Square(), P.Circle(), P.Triangle(), P.Dot()
    g = P.VGroup(x, y)
    replace, replace_again = P.ReplacementTransform(x, z), P.ReplacementTransform(z, w)
    whole = Give(g, P.VGroup(P.Circle(), P.Triangle()))
    read = P.Indicate(g)
    lens = lens_for(g, timeline=Sequential(replace, whole, replace_again, read))
    assert lens.at(whole, g).nodes == (z.node, y.node)
    first = whole.give(lens)
    assert lens.at(replace_again, z).nodes == (first[0],)
    assert lens.at(read, g).nodes == (w.node, first[1])
    assert lens.at(read, x).nodes == (x.node,)


def test_may_change_during_sees_the_projected_subject_not_the_departed_member():
    x, t, r = P.Square(), P.Triangle(), P.Circle()
    g = P.VGroup(x, r)
    replace, fade, probe = P.ReplacementTransform(x, t), P.FadeOut(g), P.Wait(1)
    lens = lens_for(g, timeline=Sequential(replace, P.Parallel(fade, probe)))
    assert lens.compiler.may_change_during(t.node, probe)
    assert not lens.compiler.may_change_during(x.node, probe)


def test_an_order_query_does_not_require_future_plans_or_keep_an_early_answer():
    a, b = P.Square(), P.Triangle()
    replace, fade, probe = Give(a, b), P.FadeOut(a), P.Wait(1)
    lens = lens_for(a, timeline=P.Parallel(probe, Sequential(replace, fade)))
    # A possible writer can come later in preorder. No result is read
    # and no write permission is granted by this conservative query.
    assert lens.compiler.may_change_during(a.node, probe)
    result, = replace.give(lens)
    assert lens.compiler.may_change_during(result, probe)
    assert not lens.permits(fade, result)
