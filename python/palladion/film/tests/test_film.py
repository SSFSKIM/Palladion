"""What a film's list says: its names, its cuts, its file, and the pictures of its sheet. Nothing runs here."""

from __future__ import annotations

import functools
import re
from fractions import Fraction
from pathlib import Path

import pytest

import palladion as P
from palladion.film import run, sheet
from palladion.film.run import Built, cuts, film_file, frame_of, music_rows, place_at, worst
from palladion.runner import main_flags


def question():
    raise AssertionError("no scene is made while a film is listed")


def staircase(n=1):
    raise AssertionError


def test_names():
    four = functools.partial(staircase, 4)
    film = P.Film("shots/01_question.py", question, P.Shot(four, name="stairs4"), P.Shot("scenes.py", scene="formula"),
                  question, P.Shot("a b.py", name="spaced"), P.Shot(question, until=2), P.Shot(Path("shots/../x.py")))
    assert film.places == ["01_question", "question", "stairs4", "formula", "question-2", "spaced", "question-3", "x"]
    assert list(film.scenes) == ["01_question", "question", "stairs4", "formula", "spaced", "x"]


class Scenic(P.Scene):
    def construct(self):
        raise AssertionError


@pytest.mark.parametrize("make, error, said", [
    (lambda: P.Film(), ValueError, "at least one"),
    (lambda: P.Film(lambda: 1), ValueError, "gives a shot no name"),
    (lambda: P.Film(functools.partial(staircase, 4)), ValueError, "gives a shot no name"),
    (lambda: P.Film("a b.py"), ValueError, "gives a shot no name"),
    (lambda: P.Shot(question, name="-x"), ValueError, "letters, digits"),
    (lambda: P.Shot(question, name="a/b"), ValueError, "letters, digits"),
    (lambda: P.Film("a/x.py", "b/x.py"), ValueError, "two scenes of this film are named 'x'"),
    (lambda: P.Film("x.py", P.Shot("X.py")), ValueError, "only in case"),
    (lambda: P.Film(question, question, P.Shot(staircase, name="question-2")), ValueError, "called 'question-2'"),
    (lambda: P.Film(P.Scene(fps=30)), TypeError, "not a Scene already made"),
    (lambda: P.Film(P.Film(question)), TypeError, "can't hold a film"),
    (lambda: P.Film([question]), TypeError, "a shot is"),
    (lambda: P.Shot(question, scene="x"), TypeError, "script's path"),
    (lambda: P.Shot(question, until=-1), ValueError, "from 0"),
    (lambda: P.Shot(question, until="3"), TypeError, "a time is seconds"),
])
def test_what_is_refused(make, error, said):
    with pytest.raises(error, match=said):
        make()


def test_a_class_of_manims_form_is_a_scene():
    assert P.Film(Scenic).places == ["Scenic"]


def test_a_cut_is_on_the_nearest_frame():
    for rate in (24, 30, 60, Fraction(30000, 1001)):
        rate = Fraction(rate)
        for frame in (0, 1, 7, 59, 1000):  # the scene's own times
            assert frame_of(frame / rate, rate) == frame == frame_of(float(frame / rate), rate)
    assert frame_of(.99, Fraction(30)) == 30 and frame_of(1.01, Fraction(30)) == 30
    assert frame_of(.05, Fraction(30)) == 1 and frame_of(41.5, Fraction(60)) == 2490  # of two as near, the earlier


def built(name="a", frames=300, rate=30, shape=(16 / 9 * 8, 8.), speech=()):
    out = Path("/film/film.out")
    return Built(out / name / f"{name}.pldn", name[0] * 64, frames, Fraction(rate), shape, list(speech), {}, None)


def test_the_cuts_and_the_file():
    film = P.Film("a.py", P.Shot("b.py", until=5, picture_from=1), "a.py")
    a, b = built(), built("b", speech=[("early", 0), ("late", 50)])
    shown, wrong = cuts(film, [a, b, a])
    assert (shown, wrong) == ([(0, 300), (30, 150), (0, 300)], [])
    assert film_file(film, [a, b, a], shown, [], Path("/film/film.out")) == {
        "format": "palladion.film/1", "rate": [30, 1],
        "shots": [{"name": "a", "package": "a/a.pldn", "package_hash": "a" * 64, "first": 0, "end": 300},
                  {"name": "b", "package": "b/b.pldn", "package_hash": "b" * 64, "first": 30, "end": 150},
                  {"name": "a-2", "package": "a/a.pldn", "package_hash": "a" * 64, "first": 0, "end": 300}],
        "music": []}


