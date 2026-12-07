#!/usr/bin/env python3
"""Forced alignment against S4's hand labels, scored by the trust bar of C6-D11.

usage: uv run --extra align python scripts/measure_alignment.py [--elevenlabs] [--out FILE]

Scores word onsets (the start of each labelled word's first character run) from:
``mms+lexicon`` (the materializer's fallback, ``palladion_materializer.align``),
``mms`` (the same aligner reading the text as written, ``S4``'s method, as a check of
this pipeline against ``S4``'s published rates) and, with ``--elevenlabs``,
ElevenLabs' ``POST /v1/forced-alignment`` (one paid call per segment; replies cached
under ``~/.local/share/palladion-c6/el/fa/`` so a rerun spends nothing).

Labels are ``S4``'s committed ones (``git show spike/s4:spikes/s4/data/narration/…``),
scored after the second look (``corrections.tsv``), as the bar's reference rates
were, and also as first labelled. Audio and replies: ``S4``'s work directory. The bar,
registered before any run: at least 85 % of the 28 letter-name words and at least 90 %
of the 125-word uniform sample within 100 ms; below either, ``caption``.
"""

from __future__ import annotations

import argparse
import json
import statistics
import subprocess
import sys
from dataclasses import replace
from decimal import Decimal
from pathlib import Path

from palladion_materializer.align import lexicon, mms
from palladion_materializer.formats.speech import FLICKS_PER_SECOND, pcm_to_wav

NARR = Path("~/.local/share/palladion-spikes/s4-work/narr").expanduser()
CACHE = Path("~/.local/share/palladion-c6/el/fa").expanduser()
SECRET = Path("~/.config/claude-secrets/ELEVENLABS_API_KEY").expanduser()
LETTER = {"x", "X", "f", "F", "n", "a", "A", "b", "k", "d"}  # narr_eval.py's set; a label's note says "letter"
BAR = {"letters": Decimal("0.85"), "uniform": Decimal("0.90")}


def committed(name: str) -> str:
    return subprocess.run(["git", "show", f"spike/s4:spikes/s4/data/narration/{name}"],
                          check=True, capture_output=True, text=True).stdout


def labels(corrected: bool) -> list[dict]:
    sample = json.loads(committed("sample.json"))
    hand = {}
    for line in committed("hand.tsv").splitlines():
        if line.startswith("#") or not line.strip():
            continue
        i, ms, conf, note = line.split("\t")
        hand[int(i)] = (int(ms), conf, note)
    if corrected:
        for line in committed("corrections.tsv").splitlines():
            if line.startswith("#") or not line.strip():
                continue
            i, ms, _why = line.split("\t")
            hand[int(i)] = (int(ms),) + hand[int(i)][1:]
    out = []
    for it in sample:
        ms, conf, note = hand[it["id"]]
        out.append(dict(it, hand=Decimal(str(it["win0"])) + Decimal(ms) / 1000, conf=conf,
                        letter=it["word"] in LETTER and "letter" in note))
    return out


def mms_onsets(seg: str, text: str, assisted: bool) -> dict[int, Decimal]:
    """Onset (s) of each unit by its first code point, from MMS_FA with or without the lexicon."""
    units = lexicon.units(text)
    if not assisted:
        units = [replace(u, spoken=lexicon._plain(u.text) if any(c.isalpha() for c in u.text) else "") for u in units]
    pcm = (NARR / f"{seg}.pcm").read_bytes()
    spans, _ = mms.align(pcm, 24000, units)
    return {u.c0: Decimal(s[0]) / FLICKS_PER_SECOND for u, s in zip(units, spans) if s is not None}


