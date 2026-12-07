"""The published speech fixture: S4's first narration segment as a lock directory."""

import json

from conftest import FIXTURE
from test_schemas import validator

from palladion_materializer.formats import load_manifest, read_lock, request_hash

AUDIO_BLOB = "sha256:ab18e2ffcfa04134dbc7d56ff095403ae2bab2b58cccbb5a8e5583c2216e3a0c"


def test_fixture_lock_directory_validates_and_answers_its_manifest():
    lock = read_lock(FIXTURE / "riemann.lock")
    assert (lock.project, lock.scene, list(lock.assets), lock.imports) == ("palladion-fixtures", "riemann", ["narr/seg1"], {})
    entry = lock.assets["narr/seg1"]
    manifest = load_manifest(FIXTURE / "riemann.requests.json")
    (request,) = manifest["requests"]
    assert entry["request_hash"] == request_hash(request) == entry["provenance"]["generated_request_hash"]
    assert entry["blob"] == entry["approval"]["blob"] == AUDIO_BLOB
    assert entry["size"] == 44 + 2712834  # S4's seg1.pcm under the fixed header
    assert entry["media"]["duration_flicks"] == 39878659800

    validator("lock").validate(json.loads((FIXTURE / "riemann.lock/lock.json").read_text()))
    validator("asset").validate(json.loads((FIXTURE / "riemann.lock/assets/narr/seg1.json").read_text()))
    validator("requests").validate(json.loads((FIXTURE / "riemann.requests.json").read_text()))


def test_fixture_words():
    entry = read_lock(FIXTURE / "riemann.lock").assets["narr/seg1"]
    words = entry["speech"]["words"]
    assert len(words) == len(entry["request"]["spec"]["text"].split()) == 167
    assert words[:2] == [
        {"c0": 0, "c1": 4, "t0": 0, "t1": 163699200, "w": "Here"},
        {"c0": 5, "c1": 7, "t0": 196862400, "t1": 254016000, "w": "is"},
    ]
    assert all(0 <= w["t0"] <= w["t1"] <= entry["media"]["duration_flicks"] for w in words)
    assert all(a["t0"] <= b["t0"] for a, b in zip(words, words[1:]))