@pytest.mark.parametrize("second, b, said", [
    (P.Shot("b.py"), built("b", rate=60), "a film has one rate"),
    (P.Shot("b.py"), built("b", shape=(8., 8.)), "a film has one frame shape"),
    (P.Shot("b.py", until=10.1), built("b"), "until=10.1: the scene ends at 10 s"),
    (P.Shot("b.py", picture_from=10), built("b"), "picture_from=10: the scene ends at 10 s"),
    (P.Shot("b.py", picture_from=5, until=5), built("b"), "nothing of it is shown"),
    (P.Shot("b.py", until=0), built("b"), "nothing of it is shown"),
])
def test_a_cut_that_cannot_be_is_refused_with_its_shot(second, b, said):
    film = P.Film("a.py", second)
    _, wrong = cuts(film, [built(), b])
    assert len(wrong) == 1 and said in wrong[0] and wrong[0].startswith(f"{__file__}:{second.site[1]}: b: "), wrong


def test_speech_that_would_start_before_the_film_is_refused():
    first = P.Shot("a.py", picture_from=1)
    assert cuts(P.Film(first), [built(speech=[("hello", 30)])])[1] == []
    _, (line,) = cuts(P.Film(first), [built(speech=[("hello", 15)])])
    assert "its speech 'hello' would start 0.5 s before the film" in line
    film = P.Film(P.Shot("a.py", until=.5), P.Shot("b.py", picture_from=1))  # half a second is too little before it
    assert "'hello' would start 0.5 s before" in cuts(film, [built(), built("b", speech=[("hello", 0)])])[1][0]


def test_music_is_placed_in_frames_of_the_film():
    a, b = P.Shot("a.py"), P.Shot("b.py", until=5, picture_from=1)
    film = P.Film(a, b, "a.py", music=["theme.mp3", P.Music(
        "sounds/end.wav", start=b.start - .5, end=b.end + 1.01, offset=3.5, gain_db=-18, fade_in=.3, fade_out=2),
        P.Music("theme.mp3", start=.99, end=12, offset=1 / 3)])
    rows, wrong = music_rows(film, [(0, 300), (30, 150), (0, 300)], Fraction(30))
    whole = {"name": "theme", "blob": None, "start": 0, "end": 720, "offset": [0, 1], "gain_db": 0., "fade_in": 0, "fade_out": 0}
    assert (rows, wrong) == ([whole, {
        "name": "end", "blob": None, "start": 285, "end": 450, "offset": [7, 2], "gain_db": -18., "fade_in": 9, "fade_out": 60},
        {**whole, "name": "theme-2", "start": 30, "end": 360, "offset": [1, 3]}], [])
    # The offset is on a sample of the mix, so that the file holds no larger numbers than its reader takes.
    (row,), _ = music_rows(P.Film("a.py", music=P.Music("m.wav", offset=7200.123456789)), [(0, 9)], Fraction(24))
    assert Fraction(*row["offset"]) == Fraction(345605926, 48000) and max(row["offset"]) < 2**32


@pytest.mark.parametrize("music, said", [
    (lambda a, b: P.Music("m.wav", start=a.start - 5), "start=a.start - 5 is 5 s before the film starts"),
    (lambda a, b: P.Music("m.wav", end=b.end + .1), "end=b.end + 0.1 is at 20.1 s, and the film ends at 20 s"),
    (lambda a, b: P.Music("m.wav", end=30), "end=30 is at 30 s, and the film ends at 20 s"),
    (lambda a, b: P.Music("m.wav", start=20), "nothing of it plays, from 20 s to 20 s"),
    (lambda a, b: P.Music("m.wav", start=b.end, end=b.start), "nothing of it plays"),
    (lambda a, b: P.Music("m.wav", end=2, fade_in=1, fade_out=1.1), "its fades are longer than the 2 s it plays"),
])
def test_music_that_cannot_be_is_refused(music, said):
    a, b = P.Shot("a.py"), P.Shot("b.py")
    made = music(a, b)
    _, (line,) = music_rows(P.Film(a, b, music=made), [(0, 300), (0, 300)], Fraction(30))
    assert line.startswith(f"{__file__}:{made.site[1]}: music m: ") and said in line


