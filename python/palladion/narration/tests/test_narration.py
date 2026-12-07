"""Narration against a lock directory (C3 AD12; C1 FD3), on C6's speech fixture."""

from __future__ import annotations

import json
import shutil
from pathlib import Path

import pytest

from palladion.narration import UnboundSpeech
from palladion.timeline import Parallel, Scene
from palladion_materializer.formats import request_hash, validate_manifest

FIXTURE = Path(__file__).resolve().parents[3] / "palladion_materializer" / "fixtures" / "s4-narration"
REQUEST = json.loads((FIXTURE / "riemann.requests.json").read_text())["requests"][0]
ENTRY = json.loads((FIXTURE / "riemann.lock" / "assets" / "narr" / "seg1.json").read_text())
SPEC = {k: v for k, v in REQUEST["spec"].items() if k != "text"}


def scene(lock: Path = FIXTURE / "riemann.lock") -> Scene:
    s = Scene(fps=30)
    s.lock_dir = lock
    return s


def t0(word: str, occurrence: int = 1) -> int:
    return [w["t0"] for w in ENTRY["speech"]["words"] if w["w"].strip(",.:").lower() == word][occurrence - 1]


def test_a_bound_narration_has_its_length_and_cues_at_its_words() -> None:
    s = scene()
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    assert n.bound and s.unbound == []
    assert n.duration_flicks == ENTRY["media"]["duration_flicks"]
    assert n.cue("curve").offset == t0("curve")
    assert n.cue("Curve", occurrence=2).offset == t0("curve", 2)
    assert n.cue("thin vertical strips").offset == t0("thin")
    count = sum(w["w"].strip(",.:").lower() == "curve" for w in ENTRY["speech"]["words"])
    with pytest.raises(ValueError, match=f"occurs {count} time"):
        n.cue("curve", occurrence=count + 1)


def test_the_request_is_the_manifests_and_hashes_as_the_lock_entry() -> None:
    s = scene()
    s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    (req,) = s.speech_requests
    assert request_hash(req) == ENTRY["request_hash"]
    validate_manifest({"format": "palladion.requests/1", "project": "p", "scene": "s", "requests": [req]})


def test_an_unbound_narration_stops_the_wire(tmp_path: Path) -> None:
    s = scene(tmp_path / "absent.lock")
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    s.timeline = Parallel(n)
    assert not n.bound and s.unbound == [REQUEST["id"]]
    with pytest.raises(UnboundSpeech) as e:
        s.to_wire()
    assert e.value.ids == (REQUEST["id"],)
    # Changing the text is another request: the entry no longer binds it.
    s2 = scene()
    assert not s2.narrate(REQUEST["id"], REQUEST["spec"]["text"] + " More.", **SPEC).bound


def test_caption_grade_timestamps_are_not_cues(tmp_path: Path) -> None:
    lock = tmp_path / "riemann.lock"
    shutil.copytree(FIXTURE / "riemann.lock", lock)
    entry = json.loads((lock / "assets" / "narr" / "seg1.json").read_text())
    entry["speech"]["timestamps"]["trust"] = "caption"
    (lock / "assets" / "narr" / "seg1.json").write_text(json.dumps(entry))
    n = scene(lock).narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    assert n.bound
    with pytest.raises(ValueError, match="caption-grade"):
        n.cue("curve")


def test_a_narration_starts_at_a_stated_time() -> None:
    n = scene().narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    with pytest.raises(ValueError, match="solved"):
        n.at(n.cue("curve"))
    assert n.at(2.0) is n
