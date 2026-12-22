"""Estimated speech for a narrated scene that has not been synthesized yet (`--rehearse`).

An unbought image has its placeholder plate; this is the same for a sentence. A narration whose
request no lock entry answers gets a silent recording of an estimated length with estimated word
times, so cues resolve and the staging, pacing and lint can be judged before anything is spent,
and again after an edit. Where the lock does hold the recording and only its audio is missing
from this machine's store, the recorded times are used, over silence.

The entry made here is never written to a lock directory and does not bind the request
(`Narration.bound` stays false): a run without `--rehearse` stops as unbound.
"""

from __future__ import annotations

import unicodedata

FLICKS_PER_SECOND = 705_600_000
_RATE = 8000  # the silence's; nothing hears it

# Seconds per word, per letter, and at a comma or a sentence's end. Fitted to 16 recordings of
# one voice (981 words) and rounded. The voice's own pace varies by about a tenth from one
# recording to the next, so closer constants would only fit these: the 14 of 6 to 33 seconds
# come out up to 11% long or short, the two in `examples/` 7% and 10% short.
_WORD, _LETTER, _COMMA, _STOP = .07, .047, .26, .60
_WIDE = 3.5  # a Hangul, kana or Han character is a syllable or more, not a letter (a rough value)
_VOICED = .7  # the part of a word's step that is the word, the rest the gap after it


def estimate(spec: dict) -> tuple[list[dict], int]:
    """`(words, duration)` for a speech request's spec, as a lock entry holds them (times in
    flicks from the first sample). The duration is on a half-second step, so that rehearsing
    many wordings keeps few silent files."""
    from palladion_materializer.formats.speech import tokens

    try:  # a setting the manifest refuses is refused there, by name, before anything is built
        speed = min(2., max(.5, float((spec.get("settings") or {}).get("speed", 1))))
    except (AttributeError, TypeError, ValueError):
        speed = 1.
    t, words = 0., []
    for c0, c1, token in tokens(spec["text"]):
        letters = sum(_WIDE if unicodedata.east_asian_width(c) in "WF" else 1. for c in token if c.isalnum())
        step = (_WORD + _LETTER * letters) / speed
        end = token.rstrip("\"'”’)]»")[-1:]
        words.append({"c0": c0, "c1": c1, "t0": _flicks(t), "t1": _flicks(t + _VOICED * step), "w": token})
        t += step + (_STOP if end and end in ".?!…。？！" else _COMMA if end and end in ",;:—、，" else 0.) / speed
    half = FLICKS_PER_SECOND // 2
    return words, max(1, -(-_flicks(t) // half)) * half


def _flicks(seconds: float) -> int:
    return round(seconds * FLICKS_PER_SECOND)


def stand_in(request: dict, status, store) -> tuple[dict, str] | None:
    """`(entry, how)` for a narration its lock directory leaves unbound, its silence put in
    `store`; `how` is `recorded` or `estimated`. None where the entry is refused for a reason a
    synthesis would not repair (another kind's asset under this id, a damaged blob)."""
    from palladion_materializer.codes import LOCK_BLOB_MISSING
    from palladion_materializer.formats import request_hash
    from palladion_materializer.formats.speech import samples_to_flicks, wav_header
    from palladion_materializer.formats.status import UNBOUND

    if status.status not in (UNBOUND, LOCK_BLOB_MISSING):
        return None
    entry = status.entry
    if entry is not None and entry["request_hash"] == request_hash(request):
        media, speech, how = entry["media"], entry["speech"], "recorded"
    else:
        words, duration = estimate(request["spec"])
        samples = duration * _RATE // FLICKS_PER_SECOND
        media = {"sample_rate": _RATE, "channels": 1, "samples": samples,
                 "duration_flicks": samples_to_flicks(samples, _RATE)}
        speech, how = {"words": words, "timestamps": {"trust": "cue", "source": "estimate"}}, "estimated"
    data = 2 * media["channels"] * media["samples"]
    wav = wav_header(data, media["sample_rate"], media["channels"]) + bytes(data)
    return {"blob": store.put_bytes(wav), "size": len(wav), "media": media, "speech": speech}, how


def asked_for() -> bool:
    """Whether this process's command line rehearses: a scene script declares its narration, and
    may read its length, before `palladion.run` reads the flags."""
    from palladion.core.invocation import scene_script

    if scene_script() is None:
        return False
    from palladion.runner import FlagError, main_flags

    try:
        return main_flags(strict=False).rehearse
    except FlagError:  # run reports it
        return False


__all__ = ["estimate", "stand_in", "asked_for"]
