"""Text typed and untyped, as an author sees it: which letters are there at a time, and where the cursor stands."""

from __future__ import annotations

import json
import shutil
import subprocess
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import runner
from palladion.core import invocation
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import built  # noqa: F401 (a fixture: daemon, pld-ir, typesetting tool)
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.mobject import using_measure_provider
from palladion.runner.tests.test_runner import runtime  # noqa: F401

FPS = 20
ROOT = Path(__file__).resolve().parents[4]


@pytest.fixture
def film(built, tmp_path):  # noqa: F811
    """A scene as the engine evaluates it."""
    pld_ir, tool = built

    class Film:
        def __init__(self, scene: P.Scene, texts=(), others=()):
            scene.to_wire()  # declares the letters
            for t, text in enumerate(texts):
                for i, g in enumerate(text.family_members_with_points()):
                    g.node.key = f"{t}.{i}"
            for name, m in dict(others).items():
                m.node.key = name
            assert runner.run(scene, ["--build", "--out", str(tmp_path / "out")], script=tmp_path / "s.py") == runner.EXIT_OK

            def ask(verb):
                return subprocess.run([pld_ir, verb, str(tmp_path / "out" / "s.pldn")], capture_output=True, text=True,
                                      check=True).stdout

            self.ids = {n.get("key"): str(n["id"]) for n in json.loads(ask("dump"))["composition"]["nodes"]}
            self.frames = [json.loads(line)["nodes"] for line in ask("evaluate").splitlines()]

        def shown(self, text: int, frame: int) -> str:
            """A digit for each letter of a text: its opacity in tenths, 0 where it is not on screen."""
            nodes = [self.frames[frame][i] for k, i in self.ids.items() if k and k.startswith(f"{text}.")]
            return "".join(str(round(9 * float.fromhex(n["opacity"]))) if n["visible"] else "0" for n in nodes)

        def there(self, name: str, frame: int) -> bool:
            return bool(self.frames[frame][self.ids[name]]["visible"])

        def moved(self, name: str, frame: int) -> np.ndarray:
            return np.array([float.fromhex(v) for v in self.frames[frame][self.ids[name]]["world"]][12:15])

    with using_measure_provider(TypesetToolProvider(tool)):
        yield Film


@pytest.fixture
def tool(built):  # noqa: F811
    with using_measure_provider(TypesetToolProvider(built[1])):
        yield


def bar(**more) -> P.Rectangle:
    return P.Rectangle(width=.1, height=.5, stroke_width=0, fill_opacity=1, **more)


# -- letters ------------------------------------------------------------------------------------
def test_letters_come_one_after_another_and_go_from_the_last(film) -> None:
    text = P.Text("ab cd", fill_opacity=.5)
    scene = P.Scene(fps=FPS)
    a, b = P.AddTextLetterByLetter(text), P.RemoveTextLetterByLetter(text, time_per_char=.2)
    assert a.run_time == pytest.approx(.4) and b.run_time == pytest.approx(.8), "a space takes no time"
    scene.play(a)
    scene.play(b)
    scene.wait(.2)
    scene.add(text)
    scene.wait(.2)
    seen = film(scene, [text])
    assert [seen.shown(0, f) for f in (0, 1, 3, 5, 7, 8)] == ["0000", "9000", "9900", "9990", "9999", "9999"]
    assert [seen.shown(0, f) for f in (9, 13, 17, 21)] == ["9999", "9990", "9900", "9000"]
    assert seen.shown(0, 25) == "0000" and seen.shown(0, 29) == "9999", "a text taken off is whole when it is put back"


def test_a_line_under_words_is_there_with_the_last_of_them(film) -> None:
    text = P.MarkupText("a <u>bc</u> d")
    scene = P.Scene(fps=FPS)
    scene.play(P.AddTextLetterByLetter(text, run_time=.8))
    seen = film(scene, [text])
    assert [seen.shown(0, f) for f in (2, 6, 10, 14)] == ["90000", "99000", "99909", "99999"]