def elevenlabs_onsets(seg: str, text: str) -> dict[int, Decimal]:
    from palladion_materializer.adapters.elevenlabs import forced_alignment_reply

    CACHE.mkdir(parents=True, exist_ok=True)
    cached = CACHE / f"{seg}.json"
    if not cached.exists():
        wav = pcm_to_wav((NARR / f"{seg}.pcm").read_bytes(), 24000)
        r = forced_alignment_reply(SECRET, wav, f"{seg}.wav", text)
        record = {"status": r.status, "request-id": r.headers.get("request-id"), "headers": {
            k: v for k, v in r.headers.items() if k in ("request-id", "character-cost", "x-character-count", "content-type")}}
        if r.status != 200:
            sys.exit(f"{seg}: HTTP {r.status}: {r.body[:300]!r}")
        cached.write_bytes(r.body)
        (CACHE / f"{seg}.meta.json").write_text(json.dumps(record, sort_keys=True))
    reply = json.loads(cached.read_bytes(), parse_float=Decimal)
    chars = reply["characters"]
    joined = "".join(c["text"] for c in chars)
    if joined != text:  # map by walking the text: each reply character to the next equal code point
        out, j = {}, 0
        for c in chars:
            k = text.find(c["text"], j)
            if k < 0:
                continue
            out[k] = Decimal(c["start"])
            j = k + len(c["text"])
        return out
    pos, out = 0, {}
    for c in chars:
        out[pos] = Decimal(c["start"])
        pos += len(c["text"])
    return out


def score(rows: list[dict]) -> dict:
    def rate(sel):
        within = sum(1 for r in sel if abs(r["err_ms"]) <= 100)
        return {"n": len(sel), "within_100ms": within, "rate": str((Decimal(within) / len(sel)).quantize(Decimal("0.001"))),
                "median_ms": str(Decimal(statistics.median(r["err_ms"] for r in sel)).quantize(Decimal("0.1"))),
                "p95_abs_ms": str(round(sorted(abs(r["err_ms"]) for r in sel)[int(0.95 * (len(sel) - 1))], 1))}
    letters = [r for r in rows if r["letter"]]
    uniform = [r for r in rows if r["uniform"]]
    out = {"letters": rate(letters), "uniform": rate(uniform), "all": rate(rows)}
    meets = all(Decimal(out[k]["rate"]) >= BAR[k] for k in BAR)
    out["trust"] = "cue" if meets else "caption"
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--elevenlabs", action="store_true", help="also score ElevenLabs' forced alignment (paid once per segment)")
    ap.add_argument("--out")
    args = ap.parse_args()
    segs = sorted({it["seg"] for it in labels(True)})
    texts = {s: json.loads((NARR / f"{s}.json").read_text())["request"]["text"] for s in segs}
    pw = {s: json.loads((NARR / f"{s}.provider_words.json").read_text()) for s in segs}
    methods = {"mms+lexicon": lambda s: mms_onsets(s, texts[s], True), "mms": lambda s: mms_onsets(s, texts[s], False)}
    if args.elevenlabs:
        methods["elevenlabs"] = lambda s: elevenlabs_onsets(s, texts[s])
    onsets = {m: {s: f(s) for s in segs} for m, f in methods.items()}
    report: dict = {"aligner": mms.aligner_id(), "lexicon": lexicon.LEXICON_ID, "bar": {k: str(v) for k, v in BAR.items()}}
    for corrected in (True, False):
        items = labels(corrected)
        key = "second_look" if corrected else "first_pass"
        report[key] = {}
        for m in methods:
            rows = []
            for it in items:
                char = pw[it["seg"]][it["i"]]["char"]
                est = onsets[m][it["seg"]].get(char)
                if est is None:
                    sys.exit(f"{m}: no onset for #{it['id']} {it['word']!r} at {it['seg']}:{char}")
                rows.append(dict(id=it["id"], word=it["word"], letter=it["letter"], uniform=it["uniform"],
                                 err_ms=float((est - it["hand"]) * 1000)))
            report[key][m] = score(rows)
            if corrected:
                report.setdefault("errors_ms", {})[m] = {r["id"]: round(r["err_ms"], 1) for r in rows}
    text = json.dumps(report, indent=1, sort_keys=True)
    if args.out:
        Path(args.out).write_text(text + "\n")
    print(json.dumps({k: report[k] for k in ("aligner", "lexicon", "bar", "second_look", "first_pass")}, indent=1, sort_keys=True))


if __name__ == "__main__":
    main()
