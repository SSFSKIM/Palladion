"""Build the published speech fixture from S4's first narration segment.

usage: uv run python scripts/make_s4_fixture.py NARR_DIR [--blob-root DIR]

Reads S4's ``seg1.pcm`` and ``seg1.json`` (the ElevenLabs reply, audio removed, with
the request and response headers) from NARR_DIR, puts the audio as a WAV blob and
the reply's alignment as an alignment blob into the blob store, and writes
``fixtures/s4-narration/riemann.lock/`` and the manifest the entry answers,
``fixtures/s4-narration/riemann.requests.json``. Deterministic: rerunning writes
the same bytes.

S4 recorded no client request id and no account label, so those are null. S4 did
not keep the reply bytes either, so the alignment blob is the reply's
``alignment`` and ``normalized_alignment`` re-serialized as canonical JSON with the
provider's decimals unchanged.
"""

from __future__ import annotations

import argparse
import json
import sys
from decimal import Decimal
from email.utils import parsedate_to_datetime
from pathlib import Path

from palladion_materializer.blobstore import BlobStore
from palladion_materializer.formats import LockDirectory, request_hash, write_manifest
from palladion_materializer.formats.speech import pcm_to_wav, speech_media, words_from_alignment

PACKAGE = Path(__file__).resolve().parent.parent
FIXTURE = PACKAGE / "fixtures" / "s4-narration"
PROJECT, SCENE, ASSET = "palladion-fixtures", "riemann", "narr/seg1"
SAMPLE_RATE = 24000


def _decimal_json(value):
    """Serialize a reply fragment whose numbers were parsed as Decimal, keeping their digits."""
    if isinstance(value, dict):
        return "{" + ",".join(f"{json.dumps(k, ensure_ascii=False)}:{_decimal_json(value[k])}" for k in sorted(value)) + "}"
    if isinstance(value, list):
        return "[" + ",".join(_decimal_json(v) for v in value) + "]"
    if isinstance(value, Decimal):
        return str(value)
    return json.dumps(value, ensure_ascii=False)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("narr_dir", type=Path)
    ap.add_argument("--blob-root", default=None)
    args = ap.parse_args()

    reply = json.loads((args.narr_dir / "seg1.json").read_bytes(), parse_float=Decimal)
    pcm = (args.narr_dir / "seg1.pcm").read_bytes()
    assert reply["output_format"] == "pcm_24000" and reply["audio_bytes"] == len(pcm)
    body, headers = reply["request"], reply["headers"]
    text = body["text"]

    store = BlobStore.default(args.blob_root)
    wav = pcm_to_wav(pcm, SAMPLE_RATE)
    audio_blob = store.put_bytes(wav)
    alignment_bytes = _decimal_json(
        {"alignment": reply["alignment"], "normalized_alignment": reply["normalized_alignment"]}
    ).encode("utf-8")
    alignment_blob = store.put_bytes(alignment_bytes)

    spec = {
        "provider": "elevenlabs",
        "model": body["model_id"],
        "voice": reply["voice"],
        "text": text,
        "seed": body["seed"],
    }
    request = {"id": ASSET, "kind": "speech", "attempt_cap": 10, "spec": spec}
    rhash = request_hash(request)
    rendition = {"output_format": reply["output_format"]}
    delivered_at = parsedate_to_datetime(headers["date"]).strftime("%Y-%m-%dT%H:%M:%SZ")
    al = reply["alignment"]
    entry = {
        "kind": "speech",
        "tier": "final",
        "rendition": rendition,
        "request_hash": rhash,
        "request": {"kind": "speech", "spec": spec, "conditioning": []},
        "blob": audio_blob,
        "size": len(wav),
        "media": speech_media(len(pcm), SAMPLE_RATE),
        "speech": {
            "timestamps": {"source": "provider", "trust": "cue", "aligner": None, "lexicon": None},
            "alignment_blob": alignment_blob,
            "words": words_from_alignment(
                text, al["characters"], al["character_start_times_seconds"], al["character_end_times_seconds"]
            ),
        },
        # Speech is approved by policy on delivery (C6-D1).
        "approval": {"by": "policy:speech-auto", "at": delivered_at, "blob": audio_blob},
        "go_ahead": None,
        "provenance": {
            "provider": "elevenlabs",
            "account": None,
            "attempt": 1,
            "client_request_id": None,
            "provider_ids": {"request-id": headers["request-id"], "history-item-id": headers["history-item-id"]},
            "cost": {"amount": headers["character-cost"], "unit": "credits"},
            "delivered_at": delivered_at,
            "generated_request_hash": rhash,
            "generated_rendition": rendition,
        },
    }

    lock = LockDirectory.create(FIXTURE / f"{SCENE}.lock", PROJECT, SCENE)
    lock.write_asset(ASSET, entry)
    write_manifest(
        FIXTURE / f"{SCENE}.requests.json",
        {"format": "palladion.requests/1", "project": PROJECT, "scene": SCENE, "requests": [request]},
    )
    print(f"lock directory  {lock.path}")
    print(f"audio blob      {audio_blob}  {store.path(audio_blob)}  ({len(wav)} bytes)")
    print(f"alignment blob  {alignment_blob}  {store.path(alignment_blob)}  ({len(alignment_bytes)} bytes)")
    print(f"request hash    {rhash}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