def test_words_come_whole_each_after_the_time_the_last_one_takes(film) -> None:
    text = P.Text("a bcd\nef g")
    scene = P.Scene(fps=FPS)
    play = P.AddTextWordByWord(text, time_per_char=.1)
    assert play.run_time == pytest.approx(.7 + .005 * sum(n ** 1.5 for n in (1, 3, 2, 1)))
    scene.play(play)
    seen = film(scene, [text])
    assert [seen.shown(0, f) for f in (0, 2, 3, 8, 9, 12, 13)] == ["9000000", "9000000", "9999000", "9999000", "9999990", "9999990",
                                                                   "9999999"]


def test_equations_parts_and_groups_are_typed_too(film) -> None:
    eq, text, one = P.MathTex("a + b"), P.Text("type this only"), P.Text("xy")
    scene = P.Scene(fps=FPS)
    scene.play(P.AddTextLetterByLetter(eq, run_time=.6))
    scene.play(P.AddTextLetterByLetter(P.VGroup(text.select("this"), one), run_time=.6))
    seen = film(scene, [eq, text, one])
    assert [seen.shown(0, f) for f in (3, 7, 11)] == ["900", "990", "999"]
    assert seen.shown(1, 20) == "000099990000" and [seen.shown(2, f) for f in (19, 21, 23)] == ["00", "90", "99"]


# -- the cursor -----------------------------------------------------------------------------------
@pytest.mark.parametrize("place", [lambda m: m, lambda m: m.scale(1.7).rotate(.4).shift([1, 2, 0])], ids=["upright", "turned"])
def test_the_cursor_stands_after_the_last_letter(film, place) -> None:
    text, cursor = P.Text("word\nis"), bar()
    cursor.move_to([text[0].get_left()[0] - 1, text[0].get_center()[1], 0])
    left = float(cursor.get_left()[0])
    want = [[float(text[0].get_left()[0]) - left, 0]]
    for i, letter in enumerate(text):
        want.append([float(letter.get_right()[0]) - left, 0 if i < 4 else float(text[4].get_bottom()[1] - text[1].get_bottom()[1])])
    held = P.VGroup(text, cursor)
    place(held)
    scene = P.Scene(fps=FPS)
    turned = place(P.Line([0, 0, 0], [1, 0, 0]))
    along = np.asarray(turned.get_end() - turned.get_start(), dtype=float)
    size = np.linalg.norm(along)
    along, across = along / size, np.array([-along[1], along[0], 0]) / size
    scene.play(P.TypeWithCursor(text, cursor, buff=.1))
    seen = film(scene, [text], {"cursor": cursor})
    for k in range(7):
        x, y = np.array(want[k]) * size
        x += .1 * (k > 0)
        got = seen.moved("cursor", 0 if k == 0 else 2 * k - 1)
        np.testing.assert_allclose([got @ along, got @ across], [x, y], atol=.02 * size, err_msg=f"after {k} letters")


def test_the_cursor_goes_from_line_to_line_where_a_width_sets_them(film, measured) -> None:  # noqa: F811
    for align in (None, "right"):
        text = P.Text("a few words that go on for some lines", font_size=36, align=align)
        panel = P.Flex(text, direction="column", width=3)
        scene = P.Scene(fps=FPS)
        scene.add(panel)
        typed = P.TypeWithCursor(text, buff=.1)
        left = float(typed.cursor.get_left()[0])  # of a bar drawn where it stands, which only moves from there
        scene.play(typed)
        seen = film(scene, [text], {"cursor": typed.cursor})
        n = len(text)
        at = np.array([[float.fromhex(v) for v in seen.frames[-1][seen.ids[f"0.{i}"]]["world"]][12:15] for i in range(n)])
        assert len(np.unique(at[:, 1].round(3))) > 3
        away = np.array([seen.moved("cursor", 2 * k + 1) for k in range(n)]) - at
        ink = [(g.item.ink[2] - g.item.origin[0]) * text.node.style.font_size for g in text]
        np.testing.assert_allclose(away[:, 0] + left, np.add(ink, .1), atol=2e-3)
        assert np.ptp(away[:, 1]) < 1e-3


@pytest.mark.parametrize("make", [
    lambda: P.Text("E = mc² yes\nand H₂O", font="Palladion Text"),
    lambda: P.MarkupText("mc<sup>2</sup> yes\nand H<sub>2</sub>"),
])
def test_a_raised_figure_takes_no_cursor_up(film, make) -> None:
    text, cursor = make(), bar()
    scene = P.Scene(fps=FPS)
    scene.play(P.TypeWithCursor(text, cursor))
    seen = film(scene, [text], {"cursor": cursor})
    up = [round(float(seen.moved("cursor", 2 * k + 1)[1]), 3) for k in range(len(text))]
    assert len(set(up)) == 2 and up == sorted(up, reverse=True), up


