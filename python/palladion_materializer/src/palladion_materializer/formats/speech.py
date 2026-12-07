"""Speech asset pieces of the lockfile (C6-D7, C6-D11): the WAV blob and word timestamps.

The blob is the provider's PCM under a fixed 44-byte header. ``words`` are the
whitespace-delimited tokens of the spoken text: ``c0``/``c1`` the half-open range
of the token in code points, ``t0`` the start of its first letter or digit and
``t1`` the end of its last, in integer Flicks from the first sample.
"""

from __future__ import annotations

import struct
from decimal import ROUND_HALF_EVEN, Decimal
from typing import Sequence

FLICKS_PER_SECOND = 705_600_000
WAV_HEADER_SIZE = 44


def wav_header(data_size: int, sample_rate: int, channels: int = 1, bits: int = 16) -> bytes:
    """The fixed 44-byte RIFF/WAVE header for ``data_size`` bytes of PCM."""
    block_align = channels * bits // 8
    return struct.pack(
        "<4sI4s4sIHHIIHH4sI",
        b"RIFF",
        36 + data_size,
        b"WAVE",
        b"fmt ",
        16,
        1,  # PCM
        channels,
        sample_rate,
        sample_rate * block_align,
        block_align,
        bits,
        b"data",
        data_size,
    )


def pcm_to_wav(pcm: bytes, sample_rate: int, channels: int = 1) -> bytes:
    """Wrap 16-bit little-endian PCM in the fixed header; the PCM bytes are unchanged."""
    return wav_header(len(pcm), sample_rate, channels) + pcm


def parse_wav_header(header: bytes) -> dict:
    """Read the fixed 44-byte header; raises ``ValueError`` for any other layout."""
    if len(header) < WAV_HEADER_SIZE:
        raise ValueError("shorter than a 44-byte WAV header")
    (riff, riff_size, wave, fmt, fmt_size, audio_format, channels, sample_rate, byte_rate,
     block_align, bits, data, data_size) = struct.unpack("<4sI4s4sIHHIIHH4sI", header[:WAV_HEADER_SIZE])
    if (riff, wave, fmt, data) != (b"RIFF", b"WAVE", b"fmt ", b"data") or fmt_size != 16 or audio_format != 1:
        raise ValueError("not a fixed-layout PCM WAV header")
    if riff_size != 36 + data_size or block_align != channels * bits // 8 or byte_rate != sample_rate * block_align:
        raise ValueError("inconsistent WAV header")
    return {"sample_rate": sample_rate, "channels": channels, "bits": bits, "data_size": data_size}


def samples_to_flicks(samples: int, sample_rate: int) -> int:
    """Duration of ``samples`` frames in Flicks, rounded half to even."""
    q, r = divmod(samples * FLICKS_PER_SECOND, sample_rate)
    return q + (1 if 2 * r > sample_rate or (2 * r == sample_rate and q % 2) else 0)


def speech_media(pcm_size: int, sample_rate: int, channels: int = 1) -> dict:
    """``media`` of a speech entry whose blob is ``pcm_size`` bytes of s16le PCM in the fixed header."""
    frame = 2 * channels
    if pcm_size % frame:
        raise ValueError(f"PCM size {pcm_size} is not a whole number of {frame}-byte frames")
    samples = pcm_size // frame
    return {
        "container": "wav",
        "codec": "pcm_s16le",
        "sample_rate": sample_rate,
        "channels": channels,
        "samples": samples,
        "duration_flicks": samples_to_flicks(samples, sample_rate),
    }


def seconds_to_flicks(seconds: Decimal | str | int | float) -> int:
    """Seconds as the provider wrote them (a decimal) to integer Flicks, rounded half to even.

    A float is read through its shortest repr, which recovers the provider's decimal
    for the millisecond values ElevenLabs returns; pass a ``Decimal`` (parse the reply
    with ``parse_float=Decimal``) to avoid floats entirely.
    """
    value = seconds if isinstance(seconds, Decimal) else Decimal(str(seconds))
    return int((value * FLICKS_PER_SECOND).to_integral_value(rounding=ROUND_HALF_EVEN))


def tokens(text: str) -> list[tuple[int, int, str]]:
    """Whitespace-delimited tokens of ``text`` as ``(c0, c1, token)`` in code points.

    Whitespace is what ``str.isspace`` says it is, the same rule as ``str.split()``.
    """
    out: list[tuple[int, int, str]] = []
    start = None
    for i, ch in enumerate(text):
        if ch.isspace():
            if start is not None:
                out.append((start, i, text[start:i]))
                start = None
        elif start is None:
            start = i
    if start is not None:
        out.append((start, len(text), text[start:]))
    return out


def _timed_span(token: str) -> tuple[int, int]:
    """Offsets within the token of its first and last letter or digit.

    A token with no letter or digit (a lone dash) is timed over all of its characters.
    """
    alnum = [i for i, ch in enumerate(token) if ch.isalnum()]
    return (alnum[0], alnum[-1]) if alnum else (0, len(token) - 1)


def words_from_alignment(
    text: str,
    characters: Sequence[str],
    starts: Sequence[Decimal | str | int | float],
    ends: Sequence[Decimal | str | int | float],
) -> list[dict]:
    """Words from a per-character alignment that maps one-to-one onto ``text``.

    Raises ``ValueError`` when it does not (one character per entry, joining to the
    text): that is the case where forced alignment is the fallback (C6-D11).
    """
    if not (len(characters) == len(starts) == len(ends) == len(text)):
        raise ValueError(
            f"alignment has {len(characters)} characters, {len(starts)} starts, {len(ends)} ends "
            f"for a text of {len(text)} code points"
        )
    if any(len(c) != 1 for c in characters) or "".join(characters) != text:
        raise ValueError("alignment characters do not map one-to-one onto the text")
    words = []
    for c0, c1, tok in tokens(text):
        first, last = _timed_span(tok)
        words.append(
            {
                "c0": c0,
                "c1": c1,
                "t0": seconds_to_flicks(starts[c0 + first]),
                "t1": seconds_to_flicks(ends[c0 + last]),
                "w": tok,
            }
        )
    return words
