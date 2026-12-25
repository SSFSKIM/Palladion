"""A line's sounds: what they are, by which letters they are said, and when."""
import numpy as np
import pytest

from palladion.narration import sounds as S


def _said(word, **how):
    return " ".join(s.rstrip("012") for s, _, _ in S.said(word, **how))


@pytest.mark.parametrize("word, sounds", [
    ("knight", "N AY T"), ("though,", "DH OW"), ("box", "B AA K S"), ("isn't", "IH Z AH N T"), ("Seed-san", "S IY D S AE N"), ("\"Really?\"", "R IH L IY"),
    ("25", "T UW F AY V"), ("TV", "T IY V IY"), ("Zorble", "Z AO R B AH L"), ("안녕", "AA N N Y AO NG"), ("がっこう", "G AA K AO UW"), ("—", "")])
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
