"""Opt-in checks against ElevenLabs and R2 (``uv run pytest -m real``); they spend credits.

The production path (the CLI in subprocesses) against a fresh ``$PALLADION_HOME``
and the ``palladion-blobs`` bucket, through ``test_real_openrouter``'s ``real``
fixture (R2 clean-up of only what the test created). Each test records what it
spent, the account's credits before and after (``/v1/user/subscription``) and its
ledger's report in ``~/.local/share/palladion-c6/real-evidence.jsonl``.
"""

from __future__ import annotations

import json
import random
import time
from decimal import Decimal

import pytest
from helpers import manifest, outcomes
from test_real_openrouter import evidence, real, record_row, secret  # noqa: F401 - ``real`` is a fixture

from palladion_materializer.adapters.http import request
from palladion_materializer.formats import read_lock
from palladion_materializer.formats.speech import FLICKS_PER_SECOND, seconds_to_flicks

pytestmark = pytest.mark.real

API = "https://api.elevenlabs.io"
VOICE = "JBFqnCBsd6RMkjVDRZzb"  # S4's voice (premade)
NUMBERS = ("one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve",
           "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen", "twenty")


def nonce() -> str:
    """Five spoken numbers (3.2 million choices): the text, so the audio and its alignment, are this run's alone.

    Same text and seed gave the same alignment bytes on two runs (measured), and the
    bucket's clean-up deletes only content unique to the run (``tests/r2.py``).
    """
    return " ".join(random.choice(NUMBERS) for _ in range(5))


def el(path: str, timeout: float = 120):
    return request("GET", API + path, headers={"xi-api-key": secret("ELEVENLABS_API_KEY").read_text().strip()}, timeout=timeout)


def credits_used() -> int:
    r = el("/v1/user/subscription")
    assert r.status == 200, r.status
    return json.loads(r.body)["character_count"]


@pytest.fixture
def speech_env(real):  # noqa: F811
    real.extra_env["PALLADION_ELEVENLABS_KEY_FILE"] = str(secret("ELEVENLABS_API_KEY"))
    (real.home / "config.json").write_text(json.dumps({"accounts": {"openrouter": "main", "elevenlabs": "studio"}}))
    real.credits_before = credits_used()
    yield real
    for r in real.rows():  # the alignment blob was pushed too; unique to the run (the text carries a nonce)
        if r["speech"]:
            real.extra_blobs.append(json.loads(r["speech"])["alignment_blob"])
    report = json.loads(real.cli("ledger", "report").stdout or "[]")
    evidence(test="ledger-report", report=report, credits_before=real.credits_before, credits_after=credits_used())


def narration(rid: str, text: str) -> dict:
    return {"id": rid, "kind": "speech",
            "spec": {"provider": "elevenlabs", "model": "eleven_multilingual_v2", "voice": VOICE, "text": text,
                     "language": "en", "seed": 42}}


def _check_words(entry: dict, last_end_s: Decimal) -> int:
    """C6-D11's acceptance: the last character ends within 5 ms of the audio; every word lies inside it."""
    end = entry["media"]["duration_flicks"]
    gap = abs(end - seconds_to_flicks(last_end_s))
    assert gap <= FLICKS_PER_SECOND * 5 // 1000, gap
    assert all(0 <= w["t0"] <= w["t1"] <= end for w in entry["speech"]["words"])
    return gap


def _ms(flicks: int) -> str:
    return str((Decimal(flicks) * 1000 / FLICKS_PER_SECOND).quantize(Decimal("0.001")))


def _history(item_id: str) -> dict:
    r = el(f"/v1/history/{item_id}")
    assert r.status == 200
    return json.loads(r.body, parse_float=Decimal)


