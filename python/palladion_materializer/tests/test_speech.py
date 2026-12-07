import io
import wave
from decimal import Decimal

import pytest

from palladion_materializer.formats.speech import (
    FLICKS_PER_SECOND,
    parse_wav_header,
    pcm_to_wav,
    samples_to_flicks,
    seconds_to_flicks,
    speech_media,
    tokens,
    words_from_alignment,
)


def test_wav_is_fixed_header_over_unchanged_pcm():
    pcm = bytes(range(256)) * 10
    wav = pcm_to_wav(pcm, 24000)
    assert len(wav) == 44 + len(pcm) and wav[44:] == pcm
    assert parse_wav_header(wav) == {"sample_rate": 24000, "channels": 1, "bits": 16, "data_size": len(pcm)}
    with wave.open(io.BytesIO(wav)) as w:  # the standard library reads it as a WAV
        assert (w.getframerate(), w.getnchannels(), w.getsampwidth(), w.getnframes()) == (24000, 1, 2, len(pcm) // 2)
        assert w.readframes(w.getnframes()) == pcm


def test_parse_wav_header_refuses_other_layouts():
    wav = bytearray(pcm_to_wav(b"\0\0" * 4, 24000))
    wav[36:40] = b"LIST"
    with pytest.raises(ValueError):
        parse_wav_header(bytes(wav))
    with pytest.raises(ValueError):
        parse_wav_header(b"RIFF")


def test_flicks():
    assert FLICKS_PER_SECOND == 705_600_000
    # C6-D7's example is S4's segment 1: "Here" ends at 0.232 s, "is" starts at 0.279 s.
    assert seconds_to_flicks(Decimal("0.232")) == 163699200
    assert seconds_to_flicks(0.279) == 196862400
    assert seconds_to_flicks("0.36") == 254016000
    assert samples_to_flicks(1356417, 24000) == 39878659800
    assert samples_to_flicks(1, 44100) == 16000
    assert speech_media(2712834, 24000) == {
        "container": "wav", "codec": "pcm_s16le", "sample_rate": 24000, "channels": 1,
        "samples": 1356417, "duration_flicks": 39878659800,
    }
    with pytest.raises(ValueError):
        speech_media(3, 24000)


def test_tokens_are_whitespace_delimited_code_point_ranges():
    text = "  π is\tf(x),  k-th —\nend. "
    assert tokens(text) == [(2, 3, "π"), (4, 6, "is"), (7, 12, "f(x),"), (14, 18, "k-th"), (19, 20, "—"), (21, 25, "end.")]
    assert [t for _, _, t in tokens(text)] == text.split()


def test_words_time_first_to_last_letter_or_digit():
    text = '"Hi," — x2'
    starts = [Decimal(i) / 10 for i in range(len(text))]
    ends = [Decimal(i + 1) / 10 for i in range(len(text))]
    words = words_from_alignment(text, list(text), starts, ends)
    f = seconds_to_flicks
    assert words == [
        {"c0": 0, "c1": 5, "t0": f("0.1"), "t1": f("0.3"), "w": '"Hi,"'},  # H .. i, quote and comma excluded
        {"c0": 6, "c1": 7, "t0": f("0.6"), "t1": f("0.7"), "w": "—"},  # no letter: the whole token
        {"c0": 8, "c1": 10, "t0": f("0.8"), "t1": f("1.0"), "w": "x2"},
    ]


@pytest.mark.parametrize(
    "chars",
    [list("ab c") + ["d"], list("ab d"), ["ab", " ", "c"]],
)
def test_words_refuse_alignment_not_one_to_one(chars):
    n = len(chars)
    with pytest.raises(ValueError):
        words_from_alignment("ab c", chars, ["0"] * n, ["0"] * n)
