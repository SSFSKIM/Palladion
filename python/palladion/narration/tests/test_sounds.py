"""A line's sounds: what they are, by which letters they are said, and when."""
import numpy as np
import pytest

from palladion.narration import sounds as S


def _said(word, **how):
    return " ".join(s.rstrip("012") for s, _, _ in S.said(word, **how))


@pytest.mark.parametrize("word, sounds", [
    ("knight", "N AY T"), ("though,", "DH OW"), ("box", "B AA K S"), ("isn't", "IH Z AH N T"), ("Seed-san", "S IY D S AE N"), ("\"Really?\"", "R IH L IY"),
    ("25", "T W EH N T IY F AY V"), ("TV", "T IY V IY"), ("Zorble", "Z AO R B AH L"), ("안녕", "AA N N Y AO NG"), ("がっこう", "G AA K AO UW"), ("—", "")])
def test_words_have_their_sounds(word, sounds):
    assert _said(word) == sounds


def test_a_line_that_is_written_as_it_is_spoken():
    assert not S.is_english("Buongiorno signora, come sta oggi") and S.is_english("Good morning, how are you?")
    assert _said("grün", english=False) == "G R UE N"


@pytest.mark.parametrize("word", "through circumference women one people squared x-ray don't O'Neill's Mississippi naïve".split())
def test_every_letter_goes_with_a_sound_in_order(word):
    """So letters' times are the sounds': none goes back, and none lies outside the word."""
    spans = [(a, b) for _, a, b in S.said(word)]
    assert all(0 <= a < b <= len(word) for a, b in spans)
    assert all(a <= c and b <= d for (a, b), (c, d) in zip(spans, spans[1:]))


def _word(w, c0, t0, t1):
    return {"w": w, "c0": c0, "c1": c0 + len(w), "t0": round(t0 * S.FLICKS), "t1": round(t1 * S.FLICKS)}


def test_sounds_are_timed_by_letters_and_without_them_fill_their_word():
    words = [_word("big", 0, 0, .3), _word("map", 4, .5, .8)]
    letters = [(0, .05), (.05, .2), (.2, .3), (.3, .5), (.5, .62), (.62, .7), (.7, .8)]
    got = S.spoken(words, letters, until=1.0)
    assert [(s.name, round(s.start, 3), round(s.end, 3)) for s in got] == [("B", 0, .05), ("IH", .05, .2), ("G", .2, .3), ("-", .3, .5), ("M", .5, .62), ("AE", .62, .7), ("P", .7, .8), ("-", .8, 1.0)]
    got = [s for s in S.spoken(words) if s.word == 0]
    assert got[0].start == 0 and abs(got[-1].end - .3) < 1e-9 and got[1].end - got[1].start > got[0].end - got[0].start


def test_lips_close_where_the_voice_is_shut_off():
    """The letters have "p" late, at .5; the voice is silent from .42 to .5."""
    rate, t = 16000, np.arange(16000) / 16000
    loud = np.where((t > .42) & (t < .5), 0, .5) * np.sin(2 * np.pi * 180 * t)
    level = S.loudness((loud * 32000).astype("<i2").tobytes(), rate)
    got = S.heard([S.Sound("AA", 0, .5, 1, 0), S.Sound("P", .5, .56, 0, 0), S.Sound("AA", .56, 1, 0, 0)], level)
    assert .40 < got[1].start < .45 and .49 < got[1].end < .53 and got[2].start == got[1].end
    assert got[0].loud > .9 and level[46] < .2
    # A gap between two words in which the voice goes on is none, and one of silence is.
    got = S.heard([S.Sound("AA", 0, .2, 1, 0), S.Sound("-", .2, .3), S.Sound("AA", .3, .42, 1, 1), S.Sound("-", .42, .5), S.Sound("AA", .5, 1, 1, 2)], level)
    assert [s.name for s in got] == ["AA", "AA", "-", "AA"]
    assert S.loudness(bytes(3200), rate) is None


def test_numbers_and_signs_are_said_as_they_are_read():
    say = lambda w: " ".join(n.rstrip("012") for n, _, _ in S.said(w))  # noqa: E731
    word = lambda *ws: " ".join(n.rstrip("012") for w in ws for n in S._known(w))  # noqa: E731
    for w, read in {"10%": "ten percent", "1995": "nineteen ninety five", "1905.": "nineteen oh five", "3rd": "third", "21st": "twenty first", "1,250": "one thousand two hundred fifty", "3.14": "three point one four",
                    "1990s": "nineteen nineties", "$5.20": "five dollars twenty", "90°": "ninety degrees", "Dr.": "doctor", "5km": "five kilometers", "2": "two"}.items():
        assert say(w) == word(*read.split()), w


def test_other_writings_with_digits_and_letters_among_them():
    opens = lambda w, **how: [n for n, _, _ in S.said(w, **how) if n.rstrip("012") in S.VOWELS or n.rstrip("012") in S.GLIDES]  # noqa: E731
    assert len(opens("人々は、とても元気です。")) > 9 and len(opens("3時に来てください。")) > 8 and len(opens("私はJRで行きます。")) > 8
    assert [n for n, _, _ in S.said("3시에")] == [n for n, _, _ in S.said("세시에")] and S.said("3시에")[0][1:] == (0, 1)
    assert [n for n, _, _ in S.said("25분")] == [n for n, _, _ in S.said("이십오분")]
    for w, n in {"está": 2, "così": 2, "très": 1, "été": 2, "à": 1, "È": 1, "mañana": 3}.items():
        assert len(opens(w, english=False)) == n, w


@pytest.mark.parametrize("text", ["Es ist mein Bruder. Er kommt nach Hause!", "C'est mon frère. Il rentre à la maison !", "Es mi hermano. ¡Vuelve a casa!", "La vita è bella.", "Ich liebe dich.", "Je ne sais pas."])
def test_a_line_of_another_language_is_no_english(text):
    assert not S.is_english(text)


@pytest.mark.parametrize("text", ["My box is empty.", "The café in La Jolla is closed.", "Hello!", "Take a circle of radius r.", "He's coming home!", "Die hard fans of Van Gogh are here."])
def test_a_line_of_english_is(text):
    assert S.is_english(text)
