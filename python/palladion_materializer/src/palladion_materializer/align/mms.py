"""torchaudio's ``MMS_FA`` (wav2vec2 CTC, 20 ms frames), as ``S4`` measured it; imports torch.

Only ``align.forced_alignment`` imports this module, and only when it runs: torch and
torchaudio come with the optional extra ``align``. The weights are fetched into
torch's hub cache on first use.
"""

from __future__ import annotations

import warnings
from decimal import Decimal

import torch
import torchaudio
from torchaudio.pipelines import MMS_FA as BUNDLE

from ..formats.jsonio import dump_bytes
from ..formats.speech import FLICKS_PER_SECOND
from .lexicon import LEXICON_ID, Unit

_model = None


def aligner_id() -> str:
    return f"torchaudio-{torchaudio.__version__.split('+')[0]}/MMS_FA"


def _get_model():
    global _model
    if _model is None:
        _model = BUNDLE.get_model(with_star=False).eval()
    return _model


def _flicks(frame: int, frames: int, samples: int, sample_rate: int) -> int:
    """Emission frame boundary ``frame`` in Flicks from the first sample (rounded half to even)."""
    q, r = divmod(frame * samples * FLICKS_PER_SECOND, frames * sample_rate)
    d = frames * sample_rate
    return q + (1 if 2 * r > d or (2 * r == d and q % 2) else 0)


def align(pcm: bytes, sample_rate: int, unit_list: list[Unit]) -> tuple[list[tuple[int, int] | None], bytes]:
    """Per-unit ``(t0, t1)`` in Flicks (``None`` for a unit with no spoken form) and the aligner's output."""
    samples = len(pcm) // 2
    words, owner = [], []
    for k, u in enumerate(unit_list):
        for w in u.spoken.split():
            words.append(w)
            owner.append(k)
    frames_per_unit: list[list[int] | None] = [None] * len(unit_list)
    scores: list[list[float]] = [[] for _ in unit_list]
    frames = 0
    if words:
        wave = torch.frombuffer(bytearray(pcm[: 2 * samples]), dtype=torch.int16).to(torch.float32).div(32768.0)
        wave = torchaudio.functional.resample(wave.unsqueeze(0), sample_rate, BUNDLE.sample_rate)
        with torch.inference_mode(), warnings.catch_warnings():
            # 2.8 announces the CTC aligner's removal in 2.9; the extra pins < 2.9.
            warnings.filterwarnings("ignore", message=r".*forced_align has been deprecated", category=UserWarning)
            emission, _ = _get_model()(wave)
            spans = BUNDLE.get_aligner()(emission[0], BUNDLE.get_tokenizer()(words))
        frames = emission.size(1)
        for word_spans, k in zip(spans, owner, strict=True):
            f0, f1 = word_spans[0].start, word_spans[-1].end
            cur = frames_per_unit[k]
            frames_per_unit[k] = [f0, f1] if cur is None else [min(cur[0], f0), max(cur[1], f1)]
            scores[k] += [float(t.score) for t in word_spans for _ in range(len(t))]
    out_spans = [
        None if f is None else (_flicks(f[0], frames, samples, sample_rate), _flicks(f[1], frames, samples, sample_rate))
        for f in frames_per_unit
    ]
    output = {
        "format": "palladion.alignment/1", "aligner": aligner_id(), "lexicon": LEXICON_ID,
        "sample_rate": sample_rate, "samples": samples, "frames": frames,
        "units": [
            {"c0": u.c0, "c1": u.c1, "text": u.text, "spoken": u.spoken,
             "f0": None if f is None else f[0], "f1": None if f is None else f[1],
             "score": str(Decimal(sum(s) / len(s)).quantize(Decimal("0.001"))) if s else None}
            for u, f, s in zip(unit_list, frames_per_unit, scores, strict=True)
        ],
    }
    return out_spans, dump_bytes(output)
