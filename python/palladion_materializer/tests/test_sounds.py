"""Sounds and music from words (C7's D23): a request of kind ``sound``, from the manifest to the lock entry, and ElevenLabs' two makers."""

from __future__ import annotations

import json

import pytest
from fake_elevenlabs import KEY, FakeElevenLabs
from helpers import Env, manifest, outcomes

from palladion_materializer.codes import MaterializerError
from palladion_materializer.formats import LockDirectory, binding_status, read_lock, request_hash, validate_manifest
from palladion_materializer.formats.speech import FLICKS_PER_SECOND
from palladion_materializer.ingest import probe_sound
from palladion_materializer.plates import silence

SECOND = FLICKS_PER_SECOND


def sound(rid="sfx/door", ms=1500, prompt="an oak door slams", model="unrecoverable/sound", provider="mock", takes=None, cap=None, **spec):
    said = {"prompt": prompt} if prompt else {}
    r = {"id": rid, "kind": "sound", "spec": {"provider": provider, "model": model, **said, "duration_ms": ms, **spec}}
    return r | ({"takes": takes} if takes else {}) | ({"attempt_cap": cap} if cap else {})


def effect(**kw):
    return sound(provider="elevenlabs", model="eleven_text_to_sound_v3", **kw)


def music(**kw):
    return sound(rid="music/theme", provider="elevenlabs", model="music_v2_5", **kw)


PARTS = [{"words": "sparse piano, uneasy", "duration_ms": 12000}, {"words": "strings enter; they rise", "duration_ms": 8000}]


@pytest.fixture
def env(tmp_path):
    return Env(tmp_path)


@pytest.fixture
def fake():
    f = FakeElevenLabs()
    yield f
    f.close()


@pytest.fixture
def bought(tmp_path, fake):
    (tmp_path / "key").write_text(KEY)
    e = Env(tmp_path, extra_env={"PALLADION_ELEVENLABS_API": fake.url, "PALLADION_ELEVENLABS_KEY_FILE": str(tmp_path / "key")})
    e.home.mkdir(parents=True)
    (e.home / "config.json").write_text(json.dumps({"accounts": {"elevenlabs": "test"}}))
    return e


def _approve(env, lock, rid, blob):
    p = env.cli("approve", rid, blob, "--lock-dir", lock, "--by", "me")
    assert p.returncode == 0, p.stdout + p.stderr
    return read_lock(lock).assets[rid]