@pytest.mark.parametrize("make, error, said", [
    (lambda a: P.Music(a), TypeError, "a sound file's path"),
    (lambda a: P.Music("m.wav", start=-1), ValueError, "start is seconds from 0"),
    (lambda a: P.Music("m.wav", start="a"), TypeError, "seconds"),
    (lambda a: P.Music("m.wav", offset=a.start), TypeError, "offset=a.start: seconds"),
    (lambda a: P.Music("m.wav", start=P.Wait(1).end), TypeError, "a scene's own timeline"),
    (lambda a: P.Music("m.wav", fade_out=None), TypeError, "seconds"),
    (lambda a: P.Music("m.wav", gain_db="loud"), TypeError, "decibels"),
    (lambda a: P.Film(a, music=P.Music("m.wav", start=P.Shot("b.py").start)), ValueError, "b.start is a place of a shot this film doesn't list"),
    (lambda a: P.Film(a, a, music=P.Music("m.wav", end=a.end)), ValueError, "stands more than once"),
])
def test_music_is_a_file_and_times_of_the_film(make, error, said):
    with pytest.raises(error, match=re.escape(said)):
        make(P.Shot("a.py"))


def test_a_time_of_the_film_is_a_shots_frame():
    shown, rate = [(0, 300), (30, 150), (0, 300)], Fraction(30)
    assert place_at(Fraction(0), shown, rate) == (0, 0, False)
    assert place_at(Fraction("9.99"), shown, rate) == (0, 299, False)
    assert place_at(Fraction(10), shown, rate) == (1, 30, False)
    assert place_at(Fraction(14), shown, rate) == (2, 0, False)
    assert place_at(Fraction(24), shown, rate) == (2, 299, True) == place_at(Fraction(99), shown, rate)


def test_the_sheet_shows_every_shot_as_often():
    rate = Fraction(30)
    (page,) = sheet.pages([("a", 0, 300), ("b", 30, 150)], rate)
    assert page[0][1] == [25, 75, 125, 175, 225, 275] and page[1][1] == [40, 60, 80, 100, 120, 140]
    assert page[1][2][:2] == ["1.34 s  b", "2.00 s  b"]
    for n, each in ((1, 6), (4, 6), (5, 4), (11, 2), (12, 2), (13, 1), (24, 1), (39, 1)):
        found = sheet.pages([(f"s{i}", 0, 1000) for i in range(n)], rate)
        assert {len(frames) for page in found for _, frames, _ in page} == {each}
        assert [i for page in found for i, _, _ in page] == list(range(n))
        assert all(sum(len(f) for _, f, _ in page) <= 24 for page in found) and len(found) == (2 if n == 39 else 1)
    assert sheet.pages([("short", 5, 7)], rate) == [[(0, [5, 6], ["0.17 s  short", "0.20 s  short"])]]


def test_a_label_takes_you_to_its_picture():
    for rate in (Fraction(24), Fraction(30000, 1001), Fraction(60), Fraction(120), Fraction(240)):
        for frame in (*range(300), 20_270):
            at = Fraction(sheet.frame_at_or_after(frame, rate))
            assert int(at * rate) == frame == frame_of(at, rate)
    assert sheet.label("02_area", 372, Fraction(30)) == "12.40 s  02_area"


def test_the_worst_status():
    assert [worst(s) for s in ([0, 0], [0, 4], [4, 1], [7, 0], [-9, 4], [1, 2], [2, 3])] == [0, 4, 1, 1, 1, 2, 3]


def test_the_flags_that_reach_a_shot():
    flags = main_flags(["--lint", "--no-cache", "--size", "640x360", "--look", "soft", "--shutter-angle", "180", "--sheet",
                        "--at", "3", "--out", "x"])
    assert run._shot_flags(flags) == ["--lint", "--no-cache", "--preset", "preview", "--size", "640x360",
                                      "--look", "soft", "--shutter-angle", "180"]
    assert run._shot_flags(main_flags(["--encode", "--sink", "readback", "--cache-write"])) == ["--preset", "preview"]
    assert run._shot_flags(main_flags(["--all"])) == ["--lint", "--dump", "--sheet", "--render", "--preset", "preview"]


def test_a_flag_for_one_scene_leaves_no_film_file(tmp_path, capsys):
    file = tmp_path / "out" / "film.film.json"
    file.parent.mkdir()
    file.write_text("{}")
    with pytest.raises(SystemExit) as e:
        P.run(P.Film(question), ["--strip=3-9", "--out", str(file.parent)], script=tmp_path / "film.py")
    assert e.value.code == 2 and "say which" in capsys.readouterr().err and not file.exists()


def test_scene_names_one_of_the_films(tmp_path, capsys):
    with pytest.raises(SystemExit) as e:
        P.run(P.Film(question, staircase), ["--scene", "other"], script=tmp_path / "film.py")
    assert e.value.code == 2 and "question, staircase" in capsys.readouterr().err
    with pytest.raises(SystemExit) as e:
        P.run(P.Scene(fps=30), ["--scene", "other"], script=tmp_path / "film.py")
    assert e.value.code == 2 and "runs one scene" in capsys.readouterr().err
