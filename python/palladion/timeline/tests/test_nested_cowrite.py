"""Two writers of one object at once, one of them nested, on the exact clock (C3 V3; C3's
rulings of 2026-12-17 on S03_Triples' shape, AD18's named difference): the release draws only the
later-listed one where they overlap, its whole object from the copy it takes at its own start,
while this build composes the two property by property, so the scene builds and the play is named
by PLAY_COWRITE_COMPOSED (`Compiler._nested_cowrites`, through `cowrites.warn_composed`), with a
remedy that builds and says what it changes; Manim's frame clock refuses the play. The pinned release's rows (palladion-cpu, 2026-12-17):
nine cells of fill 0, a LaggedStart of `.animate.set_fill(opacity=0.35)` beside a FadeIn of the
cells, run time 1.3: with the FadeIn listed last the release keeps the fill at 0 throughout and
at the end, where this build filled the cells to 0.35 (frames 8-53 differed); with it listed
first the release draws each cell's member while it runs, and this build differed on frames
2-38. The flat form (two writers at the play's own level) is not this rule's."""

from __future__ import annotations

import warnings

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.timeline.cowrites import PlayComposedWarning

NAMED = "at once in the play at"


def _named(scene) -> list:
    """The PLAY_COWRITE_COMPOSED texts a build of `scene` warns with; the build succeeds."""
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        scene.to_wire()
    return [w.message.text for w in got if isinstance(w.message, PlayComposedWarning)]


def _cells():
    return P.VGroup(*[P.Square(side_length=0.5, stroke_width=1.5, fill_color=P.BLUE, fill_opacity=0.0)
                      .move_to([0.5 * i, 0.5 * j, 0]) for i in range(3) for j in range(3)])


def _fill(g):
    return P.LaggedStart(*[c.animate.set_fill(opacity=0.35) for c in g], lag_ratio=0.15, run_time=1.3)


def _scene(timeline, *added, clock="exact"):
    s = TL.Scene(fps=30, frame_clock=clock)
    s.add(*added)
    s.timeline = timeline
    return s


@pytest.mark.parametrize("fade_last", [True, False], ids=["cw_triples", "cw_triples_rev"])
def test_s03_triples_shape_warns_by_name_builds_and_its_remedy_builds(fade_last) -> None:
    g = _cells()
    lag, fade = _fill(g), P.FadeIn(g, run_time=1.3)
    play = TL.Parallel(lag, fade) if fade_last else TL.Parallel(fade, lag)
    named = _named(_scene(TL.Sequential(play, TL.Wait(0.5))))
    assert len(named) == 1, named
    text = named[0]
    first, second = (".animate", "FadeIn") if fade_last else ("FadeIn", ".animate")
    assert text.startswith(f"{first} at ") and f" and {second} at " in text and NAMED in text, text
    assert "(from 0 s to 0.5909 s of it)" in text and f"Manim draws only the later-listed {second} there" in text, text
    assert "AnimationBuilder" not in text and "release" not in text and "refused" not in text, text
    assert "this build draws the two together" in text, text
    branches = ("LaggedStart", "FadeIn") if fade_last else ("FadeIn", "LaggedStart")
    assert f"Sequential({branches[0]}(...), {branches[1]}(...)) in place of the two" in text, text
    assert "This changes the picture: no frame draws the two at once" in text, text
    g = _cells()  # the remedy as worded
    lag, fade = _fill(g), P.FadeIn(g, run_time=1.3)
    assert not _named(_scene(TL.Sequential(TL.Sequential(*((lag, fade) if fade_last else (fade, lag))),
                                           TL.Wait(0.5))))


@pytest.mark.parametrize("fade_last", [True, False], ids=["cw_triples", "cw_triples_rev"])
def test_s03_triples_shape_is_still_refused_on_manims_clock(fade_last) -> None:
    g = _cells()
    lag, fade = _fill(g), P.FadeIn(g, run_time=1.3)
    play = TL.Parallel(lag, fade) if fade_last else TL.Parallel(fade, lag)
    with pytest.raises(NotImplementedError):
        _scene(TL.Sequential(play, TL.Wait(0.5)), clock="manim").to_wire()


def test_a_remover_in_a_succession_beside_a_writer_in_a_group_warns_and_its_remedy_builds() -> None:
    a, b = P.Square(), P.Circle()
    named = _named(_scene(TL.Sequential(P.AnimationGroup(P.Succession(P.FadeOut(b), TL.Wait(1)),
                                                         P.Indicate(b, run_time=2))), a, b))
    assert len(named) == 1 and NAMED in named[0], named
    assert "Succession(Succession(...), Indicate(...)) in place of the two" in named[0], named[0]
    a, b = P.Square(), P.Circle()
    assert not _named(_scene(TL.Sequential(P.Succession(P.Succession(P.FadeOut(b), TL.Wait(1)),
                                                        P.Indicate(b, run_time=2))), a, b))


