"""Forced alignment: the lexicon and the mapping back to tokens (stdlib), and the aligner itself (``align`` extra)."""

from __future__ import annotations

import json
import math
import os
from pathlib import Path
from urllib.parse import urlsplit

import pytest

from palladion_materializer.align import LEXICON_ID, TRUST, units, words_from_units
from palladion_materializer.formats.speech import (
    FLICKS_PER_SECOND,
    speech_media,
    tokens,
)


def test_spoken_letter_names_are_respelled_and_english_words_are_not():
    text = "the graph of f of x, capital A and a curve; I see d x-axis at n=2 or k's"
    got = [(u.text, u.spoken) for u in units(text)]
    assert got == [
        ("the", "the"), ("graph", "graph"), ("of", "of"), ("f", "ef"), ("of", "of"), ("x", "ex"),
        ("capital", "capital"), ("A", "ay"), ("and", "and"), ("a", "a"), ("curve", "curve"), ("I", "i"),
        ("see", "see"), ("d", "dee"), ("x", "ex"), ("axis", "axis"), ("at", "at"), ("n", "en"), ("2", "two"),
        ("or", "or"), ("k's", "k's"),
    ]
    assert LEXICON_ID == "palladion-letter-names/1"


def test_units_keep_their_token_and_code_point_range():
    text = "Ça va — x-axis"
    us = units(text)
    assert [(u.token, u.c0, u.c1, u.text, u.spoken) for u in us] == [
        (0, 0, 2, "Ça", "ca"), (1, 3, 5, "va", "va"), (3, 8, 9, "x", "ex"), (3, 10, 14, "axis", "axis"),
    ]
    assert all(text[u.c0:u.c1] == u.text for u in us)


def test_words_take_their_first_and_last_unit_and_an_unaligned_token_sits_at_the_end_of_the_one_before():
    text = "dee-ex — of x"
    us = units(text)
    spans = [(10, 20), (25, 40), (50, 60), None]
    words = words_from_units(text, spans, us)
    assert [(w["w"], w["c0"], w["c1"], w["t0"], w["t1"]) for w in words] == [
        ("dee-ex", 0, 6, 10, 40), ("—", 7, 8, 40, 40), ("of", 9, 11, 50, 60), ("x", 12, 13, 60, 60),
    ]
    assert TRUST in ("cue", "caption")


def test_text_the_aligner_cannot_speak_is_refused_never_timed():
    from palladion_materializer.align import (
        UnsupportedText,
        forced_alignment,
        unspeakable,
    )

    assert unspeakable("你好 世界, x is 2 — 'quoted'") == ["你好", "世界"]
    assert unspeakable("Here is f of x — again.") == []
    with pytest.raises(UnsupportedText, match="你好"):  # before any aligner runs (no torch needed)
        forced_alignment(b"\0\0" * 2400, 24000, "你好 世界")


def test_a_manifest_asking_forced_alignment_of_text_it_cannot_time_is_invalid():
    from palladion_materializer.codes import MaterializerError
    from palladion_materializer.formats.manifest import validate_manifest

    def doc(text, model="eleven_v3"):
        return {"format": "palladion.requests/1", "project": "p", "scene": "s", "requests": [{
            "id": "narr/a", "kind": "speech", "spec": {"provider": "elevenlabs", "model": model, "voice": "v",
                                                       "text": text, "timestamps": "forced_alignment"}}]}

    validate_manifest(doc("Here is x."))
    with pytest.raises(MaterializerError) as e:
        validate_manifest(doc("你好 世界"))
    assert e.value.code == "MANIFEST_INVALID" and "你好" in e.value.message
    validate_manifest({**doc("你好"), "requests": [dict(doc("你好")["requests"][0], spec={
        "provider": "elevenlabs", "model": "eleven_multilingual_v2", "voice": "v", "text": "你好"})]})  # provider timing


def _weights_cached() -> bool:
    """MMS_FA's weights already in torch's hub cache, or a download explicitly allowed: the
    no-network suite never fetches them."""
    if os.environ.get("PALLADION_ALIGN_DOWNLOAD") == "1":
        return True
    import torch
    from torchaudio.pipelines import MMS_FA

    return (Path(torch.hub.get_dir()) / "checkpoints" / Path(urlsplit(MMS_FA._path).path).name).is_file()


def test_the_aligner_places_every_token_inside_the_audio():
    pytest.importorskip("torchaudio", reason="the 'align' extra is not installed")
    if not _weights_cached():
        pytest.skip("MMS_FA weights are not cached (PALLADION_ALIGN_DOWNLOAD=1 allows the download)")
    from palladion_materializer.align import forced_alignment

    rate, seconds = 24000, 2
    pcm = b"".join(int(3000 * math.sin(2 * math.pi * 220 * i / rate) * (1 + (i // 2400) % 2)).to_bytes(2, "little", signed=True)
                   for i in range(rate * seconds))
    text = "Here is f of x."
    speech, output = forced_alignment(pcm, rate, text)
    ts = speech["timestamps"]
    assert ts["source"] == "forced_alignment" and ts["trust"] == TRUST and ts["lexicon"] == LEXICON_ID
    assert ts["aligner"].startswith("torchaudio-") and ts["aligner"].endswith("/MMS_FA")
    end = speech_media(len(pcm), rate)["duration_flicks"]
    assert [w["w"] for w in speech["words"]] == [t for _, _, t in tokens(text)]
    assert all(0 <= w["t0"] <= w["t1"] <= end for w in speech["words"])
    assert all(a["t1"] <= b["t0"] for a, b in zip(speech["words"], speech["words"][1:]))
    out = json.loads(output)
    assert out["format"] == "palladion.alignment/1" and out["samples"] == rate * seconds
    assert [u["spoken"] for u in out["units"]] == ["here", "is", "ef", "of", "ex"]
    assert end == seconds * FLICKS_PER_SECOND