@pytest.mark.parametrize("model", ["recoverable/sound", "unrecoverable/sound"])
def test_a_sound_waits_to_be_picked_by_ear_and_is_bound_by_name(env, model):
    m, lock = env.checkout("a", manifest(sound(model=model, takes=2)))
    o = outcomes(env.materialize(m, lock))["sfx/door"]
    assert o["outcome"] == "candidate" and len(env.calls()) == 2 and not read_lock(lock).assets
    heard = json.loads(env.cli("candidates", "--look", env.root / "looks").stdout)
    (look,) = heard
    assert len(look["blobs"]) == len(look["files"]) == 2 and look["page"] is None
    assert all(f.endswith(".wav") and probe_sound(f)["samples"] == 36000 for f in look["files"])
    entry = _approve(env, lock, "sfx/door", look["blobs"][1])
    assert entry["media"] == {"container": "wav", "codec": "pcm_s16le", "sample_rate": 24000, "channels": 1, "samples": 36000,
                              "duration_flicks": SECOND * 3 // 2}
    assert entry["tier"] == "final" and entry["go_ahead"] is None and entry["conditioning"] == []
    assert outcomes(env.materialize(m, lock))["sfx/door"]["outcome"] == "locked" and len(env.calls()) == 2


def test_another_wording_is_stale_until_it_is_taken_again_or_kept(env):
    m, lock = env.checkout("a", manifest(sound()))
    _approve(env, lock, "sfx/door", outcomes(env.materialize(m, lock))["sfx/door"]["blob"])
    m, _ = env.checkout("a", manifest(sound(prompt="an oak door closes")))
    assert outcomes(env.materialize(m, lock))["sfx/door"]["outcome"] == "stale" and len(env.calls()) == 1
    p = env.cli("accept", "sfx/door", "--manifest", m, "--lock-dir", lock, "--by", "me")
    assert p.returncode == 0, p.stdout + p.stderr
    assert outcomes(env.materialize(m, lock))["sfx/door"]["outcome"] == "locked" and len(env.calls()) == 1
    p = env.cli("go-ahead", "sfx/door", "--manifest", m, "--by", "me")
    assert p.returncode == 2 and "needs no go-ahead" in p.stdout + p.stderr


def test_the_cap_holds_over_takes(env):
    m, lock = env.checkout("a", manifest(sound(takes=2, cap=2)))
    env.materialize(m, lock)
    assert outcomes(env.materialize(m, lock, "sfx/door", extra=("--regenerate",)))["sfx/door"]["code"] == "ATTEMPT_CAP_EXCEEDED"
    assert len(env.calls()) == 2


@pytest.mark.parametrize("bad, says", [
    (sound(ms=0), "below 1"),
    (dict(sound(), tier="draft"), "not tiered"),
    (dict(sound(), approve="by-name"), "approve"),
    (sound(takes=4, cap=3), "3 attempts at most"),
    (sound(prompt=None), "one of the two"),
    (sound(parts=PARTS, ms=20000), "one of the two"),
    (effect(ms=400), "below 500"),
    (effect(ms=31000), "above 30000"),
    (effect(influence="1.5"), "from 0 to 1"),
    (effect(parts=PARTS, prompt=None, ms=20000), "no spec field 'parts'"),
    (music(loop=True, ms=5000), "no spec field 'loop'"),
    (music(prompt=None, parts=PARTS, ms=21000), "20000 ms long together"),
    (music(prompt=None, parts=[{"words": "x", "duration_ms": 2000}, {"words": "y", "duration_ms": 9000}], ms=11000), "below 3000"),
    (music(prompt=None, parts=[dict(PARTS[0], lyrics="la")], ms=12000, instrumental=True), "nothing sung"),
])
def test_what_cannot_be_asked_is_refused_before_anything_is_paid(bad, says):
    from palladion_materializer.adapters.mock import MODELS
    from palladion_materializer.formats.capabilities import DEFAULT

    with pytest.raises(MaterializerError) as e:
        validate_manifest(manifest(bad), {**DEFAULT, **{k: s.capabilities for k, s in MODELS.items()}})
    assert says in str(e.value)


def test_a_sound_is_no_input_of_a_picture():
    picture = {"id": "gen/x", "kind": "image", "tier": "draft", "spec": {"provider": "openrouter", "model": "openai/gpt-image-2.6-flare", "prompt": "p"},
               "conditioning": [{"role": "reference", "source": {"kind": "asset", "id": "sfx/door"}}]}
    with pytest.raises(MaterializerError, match="needs an image, and 'sfx/door' gives a sound"):
        validate_manifest(manifest(effect(), picture))


def test_its_stand_in_is_silence_of_the_length_that_was_asked_for(env, tmp_path):
    from palladion_materializer.blobstore.local import BlobStore

    store = BlobStore(tmp_path / "blobs")
    blob = silence(effect(ms=1250), store)
    assert probe_sound(store.get(blob))["duration_flicks"] == SECOND * 5 // 4
    assert not any(store.get(blob).read_bytes()[44:])
    assert binding_status(effect(), None, store).status == "PLACEHOLDER"


def test_an_effect_as_elevenlabs_is_asked_for_it(bought, fake):
    m, lock = bought.checkout("a", manifest(effect(ms=2500, loop=True, influence="0.6")))
    o = outcomes(bought.materialize(m, lock))["sfx/door"]
    assert o["outcome"] == "candidate", o
    (sent,) = fake.submits
    assert sent == {"model_id": "eleven_text_to_sound_v3", "text": "an oak door slams", "duration_seconds": 2.5, "loop": True,
                    "prompt_influence": .6, "_path": "/v1/sound-generation", "_query": {"output_format": ["opus_48000_192"]}}
    entry = _approve(bought, lock, "sfx/door", o["blob"])
    assert entry["provenance"]["cost"] == {"amount": "100", "unit": "credits"} and entry["provenance"]["provider_ids"] == {"request-id": "req0001"}
    assert entry["media"]["duration_flicks"] == SECOND * 5 // 2 and entry["request_hash"] == request_hash(effect(ms=2500, loop=True, influence="0.6"))


def test_music_from_words_and_from_parts(bought, fake):
    whole = music(ms=5000, instrumental=True)
    parts = dict(music(prompt=None, parts=[PARTS[0], dict(PARTS[1], lyrics="home again")], ms=20000), id="music/song")
    alone = dict(music(prompt=None, parts=PARTS, ms=20000, instrumental=True), id="music/parts")
    m, lock = bought.checkout("a", manifest(whole, parts, alone))
    assert {o["outcome"] for o in outcomes(bought.materialize(m, lock)).values()} == {"candidate"}
    a, b, c = fake.submits
    assert {k: a[k] for k in ("prompt", "music_length_ms", "force_instrumental", "_path")} == {
        "prompt": "an oak door slams", "music_length_ms": 5000, "force_instrumental": True, "_path": "/v1/music"}
    assert b["composition_plan"]["chunks"] == [
        {"text": "[Part 1]", "duration_ms": 12000, "positive_styles": ["sparse piano", "uneasy"], "negative_styles": []},
        {"text": "[Part 2]\nhome again", "duration_ms": 8000, "positive_styles": ["strings enter", "they rise"], "negative_styles": []}]
    assert "prompt" not in b and all("vocals" in x["negative_styles"] for x in c["composition_plan"]["chunks"])


def test_a_cost_that_the_reply_does_not_say_is_booked_by_the_list(bought, fake):
    fake.faults = {"no_cost": True}
    m, lock = bought.checkout("a", manifest(effect(ms=2000)))
    entry = _approve(bought, lock, "sfx/door", outcomes(bought.materialize(m, lock))["sfx/door"]["blob"])
    assert entry["provenance"]["cost"] == {"amount": "20", "unit": "credits"} and "listed" in entry["provenance"]["provider_ids"]["cost"]


@pytest.mark.parametrize("fault, state, says", [
    ({"submit_status": 422}, "FAILED", "It offers instead: a rock song of the sixties"),
    ({"drop": True}, "UNKNOWN_PENDING_RECONCILE", "resolve --charged-lost --cost <credits>"),
    ({"bad_audio": True}, "UNKNOWN_PENDING_RECONCILE", "holds no sound"),
])
def test_what_goes_wrong_is_said_and_never_paid_twice(bought, fake, fault, state, says):
    fake.faults = fault
    m, lock = bought.checkout("a", manifest(effect()))
    p = bought.materialize(m, lock)
    assert bought.states() == [state] and says in p.stdout + p.stderr, p.stdout + p.stderr
    assert "--found" not in p.stdout + p.stderr
    fake.faults = {}
    if state != "FAILED":
        bought.materialize(m, lock)
        assert len(fake.submits) == 1


def test_a_lost_utterance_is_found_again_beside_sounds_of_the_same_account(bought, fake):
    from test_elevenlabs import narr

    fake.faults = {"drop": True}
    m, lock = bought.checkout("a", manifest(effect()))
    bought.materialize(m, lock)
    m, _ = bought.checkout("a", manifest(effect(), narr()))
    o = outcomes(bought.materialize(m, lock, "narr/intro"))["narr/intro"]
    assert o["outcome"] == "locked" and len(fake.submits) == 2 and fake.queries, o


def test_a_file_of_sound_is_measured_by_decoding_it(tmp_path):
    import subprocess

    at = tmp_path / "a.flac"
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "sine=r=44100:d=1.3", "-ac", "2", str(at)], check=True)
    assert probe_sound(at) == {"container": "flac", "codec": "flac", "sample_rate": 44100, "channels": 2, "samples": 57330,
                               "duration_flicks": SECOND * 13 // 10}
    (tmp_path / "b.txt").write_text("no")
    with pytest.raises(ValueError, match="no sound"):
        probe_sound(tmp_path / "b.txt")


def test_a_lock_entry_of_a_sound_says_what_it_is(env):
    m, lock = env.checkout("a", manifest(sound()))
    entry = _approve(env, lock, "sfx/door", outcomes(env.materialize(m, lock))["sfx/door"]["blob"])
    import jsonschema

    from palladion_materializer.formats import schema_path, validate_entry

    schema = jsonschema.Draft202012Validator(json.loads(schema_path("asset").read_text()))
    schema.validate(entry)
    for wrong in ({"tier": "draft"}, {"media": {**entry["media"], "duration_flicks": 0}}, {"media": {"container": "wav"}},
                  {"go_ahead": {"by": "me", "at": "2026-12-28T00:00:00Z", "request_hash": entry["request_hash"]}}):
        assert not schema.is_valid(entry | wrong)
        with pytest.raises(MaterializerError):
            validate_entry(entry | wrong)
    assert LockDirectory(lock).read_asset("sfx/door") == entry