def test_the_cursor_is_on_the_left_of_a_letter_written_from_the_right(film, tmp_path, monkeypatch) -> None:
    for name in ("Outfit", "Amiri"):
        shutil.copy(ROOT / f"rust/palladion_typeset/tests/fonts/{name}-subset.ttf", tmp_path)
    monkeypatch.setattr(invocation, "scene_script", lambda: tmp_path / "s.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    font = P.Font("Outfit-subset.ttf", fallback="Amiri-subset.ttf")
    text, cursor = P.Text("ab سلام 12", font=font), bar()
    scene = P.Scene(fps=FPS)
    cursor.move_to(text[0])
    middle = float(cursor.get_center()[0])
    want = [float(g.get_right()[0]) + .1 + .05 if i < 2 or i > len(text) - 3 else float(g.get_left()[0]) - .1 - .05 for i, g in enumerate(text)]
    scene.play(P.TypeWithCursor(text, cursor, buff=.1))
    seen = film(scene, [text], {"cursor": cursor})
    np.testing.assert_allclose([seen.moved("cursor", 2 * k + 1)[0] + middle for k in range(len(text))], want, atol=.02)
    word = P.Text("سلام", font=font)
    assert P.TypeWithCursor(word).cursor.get_center()[0] == pytest.approx(float(word.get_right()[0]), abs=.02), "it begins there"


def test_a_cursor_goes_with_a_text_that_moves_while_it_is_typed(film) -> None:
    both = []
    for moved in (False, True, "both"):
        text, cursor = P.Text("word"), bar()
        cursor.move_to(text[0])
        scene = P.Scene(fps=FPS)
        plays = [P.TypeWithCursor(text, cursor, run_time=1)]
        if moved:
            subject = text if moved is True else P.VGroup(text, cursor)
            plays.append(subject.animate(run_time=1, rate_func=P.linear).shift(2 * P.UP + P.LEFT))
        scene.play(*plays)
        scene.wait(.2)
        both.append(film(scene, [text], {"cursor": cursor}))
    still, alone, grouped = both
    for f in (3, 9, 15, 20, 22):
        away = min(f / 20, 1) * np.array([-1, 2, 0])
        np.testing.assert_allclose(alone.moved("cursor", f), still.moved("cursor", f) + away, atol=1e-4)
        np.testing.assert_allclose(grouped.moved("cursor", f), still.moved("cursor", f) + away, atol=1e-4)


def test_a_cursor_stays_or_goes_and_its_text_with_it(film) -> None:
    text, cursor = P.Text("word"), bar()
    scene = P.Scene(fps=FPS)
    scene.wait(.1)
    scene.play(P.TypeWithCursor(text, cursor))
    scene.wait(.1)
    scene.play(P.UntypeWithCursor(text, cursor, leave_cursor_on=False))
    scene.wait(.1)
    seen = film(scene, [text], {"cursor": cursor})
    assert [seen.there("cursor", f) for f in (0, 2, 11, 19, 20)] == [False, True, True, True, False]
    assert seen.shown(0, 20) == "0000"
    assert np.allclose(seen.moved("cursor", 10), seen.moved("cursor", 13), atol=1e-4), "the last line's, not the first one's"


def test_what_a_script_reads_after_a_text_was_typed_is_where_it_and_its_cursor_are(tool) -> None:
    text = P.Text("word").shift(P.UP)
    scene = P.Scene(fps=FPS)
    typed = P.TypeWithCursor(text, buff=.2)
    scene.play(typed)
    assert typed.cursor.get_left()[0] == pytest.approx(text.get_right()[0] + .2, abs=1e-6)
    scene.play(P.UntypeWithCursor(text, typed.cursor))
    assert typed.cursor.get_left()[0] == pytest.approx(text.get_left()[0], abs=1e-6)
    scene.play(P.TypeWithCursor(text), text.animate.scale(2))
    scene.to_wire()


def test_a_cursor_comes_to_a_text_that_follows_an_object(film) -> None:
    ball = P.Dot()
    text = P.Text("ab").always.next_to(ball, P.UP)
    scene = P.Scene(fps=FPS)
    scene.add(ball)
    typed = P.TypeWithCursor(text, run_time=1)
    scene.play(typed, ball.animate(run_time=1, rate_func=P.linear).shift(4 * P.RIGHT))
    seen = film(scene, [text], {"cursor": typed.cursor, "text": text})
    away = [seen.moved("cursor", f) - seen.moved("text", f) for f in (12, 16, 19)]
    np.testing.assert_allclose(away[1:], away[:2], atol=1e-4)
    assert seen.moved("text", 19)[0] - seen.moved("text", 12)[0] == pytest.approx(1.4, abs=1e-3)


def test_with_no_cursor_it_is_a_bar_in_the_texts_colour(tool) -> None:
    text = P.Text("word", color=P.RED, font_size=60).scale(2).shift(P.UP)
    typed = P.TypeWithCursor(text)
    assert typed.cursor.get_fill_color() == P.ManimColor(P.RED)
    assert typed.cursor.height > text.height and typed.cursor.width < .1 * typed.cursor.height
    assert abs(typed.cursor.get_center()[1] - text[1].get_center()[1]) < .2 * text.height
    assert typed.introduces() == (text, typed.cursor) and typed.removes() == ()


def test_the_middle_of_each_letter_is_the_cursors_height_when_it_is_asked_for(film) -> None:
    text, cursor = P.Text("a.h"), bar()
    cursor.move_to(text[0])
    want = [float(g.get_center()[1]) - float(text[0].get_center()[1]) for g in text]
    scene = P.Scene(fps=FPS)
    scene.play(P.TypeWithCursor(text, cursor, keep_cursor_y=False))
    seen = film(scene, [text], {"cursor": cursor})
    np.testing.assert_allclose([seen.moved("cursor", f)[1] for f in (1, 3, 5)], want, atol=1e-4)


# -- what is refused ------------------------------------------------------------------------------
@pytest.mark.parametrize("make, says", [
    (lambda: P.AddTextLetterByLetter(P.VGroup(P.Square(), P.Text("a"))), r"types the letters of a text.*ShowIncreasingSubsets\(group\)"),
    (lambda: P.AddTextLetterByLetter(P.Code(code_string="x", language="python")), "of a Code its `code_lines`"),
    (lambda: P.AddTextLetterByLetter(P.Text(" ")), "there are no letters in"),
    (lambda: P.AddTextLetterByLetter(P.Text("a"), time_per_char=0), "time_per_char is the seconds a letter takes"),
    (lambda: P.AddTextLetterByLetter(P.Text("a"), lag_ratio=.5), "one after another already"),
    (lambda: P.TypeWithCursor(P.VGroup(P.Text("a"), P.Text("b"))), r"holds several: `Succession\(\*\(TypeWithCursor"),
    (lambda: P.ShowIncreasingSubsets(P.Text("ab")), r"AddTextLetterByLetter\(text\)"),
])
def test_what_cannot_be_typed_is_refused_by_name(tool, make, says) -> None:
    def build():
        scene = P.Scene(fps=FPS)
        scene.play(make())
        scene.to_wire()

    with pytest.raises((NotImplementedError, ValueError), match=says):
        build()


def test_a_text_that_wears_another_ones_letters_says_which_to_name(tool) -> None:
    text = P.Text("word")
    scene = P.Scene(fps=FPS)
    scene.add(text)
    scene.play(P.Transform(text, P.Text("other")))
    with pytest.raises(NotImplementedError, match=r"after a Transform of it.*ReplacementTransform\(text, b\)"):
        scene.play(P.RemoveTextLetterByLetter(text))
        scene.to_wire()


def test_a_cursor_after_letters_that_were_moved_apart_is_refused(tool) -> None:
    text = P.Text("word")
    scene = P.Scene(fps=FPS)
    scene.add(text)
    scene.play(text[0].animate.shift(P.UP))
    scene.play(P.UntypeWithCursor(text))
    with pytest.raises(NotImplementedError, match=r"moves <TextGlyph 0 'w' of Text> from there.*AddTextLetterByLetter"):
        scene.to_wire()