@pytest.mark.parametrize("form", ["group", "parallel"])
def test_a_nested_pair_whose_spans_do_not_overlap_builds_without_a_warning(form) -> None:
    a, b = P.Square(), P.Circle()
    if form == "group":
        play = P.AnimationGroup(P.Succession(TL.Wait(1), P.FadeOut(b)), P.Indicate(b, run_time=1))
    else:
        play = TL.Parallel(TL.Sequential(TL.Wait(1), P.FadeOut(b)), P.Indicate(b, run_time=1))
    assert not [t for t in _named(_scene(TL.Sequential(play), a, b)) if NAMED in t]


def test_the_flat_form_is_not_this_rules() -> None:
    a, b = P.Square(), P.Circle()
    assert not [t for t in _named(_scene(TL.Sequential(TL.Parallel(P.FadeOut(b), P.Indicate(b))), a, b))
                if NAMED in t]


def test_a_member_and_its_collection_written_at_once_name_the_relation() -> None:
    a, b = P.Square(), P.Circle()
    g = P.VGroup(a, b)
    named = _named(_scene(TL.Sequential(TL.Parallel(P.LaggedStart(P.Indicate(a), P.Indicate(b)),
                                                    g.animate.shift(P.UP))), g))
    assert len(named) == 1 and NAMED in named[0], named
    assert "Indicate at " in named[0] and ".animate at " in named[0], named[0]


def _mp(compose: bool):
    sq = P.Square(side_length=1.0, key="sq")
    path = P.Line(P.LEFT * 2, P.RIGHT * 2)
    fade, move = P.FadeIn(sq, run_time=1), P.MoveAlongPath(sq, path, run_time=1)
    play = TL.Parallel(P.LaggedStart(fade), move) if compose else TL.Parallel(P.LaggedStart(move), fade)
    return _scene(TL.Sequential(play, TL.Wait(0.5)))


# The pinned release's mp_compose row: per frame, the square's centre x and stroke opacity.
_MP_COMPOSE = [None, [-1.989, 0.003], [-1.975, 0.006], [-1.954, 0.011], [-1.926, 0.018], [-1.887, 0.028],
               [-1.835, 0.041], [-1.764, 0.059], [-1.669, 0.083], [-1.544, 0.114], [-1.383, 0.154],
               [-1.181, 0.205], [-0.937, 0.266], [-0.652, 0.337], [-0.335, 0.416], [-0.0, 0.5], [0.335, 0.584],
               [0.652, 0.663], [0.937, 0.734], [1.181, 0.795], [1.383, 0.846], [1.544, 0.886], [1.669, 0.917],
               [1.764, 0.941], [1.835, 0.959], [1.887, 0.972], [1.926, 0.982], [1.954, 0.989], [1.975, 0.994],
               [1.989, 0.997]] + [[2.0, 1.0]] * 15


def test_a_later_listed_writer_of_what_it_touches_composes_as_in_manim(pld_ir) -> None:
    """A nested FadeIn beside a later-listed MoveAlongPath of the same square: Manim's
    MoveAlongPath only moves what the FadeIn wrote (`move_to`), so the two compose, as here,
    and the scene builds without a warning."""
    assert not _named(_mp(True))
    from pathlib import Path

    from palladion.animation.tests import golden

    ev = golden.Evaluated(pld_ir.exe, _mp(True), Path(pld_ir.tmp), name="mp_compose")
    sq = next(n for n in ev.nodes if n.get("key") == "sq")
    key = f"#{sq['id']}"
    ev.ids.setdefault(key, str(sq["id"]))
    for frame, want in enumerate(_MP_COMPOSE):
        if want is None:
            continue
        pts, style = ev.points(key, frame), ev.style(key, frame)
        cx = (pts[:, 0].max() + pts[:, 0].min()) / 2
        assert (cx, float(style[7])) == pytest.approx(tuple(want), abs=0.01), frame


def test_a_later_listed_whole_object_writer_over_a_move_warns() -> None:
    """The same with the MoveAlongPath listed first: Manim's FadeIn writes the square from its
    begin copy every frame, so the square stays where the move's first frame put it (x = -2,
    mp_overwrite), while this build moves it: named, and the scene builds."""
    named = _named(_mp(False))
    assert len(named) == 1 and "Manim draws only the later-listed FadeIn there" in named[0], named
