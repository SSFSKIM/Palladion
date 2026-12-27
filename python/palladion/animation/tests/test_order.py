"""What lies in front (rule 4 of the core's design page, 2026-12-23): what comes on later lies on top;
what comes back lies under whatever lay over it when it left and is still there; what replaces something
takes its place; and the words that move a thing, before the film or at any moment of it."""

import random
import warnings

import pytest

import palladion as P
from palladion.core import Light
from palladion.three_d import ParametricSurface
from palladion.timeline.presence import PartOrderWarning

from .golden import Evaluated, Owned, look, paint_key


def shape(key, **kw):
    return P.Square(key=key, fill_opacity=1, **kw)


def seen(ev, frame) -> str:
    """The keys of what the scene shows at `frame`, from the back to the front."""
    return " ".join(k for k in ev.drawn(frame) if k)


def film(pld_ir, tmp_path, scene, name="film"):
    return Evaluated(pld_ir, scene, tmp_path, name)


# -- what comes back ------------------------------------------------------------------------------
def test_what_blinks_stays_under_what_lies_over_it(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    red, blue = shape("red"), shape("blue")
    s.add(red, blue)
    s.play(P.FadeOut(red))
    s.play(P.FadeIn(red))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert seen(ev, 5) == seen(ev, 15) == seen(ev, 21) == "red blue"


def test_a_figure_who_returns_in_a_new_set_stands_before_it(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    street, girl, room = (shape(k) for k in ("street", "girl", "room"))
    s.add(street, girl)
    s.play(P.FadeOut(street), P.FadeOut(girl))
    s.play(P.FadeIn(room), P.FadeIn(girl))
    s.wait(.2)
    assert seen(film(pld_ir, tmp_path, s), 21) == "room girl"


def test_what_lay_over_it_counts_when_it_has_come_back_itself(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c = (shape(k) for k in "abc")
    s.add(a, b)
    s.play(P.FadeOut(a))
    s.play(P.FadeOut(b))
    s.play(P.FadeIn(c))
    s.play(P.FadeIn(b))
    s.play(P.FadeIn(a))
    s.wait(.2)
    assert seen(film(pld_ir, tmp_path, s), 51) == "c a b"


@pytest.mark.parametrize("beside", [lambda: P.ValueTracker(1), lambda: P.Mobject(Light(kind="directional")), lambda: P.Lamp((0, 2)), P.Sphere,
                                    lambda: P.Group(P.Cube(), P.Group(P.Sphere()))], ids=["a value", "a lamp", "a drawing's lamp", "a solid", "solids"])
def test_what_has_no_place_in_the_picture_holds_nothing_down_that_comes_back(beside, pld_ir, tmp_path):
    s = P.Scene(fps=10)
    word, note, room = (shape(k) for k in ("word", "note", "room"))
    s.add(word, beside())
    s.play(P.FadeOut(word))
    s.play(P.FadeIn(room))
    s.play(P.FadeIn(word))  # it lay under nothing
    s.add(note)
    s.play(P.FadeOut(word))
    s.play(P.FadeIn(word))  # and now under the note, which is there
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    order = [" ".join(k for k in seen(ev, f).split() if "." not in k) for f in (25, 51)]  # less the lamps a solid brings
    assert order == ["room word", "room word note"]


def test_what_replaced_it_counts_as_what_lay_over_it(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c, new = (shape(k) for k in ("a", "b", "c", "new"))
    s.add(a, b)
    s.play(P.FadeOut(a))
    s.play(P.ReplacementTransform(b, new))
    s.play(P.FadeIn(c))
    s.play(P.FadeIn(a))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert seen(ev, 15) == "new" and seen(ev, 41) == "a new c"


@pytest.mark.parametrize("change", [P.FadeTransform, P.TransformMatchingShapes])
def test_what_fades_into_anothers_place_lies_there(change, pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, new, late = (shape(k) for k in ("a", "b", "new", "late"))
    s.add(a, b)
    s.play(change(a, new))
    s.play(P.FadeIn(late))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert seen(ev, 5).split()[-1] == "b" and seen(ev, 21) == "new b late"


@pytest.mark.parametrize("change", [P.FadeTransform, P.TransformMatchingShapes])
def test_what_fades_from_something_that_is_gone_stays_where_it_came_on(change, pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c, new = (shape(k) for k in ("a", "b", "c", "new"))
    s.add(a, b)
    s.play(P.ReplacementTransform(a, c, key="m"))
    s.play(change(a, new, key="n"))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    during = [box for box, _ in look(ev, 15)]
    assert len(during) == 3 and seen(ev, 21) == "c b new"


def test_a_group_faded_into_another_leaves_its_members_places_alone(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c, d = (shape(k) for k in "abcd")
    s.add(a, b)
    s.play(P.FadeTransform(P.VGroup(a, b), P.VGroup(c, d)))
    s.play(P.FadeIn(b))  # c and d lay over it
    s.wait(.2)
    s.play(P.FadeOut(b))
    s.bring_to_front(b)
    s.play(P.FadeIn(b))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert (seen(ev, 21), seen(ev, 44)) == ("b c d", "c d b")


def test_overlapping_branches_and_a_spoken_word_are_ordered_by_their_times(pld_ir, tmp_path):
    from palladion_materializer.blobstore import BlobStore

    for i, text in enumerate(("red goes and comes back", "red goes and after a long while it comes back")):
        s = P.Scene(fps=10)
        s.rehearse, s.blob_store = True, BlobStore(tmp_path / f"blobs{i}")
        voice = s.narrate("voice", text)
        red, blue, green = (shape(k) for k in ("red", "blue", "green"))
        s.add(red, blue)
        back = P.FadeIn(red, run_time=.2).at(voice.cue("back"))
        s.play(voice, back, P.FadeOut(red, run_time=.2).at(voice.cue("goes")), P.FadeIn(green, run_time=.2).at(back.start - .3))
        s.wait(.5)
        assert seen(film(pld_ir, tmp_path, s, f"film{i}"), -2) == "red blue green"


def test_what_comes_on_later_in_another_branch_lies_on_top(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    late, soon = shape("late"), shape("soon")
    s.play(P.Sequential(P.Wait(1), P.FadeIn(late)), P.FadeIn(soon))
    s.wait(.2)
    assert seen(film(pld_ir, tmp_path, s), 21) == "soon late"


# -- the words for order ------------------------------------------------------------------------------
@pytest.mark.parametrize("say, want", [
    (lambda s, a, b, c: a.set_order("front"), "b c a"),
    (lambda s, a, b, c: c.set_order("back"), "c a b"),
    (lambda s, a, b, c: P.VGroup(b, c).set_order("back"), "b c a"),
    (lambda s, a, b, c: P.VGroup(b, a).set_order("front"), "c b a"),
    (lambda s, a, b, c: s.bring_to_front(a), "b c a"),
    (lambda s, a, b, c: s.bring_to_back(b, c), "b c a"),
    (lambda s, a, b, c: (a.set_order("front"), b.set_order("front")), "c a b"),
    (lambda s, a, b, c: (c.set_order("back"), s.add(c)), "a b c"),
    (lambda s, a, b, c: a.set_z_index(1), "b c a"),
    (lambda s, a, b, c: P.VGroup(a, b).set_z_index(1), "c a b"),
], ids=["front", "back", "group back", "group front", "bring front", "bring back", "twice", "added again", "z", "group z"])
def test_a_word_before_the_film(say, want, pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c = (shape(k) for k in "abc")
    s.add(a, b, c)
    say(s, a, b, c)
    s.wait(.2)
    assert seen(film(pld_ir, tmp_path, s), 1) == want


def test_what_is_said_of_a_thing_before_it_comes_on(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, sky, b = shape("a"), shape("sky"), shape("b")
    s.add(a)
    s.wait(.5)
    sky.set_order("back")
    s.play(P.FadeIn(sky, run_time=.5))
    s.play(P.FadeIn(b, run_time=.5))
    s.play(P.FadeOut(a, sky, run_time=.5))
    s.play(P.FadeIn(sky, a, run_time=.5))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert seen(ev, 7) == "sky a" and seen(ev, 26) == "sky a b"


def test_a_word_at_a_moment_of_the_timeline(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c = (shape(k) for k in "abc")
    s.add(a, b, c)
    s.timeline = P.Sequential(P.Wait(1), a.animate(run_time=0).set_order("front"), P.Wait(1),
                              P.Parallel(a.animate.set_order("back").shift(P.RIGHT), P.Wait(1)), P.Wait(.2))
    ev = film(pld_ir, tmp_path, s)
    assert [seen(ev, f) for f in (9, 10, 19, 20, 31)] == ["a b c", "b c a", "b c a", "a b c", "a b c"]


def test_the_parts_of_an_object_drawn_as_one_are_ordered_among_themselves(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c, d = (shape(k) for k in "abcd")
    owner = Owned(a, b, c, key="owner")
    s.add(owner, d)
    c.set_order("back")
    s.timeline = P.Sequential(P.Wait(1), a.animate(run_time=0).set_order("front"), P.Wait(1),
                              P.FadeOut(a), P.FadeIn(a), P.Wait(.2))
    ev = film(pld_ir, tmp_path, s)

    def parts(f):
        return "".join(sorted((k for k in "abc" if ev.visible(k, f)), key=lambda k: paint_key(ev.node(k, f))))

    assert [parts(f) for f in (5, 10, 41)] == ["cab", "cba", "cba"]
    assert seen(ev, 5) == seen(ev, 41) == "owner d"


# -- z_index ------------------------------------------------------------------------------------------
def test_z_index_changes_in_the_frame_its_chain_starts(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c = (shape(k) for k in "abc")
    s.add(a, b, c)
    s.play(a.animate.set_z_index(2).shift(P.RIGHT))
    s.play(P.LaggedStart(b.animate.set_z_index(3), c.animate.shift(P.UP).set_z_index(3), lag_ratio=.5))
    s.play(P.VGroup(a, b).animate(run_time=0).set_z_index(0))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert ev.prop("a", "z_index", 0) == [2] and ev.prop("a", "translation", 0)[0] == 0
    assert [ev.prop("b", "z_index", f)[0] for f in (9, 10)] == [0, 3]
    assert [ev.prop("c", "z_index", f)[0] for f in (14, 15)] == [0, 3]  # where its own start is, in the group
    assert ev.prop("a", "z_index", 26) == ev.prop("b", "z_index", 26) == [0]


def test_a_z_index_that_follows_a_value_from_a_moment_on(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, v = shape("a"), shape("b"), P.ValueTracker(0)
    s.add(a, b, v)
    s.play(a.animate(run_time=0).set_z_index(1))
    s.wait(.5)
    s.play(a.animate(run_time=0).set_z_index(v.value))
    s.play(v.animate(rate_func=P.linear).set_value(-1))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert [round(ev.prop("a", "z_index", f)[0], 6) for f in (0, 4, 5, 10, 16)] == [1, 1, 0, -.5, -1]


def test_a_thing_drawn_as_one_has_one_place_and_its_parts_keep_theirs(pld_ir, tmp_path):
    a, b, c = (shape(k) for k in "abc")
    a.set_z_index(1)
    owner = Owned(a, b, key="owner")
    s = P.Scene(fps=10)
    s.add(owner, c)
    owner.set_z_index(4)
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert seen(ev, 0) == "c owner" and ev.prop("a", "z_index", 0) == [1] and ev.prop("b", "z_index", 0) == [0]


def test_what_takes_a_place_has_its_z_index(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c, d = (shape(k) for k in "abcd")
    d.set_z_index(-1)
    s.add(a, c)
    s.play(a.animate(run_time=0).set_z_index(2))
    s.play(P.ReplacementTransform(a, b))
    s.play(P.ReplacementTransform(b, d))
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    assert [seen(ev, f) for f in (5, 12, 21)] == ["c b", "c d", "d c"]  # d has said its own, for when it is there


def test_an_object_of_several_parts_has_its_own_z_index_once_it_is_there(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    axes, over, plate = P.Axes((0, 2), (0, 1)), P.Axes((0, 3), (0, 1), key="over").set_z_index(2), shape("plate").set_z_index(1)
    s.add(axes)
    s.play(P.ReplacementTransform(axes, over))
    s.play(P.FadeIn(plate))
    ev = film(pld_ir, tmp_path, s)
    assert [ev.prop("over", "z_index", f)[0] for f in (5, 10, 15)] == [0, 2, 2]


def test_a_z_index_of_what_replaced_a_part(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    ax, big, c = P.Axes(x_range=(-2, 2), y_range=(-1, 1), x_length=4, y_length=2), P.Square(6), P.Circle(1.5)
    s.add(ax, big)
    s.play(P.ReplacementTransform(ax.x_axis, c, run_time=.2))
    s.wait(.1)
    c.set_z_index(3)
    s.wait(.1)
    c.set_z_index(-1)
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    wide = [[round(float(box[2] - box[0]), 1) for box, _ in look(ev, f)] for f in (2, 3, 4)]
    assert [w.index(3.) > w.index(6.) for w in wide] == [False, True, False]


def test_a_z_index_after_a_transform_of_several_parts(pld_ir, tmp_path):
    def scene(say):
        s = P.Scene(fps=10)
        g = P.VGroup(P.Square(.5).shift(P.LEFT), P.Square(.5).shift(P.RIGHT))
        s.add(g, P.Square(4, fill_opacity=1))
        s.play(P.Transform(g, P.VGroup(P.Circle(.2).shift(P.LEFT), P.Circle(.2).shift(P.RIGHT)), run_time=.2))
        say(s, g)
        s.wait(.2)
        return s

    for say, after in ((lambda s, g: g.set_z_index(1), [4., .4, .4]), (lambda s, g: s.bring_to_front(g), [4., .4, .4]),
                       (lambda s, g: g[0].set_z_index(1), [.4, 4., .4])):
        ev = film(pld_ir, tmp_path, scene(say))
        during, then = ([round(float(box[2] - box[0]), 1) for box, _ in look(ev, f)] for f in (1, 3))
        assert during in ([.4, .4, 4.], [.5, .5, 4.]) and then == after


def test_each_part_of_a_change_of_shape_stays_where_it_lies(pld_ir, tmp_path):
    def scene(*say, make=P.Transform):
        s = P.Scene(fps=10)
        a, b, c = P.Square(1).shift(P.LEFT), P.Square(1.1).shift(P.RIGHT), P.Square(4)
        s.add(*(dict(a=a, b=b, c=c)[k] for k in say[0]))
        for line in say[1:]:
            s.wait(.1)
            line(s, a, b, c)
        s.play(make(P.VGroup(a, b), P.VGroup(P.Circle(.6).shift(P.LEFT), P.Circle(.6).shift(P.RIGHT)), run_time=.2))
        s.wait(.2)
        return s

    def order(s, frame=-2) -> list:
        """The widths of what is seen when the change is over (at -4 in its middle), from the back to the front."""
        return [round(float(box[2] - box[0])) for box, _ in look(film(pld_ir, tmp_path, s), frame)]

    front, small, big = lambda s, a, b, c: a.set_order("front"), [1, 1], [4]
    assert order(scene("abc")) == small + big and order(scene("acb", front)) == big + small
    assert order(scene("acb", lambda s, a, b, c: s.remove(c))) == small
    assert order(scene("abc", lambda s, a, b, c: a.set_z_index(3), lambda s, a, b, c: b.set_z_index(3))) == big + small
    for make in (P.FadeTransform, P.TransformMatchingShapes):  # the highest of what it takes the place of
        assert order(scene("abc", front, make=make)) == big + small
    comes = lambda x: lambda s, *abc: s.play(P.FadeIn(abc[x], run_time=.1))  # noqa: E731
    for apart in (("acb",), ("abc", front), ("acb", lambda s, a, b, c: s.remove(c), lambda s, a, b, c: s.add(c)),
                  ("abc", lambda s, a, b, c: a.set_z_index(3)), ("b", comes(2), comes(0))):
        for make in (P.Transform, P.ReplacementTransform):
            assert order(scene(*apart, make=make)) == order(scene(*apart, make=make), -4) == [1, 4, 1]


@pytest.mark.parametrize("late", [False, True])
def test_a_z_index_of_a_part_that_would_pass_what_is_outside_is_said(late):
    def said(say):
        s = P.Scene(fps=10)
        ax = P.Axes(x_range=(-2, 2), y_range=(-1, 1), x_length=4, y_length=2)
        s.add(ax, curve := ax.plot(lambda v: v * v / 4))
        if late:
            s.wait(.1)
        say(ax, curve)
        s.wait(.1)
        with warnings.catch_warnings(record=True) as got:
            warnings.simplefilter("always")
            s.to_wire()
        return [w for w in got if w.category is PartOrderWarning]

    [w] = said(lambda ax, curve: ax.x_axis.set_z_index(5))
    assert "`x.set_order(in_front_of=y)`, x being" in str(w.message) and w.filename == __file__
    assert "`x.set_z_index(5)`, x being the Axes" in str(w.message)
    assert "NumberLine" in str(w.message) and "tick" not in str(w.message).lower(), str(w.message)
    assert not said(lambda ax, curve: ax.set_z_index(5)) and not said(lambda ax, curve: curve.set_z_index(-1))


def test_the_foreground_reads_as_the_line_left_it():
    s = P.Scene()
    a, b = P.Square(), P.Square()
    s.add(a, b)
    s.wait()
    s.add_foreground_mobjects(a)
    assert s.foreground_mobjects == [a]
    s.play(P.Do(s.add_foreground_mobjects, b))
    assert s.foreground_mobjects == [a, b]
    s.remove_foreground_mobjects(a)
    assert s.foreground_mobjects == [b]


def test_order_words_are_refused_on_solids():
    ball, disc = ParametricSurface(lambda u, v: (u, v, u * v)), shape("disc")
    s = P.Scene(fps=10)
    s.add(ball, disc)
    for say in (lambda: ball.set_order("front"), lambda: ball.set_z_index(1), lambda: P.Group(disc, ball).set_z_index(1),
                lambda: s.bring_to_front(ball), lambda: s.bring_to_back(ball), lambda: s.add_foreground_mobjects(ball)):
        with pytest.raises(NotImplementedError, match="nearer the camera"):
            say()
    assert disc.z_index == 0


# -- against an oracle -----------------------------------------------------------------------------------
class Oracle:
    """Rule 4, on lists of names: `lies` is what is there, from the back to the front."""

    def __init__(self, names):
        self.lies, self.over, self.role = list(names), {}, {}  # what lay over each when it left; what it counts as

    def counts_as(self, x):
        return self.role.get(x, {x})

    def leave(self, xs):
        """Those of `xs` that are there go at one instant, so each lay over what it lay over."""
        for x in (xs := [x for x in xs if x in self.lies]):
            self.over[x] = set().union(*map(self.counts_as, self.lies[self.lies.index(x) + 1:]))
        self.lies = [x for x in self.lies if x not in xs]

    def comes(self, x):
        if x in self.lies:
            return
        under = [i for i, y in enumerate(self.lies) if self.counts_as(y) & self.over.get(x, set())]
        self.lies.insert(min(under, default=len(self.lies)), x)

    def replaces(self, new, old):
        if old not in self.lies:
            return self.comes(new)
        self.role[new] = self.counts_as(old) | {new}
        over = set().union(*map(self.counts_as, self.lies[self.lies.index(old) + 1:]))
        self.lies[self.lies.index(old)] = new
        self.over[old] = over

    def moved(self, x, how):
        if x in self.lies:
            self.lies.remove(x)
            self.lies.insert(len(self.lies) if how == "front" else 0, x)


@pytest.mark.parametrize("seed", range(40))
def test_random_films_against_the_rule(seed, pld_ir, tmp_path):
    """Comings, goings, replacements and moves on random frames of overlapping branches."""
    rng = random.Random(seed)
    names = "abcdef"
    things = {k: shape(k) for k in names}
    first = rng.sample(names, rng.randint(1, 5))
    s = P.Scene(fps=10)
    s.add(*(things[k] for k in first))
    here, done, events, items, busy = set(first), Oracle(first), [], [], {}
    frame = 1
    spare = iter(f"r{i}" for i in range(99))
    for n in range(rng.randint(4, 14)):
        frame += rng.choice((0, 0, 1, 2))
        free = [k for k in things if busy.get(k, -1) < frame]
        if not free:
            continue
        x = rng.choice(free)
        long = rng.randint(1, 3)
        if x not in here:
            here.add(x)
            instant = rng.random() < .4
            items.append((P.Add(things[x]) if instant else P.FadeIn(things[x], run_time=long / 10)).at(frame / 10))
            events.append((frame, 1, n, "comes", x))
            busy[x] = frame if instant else frame + long
            continue
        what = rng.choice(("leaves", "leaves", "replaced", "front", "back"))
        if what == "leaves":
            here.discard(x)
            items.append(P.FadeOut(things[x], run_time=long / 10).at(frame / 10))
            events.append((frame + long, 0, n, "leaves", x))
            busy[x] = frame + long
        elif what == "replaced":
            new = next(spare)
            things[new] = shape(new)
            here.discard(x)
            here.add(new)
            items.append(P.ReplacementTransform(things[x], things[new], run_time=long / 10, key=f"to {new}").at(frame / 10))
            events.append((frame, 1, n, "replaces", new, x))
            busy[x] = busy[new] = frame + long
        else:
            items.append(things[x].animate(run_time=0).set_order(what).at(frame / 10))
            events.append((frame, 1, n, "moved", x, what))
            busy[x] = frame
    end = max(e[0] for e in events) + 4
    s.timeline = P.Parallel(P.Wait(end / 10), *items)
    ev = film(pld_ir, tmp_path, s)
    events.sort(key=lambda e: e[:3])
    script = list(events)
    for f in range(end):
        gone = [e for e in events if e[0] == f and e[3] == "leaves"]
        done.leave([e[4] for e in gone])
        events = [e for e in events if e not in gone]
        while events and events[0][0] <= f:
            _, _, _, what, *of = events.pop(0)
            getattr(done, what)(*of)
        got = [k.removeprefix("to ") for k in seen(ev, f).replace("to ", "to_").split(" ") if k]
        assert [k.removeprefix("to_") for k in got] == done.lies, f"{f} {first} {script}"
