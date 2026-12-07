"""Forced alignment, the fallback for word timestamps (C6-D11).

``forced_alignment(pcm, sample_rate, text)`` aligns 16-bit mono PCM against the
request text read through the pronunciation lexicon (``lexicon``) and returns the
entry's ``speech`` block (without ``alignment_blob``) and the aligner's output, the
bytes stored as the alignment blob. The aligner is torchaudio's ``MMS_FA``
(``mms``), behind the optional extra ``align`` (``uv sync --extra align``): nothing
else in the package imports torch.

``TRUST`` is the trust level this aligner earned on ``S4``'s hand labels against the
bar of C6-D11 (registered before the run): ``cue`` only if at least 85 % of the 28
letter-name words and 90 % of the 125-word uniform sample land within 100 ms.
Measured by ``scripts/measure_alignment.py`` (M3; the evidence ledger has the
tables): 23 of 28 letter-name words (82.1 %) and 115 of 125 uniform words (92.0 %)
within 100 ms, so ``caption``: a cue on these words raises ``UNTRUSTED_WORD_TIMESTAMPS``.
"""

from __future__ import annotations

from .lexicon import LEXICON_ID, Unit, units

TRUST = "caption"


class AlignerUnavailable(OSError):
    """The ``align`` extra (torch, torchaudio) is not installed here."""


def words_from_units(text: str, spans: list[tuple[int, int] | None], unit_list: list[Unit]) -> list[dict]:
    """The entry's words from per-unit ``(t0, t1)`` in Flicks (``None``: not aligned).

    A token's ``t0`` is its first aligned unit's start and ``t1`` its last aligned
    unit's end; a token with no aligned unit is zero-length at the end of the token
    before it (or at 0).
    """
    from ..formats.speech import tokens

    per_token: dict[int, list[tuple[int, int]]] = {}
    for u, span in zip(unit_list, spans, strict=True):
        if span is not None:
            per_token.setdefault(u.token, []).append(span)
    words, last = [], 0
    for ti, (c0, c1, tok) in enumerate(tokens(text)):
        got = per_token.get(ti)
        t0, t1 = (got[0][0], got[-1][1]) if got else (last, last)
        words.append({"c0": c0, "c1": c1, "t0": t0, "t1": t1, "w": tok})
        last = t1
    return words


def forced_alignment(pcm: bytes, sample_rate: int, text: str) -> tuple[dict, bytes]:
    """``(speech block without alignment_blob, aligner output bytes)`` for s16le mono ``pcm``."""
    try:
        from . import mms
    except ImportError as e:
        raise AlignerUnavailable(f"forced alignment needs the 'align' extra (torch, torchaudio): {e}") from None
    unit_list = units(text)
    spans, output = mms.align(pcm, sample_rate, unit_list)
    speech = {
        "timestamps": {"source": "forced_alignment", "trust": TRUST, "aligner": mms.aligner_id(), "lexicon": LEXICON_ID},
        "words": words_from_units(text, spans, unit_list),
    }
    return speech, output


__all__ = ["LEXICON_ID", "TRUST", "AlignerUnavailable", "forced_alignment", "units", "words_from_units"]
