"""Builders of valid lock entries for tests."""

from __future__ import annotations

from palladion_materializer.formats import request_hash, request_identity
from palladion_materializer.formats.speech import pcm_to_wav, speech_media, words_from_alignment

H = "sha256:" + "ab" * 32
H2 = "sha256:" + "cd" * 32


def speech_entry(store, text: str = "Here is x, squared.", *, seconds_per_char: str = "0.05"):
    """A speech entry whose blob is a real WAV put into ``store``, timed one step per character."""
    from decimal import Decimal

    step = Decimal(seconds_per_char)
    starts = [step * i for i in range(len(text))]
    ends = [step * (i + 1) for i in range(len(text))]
    samples = int(step * len(text) * 24000)
    wav = pcm_to_wav(b"\x01\x00" * samples, 24000)
    blob = store.put_bytes(wav)
    request = {
        "id": "narr/a",
        "kind": "speech",
        "spec": {"provider": "elevenlabs", "model": "eleven_multilingual_v2", "voice": "v", "text": text},
    }
    rhash = request_hash(request)
    return {
        "kind": "speech",
        "tier": "final",
        "rendition": {"output_format": "pcm_24000"},
        "request_hash": rhash,
        "request": request_identity(request),
        "blob": blob,
        "size": len(wav),
        "media": speech_media(2 * samples, 24000),
        "speech": {
            "timestamps": {"source": "provider", "trust": "cue", "aligner": None, "lexicon": None},
            "alignment_blob": H2,
            "words": words_from_alignment(text, list(text), starts, ends),
        },
        "approval": {"by": "policy:speech-auto", "at": "2026-12-07T10:00:00Z", "blob": blob},
        "go_ahead": None,
        "provenance": {
            "provider": "elevenlabs",
            "account": "elevenlabs:3f9a1c0b77d2",
            "attempt": 1,
            "client_request_id": "pldn-" + "0" * 32,
            "provider_ids": {"request-id": "r", "history-item-id": "h"},
            "cost": {"amount": "19", "unit": "credits"},
            "delivered_at": "2026-12-07T09:59:58Z",
            "generated_request_hash": rhash,
            "generated_rendition": {"output_format": "pcm_24000"},
        },
    }


def video_entry(blob: str = H, request: dict | None = None):
    request = request or {
        "kind": "video",
        "spec": {"provider": "openrouter", "model": "alibaba/wan-3.0", "prompt": "p", "duration_s": 5},
        "conditioning": [
            {"role": "first_frame", "source": {"kind": "render", "frame": {}}},
            {"role": "last_frame", "source": {"kind": "render", "frame": {}}},
        ],
    }
    rhash = request_hash(request)
    return {
        "kind": "video",
        "tier": "final",
        "rendition": {"resolution": "1080p"},
        "request_hash": rhash,
        "request": request_identity(request),
        "blob": blob,
        "size": 5241113,
        "media": {
            "container": "mp4", "codec": "h264", "pix_fmt": "yuv420p", "width": 1920, "height": 1080,
            "frame_rate": [30, 1], "frames": 150, "duration_flicks": 3528000000,
            "colour": {"matrix": "bt601", "range": "limited", "transfer": "srgb", "primaries": "bt709", "tagged": False},
            "audio": None,
        },
        "conditioning": [
            {"role": "first_frame", "kind": "render", "key": "rk-1", "blob": H2, "width": 1920, "height": 1080},
            {"role": "last_frame", "kind": "render", "key": "rk-2", "blob": H2, "width": 1920, "height": 1080},
        ],
        "approval": {"by": "owner", "at": "2026-12-07T10:00:00Z", "blob": blob},
        "go_ahead": {"by": "owner", "at": "2026-12-07T09:00:00Z", "request_hash": rhash},
        "provenance": {
            "provider": "openrouter", "account": "openrouter:0123456789ab", "attempt": 2,
            "client_request_id": "pldn-" + "1" * 32, "provider_ids": {"job": "gen-vid-1"},
            "cost": {"amount": "0.60", "unit": "USD"}, "delivered_at": "2026-12-07T09:59:58Z",
            "generated_request_hash": rhash, "generated_rendition": {"resolution": "1080p"},
        },
    }