def test_an_utterance_is_locked_as_audio_alignment_and_words_in_one_entry(speech_env):
    text = (f"Check {nonce()}. Here is the graph of f of x equals x squared. At x equals two, the slope of the "
            "tangent line is four.")
    m, lock = speech_env.checkout("a", manifest(narration("narr/slope", text)))
    p = speech_env.cli("materialize", "--manifest", m, "--lock-dir", lock)
    assert outcomes(p)["narr/slope"]["outcome"] == "locked", p.stdout + p.stderr
    row = record_row(speech_env, "speech-locked", "narr/slope")
    entry = read_lock(lock).assets["narr/slope"]
    sp = entry["speech"]
    assert sp["timestamps"] == {"source": "provider", "trust": "cue", "aligner": None, "lexicon": None}
    alignment = json.loads((speech_env.home / "blobs" / "sha256" / sp["alignment_blob"][7:9] / sp["alignment_blob"][7:]).read_bytes(),
                           parse_float=Decimal)
    assert "".join(alignment["characters"]) == text  # the reply's alignment as delivered, one-to-one onto the text
    gap = _check_words(entry, alignment["character_end_times_seconds"][-1])
    # History keeps this call's alignment (the same starts, durations where the reply has ends) and its charge.
    ids = entry["provenance"]["provider_ids"]
    item = _history(ids["history-item-id"])
    charged = item["character_count_change_to"] - item["character_count_change_from"]
    assert entry["provenance"]["cost"] == {"amount": str(charged), "unit": "credits"} and 0 < charged <= len(text)
    hist = item["alignments"]["alignment"]
    starts, ends = alignment["character_start_times_seconds"], alignment["character_end_times_seconds"]
    assert hist["characters"] == alignment["characters"] and hist["character_start_times_seconds"] == starts
    assert [s + d for s, d in zip(starts, hist["character_end_times_seconds"])] == ends
    evidence(test="speech-locked-checks", last_char_to_audio_end_ms=_ms(gap),
             words=len(sp["words"]), duration_s=str(Decimal(entry["media"]["duration_flicks"]) / FLICKS_PER_SECOND),
             history_ends_are_durations=True, cost=row["cost_amount"])


def test_a_discarded_speech_reply_is_recovered_from_history_and_locked(speech_env):
    text = f"Recovery check {nonce()}: from x equals zero to x equals one, the area under the line y equals x is one half."
    m, lock = speech_env.checkout("a", manifest(narration("narr/recover", text)))
    p = speech_env.cli("materialize", "--manifest", m, "--lock-dir", lock, faults="elevenlabs:replied")
    assert p.returncode == -9  # killed with the reply received and never read
    (row,) = speech_env.rows()
    assert row["state"] == "SUBMITTING" and row["provider_ids"] == "{}"
    t0 = time.monotonic()
    while True:  # restarts: recovery through speech history, never a resubmission
        p = speech_env.cli("reconcile")
        o = outcomes(p).get("narr/recover") if p.stdout else None
        if o and o["outcome"] == "locked":
            break
        assert time.monotonic() - t0 < 300, p.stdout + p.stderr
        time.sleep(10)
    row = record_row(speech_env, "speech-recovered", "narr/recover", restart_to_locked_s=round(time.monotonic() - t0))
    entry = read_lock(lock).assets["narr/recover"]
    ids = entry["provenance"]["provider_ids"]
    item = _history(ids["history-item-id"])
    charged = item["character_count_change_to"] - item["character_count_change_from"]
    assert ids["source"] == "history" and entry["provenance"]["cost"] == {"amount": str(charged), "unit": "credits"}
    assert item["text"] == text and item["request_id"] == ids["request-id"]
    al = item["alignments"]["alignment"]
    last_end = al["character_start_times_seconds"][-1] + al["character_end_times_seconds"][-1]
    gap = _check_words(entry, last_end)
    audio = el(f"/v1/history/{ids['history-item-id']}/audio", timeout=600)
    blob = speech_env.home / "blobs" / "sha256" / entry["blob"][7:9] / entry["blob"][7:]
    assert blob.read_bytes()[44:] == audio.body
    calls = [h for h in json.loads(el("/v1/history?page_size=100&voice_id=" + VOICE).body)["history"] if h["text"] == text]
    assert len(calls) == 1  # one synthesis, one charge
    evidence(test="speech-recovered-checks", last_char_to_audio_end_ms=_ms(gap),
             history_items_with_this_text=len(calls), cost=row["cost_amount"])
