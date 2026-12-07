"""The ElevenLabs speech adapter against a local stand-in (no network, no torch).

The production path: the CLI in subprocesses, configured by the environment, killed
at named fault points. What the real service does is checked by the opt-in
``test_real_elevenlabs.py``.
"""

from __future__ import annotations

import base64
import json
import time
import wave
from decimal import Decimal

import pytest
from fake_elevenlabs import (
    KEY,
    SECONDS_PER_CHAR,
    FakeElevenLabs,
    alignment_json,
    synthesize,
)
from helpers import Env, manifest, outcomes

from palladion_materializer.adapters import Call, NotCreated, View
from palladion_materializer.adapters.elevenlabs import ElevenLabsSpeech, member_bytes
from palladion_materializer.adapters.http import Response, journal_bytes
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats import read_lock
from palladion_materializer.formats.speech import FLICKS_PER_SECOND, seconds_to_flicks

VOICE = "JBFqnCBsd6RMkjVDRZzb"
TEXT = "Here is a curve, the graph of f of x equals x squared."


@pytest.fixture
def fake():
    f = FakeElevenLabs()
    yield f
    f.close()


@pytest.fixture
def env(tmp_path, fake):
    secrets = tmp_path / "secrets"
    secrets.mkdir()
    (secrets / "key").write_text(KEY + "\n")
    e = Env(tmp_path, extra_env={"PALLADION_ELEVENLABS_API": fake.url, "PALLADION_ELEVENLABS_KEY_FILE": str(secrets / "key")})
    e.home.mkdir(parents=True)
    (e.home / "config.json").write_text(json.dumps({"accounts": {"elevenlabs": "test"}}))
    return e


def narr(rid="narr/intro", text=TEXT, model="eleven_multilingual_v2", **spec):
    return {"id": rid, "kind": "speech",
            "spec": dict({"provider": "elevenlabs", "model": model, "voice": VOICE, "text": text, "language": "en",
                          "seed": 42, "settings": {"stability": "0.5"}}, **spec)}


def _wav(path) -> tuple[int, int, bytes]:
    with wave.open(str(path)) as w:
        return w.getframerate(), w.getnframes(), w.readframes(w.getnframes())


def _blob(env, blob_id):
    hx = blob_id.split(":")[1]
    return env.home / "blobs" / "sha256" / hx[:2] / hx


def test_an_utterance_is_locked_on_delivery_with_its_alignment_as_delivered_and_its_words(env, fake):
    m, lock = env.checkout("a", manifest(narr()))
    p = env.materialize(m, lock)
    assert outcomes(p)["narr/intro"]["outcome"] == "locked", p.stdout + p.stderr
    (sent,) = fake.charged()
    assert sent["_voice"] == VOICE and sent["_query"] == {"output_format": ["pcm_24000"]}
    assert (sent["text"], sent["model_id"], sent["seed"], sent["voice_settings"]) == (TEXT, "eleven_multilingual_v2", 42, {"stability": 0.5})
    assert "language_code" not in sent  # not supported on multilingual v2
    entry = read_lock(lock).assets["narr/intro"]
    pcm, al = synthesize(TEXT, 42)
    rate, frames, data = _wav(_blob(env, entry["blob"]))
    assert (rate, frames, data) == (24000, len(pcm) // 2, pcm)  # the delivered PCM, byte for byte, under the header
    assert _blob(env, entry["speech"]["alignment_blob"]).read_bytes() == alignment_json(al).encode()
    sp = entry["speech"]
    assert sp["timestamps"] == {"source": "provider", "trust": "cue", "aligner": None, "lexicon": None}
    x = [w for w in sp["words"] if w["w"] == "x"][0]
    c = TEXT.index(" x ") + 1
    assert (x["c0"], x["t0"], x["t1"]) == (c, seconds_to_flicks(SECONDS_PER_CHAR * c), seconds_to_flicks(SECONDS_PER_CHAR * (c + 1)))
    assert sp["words"][-1]["w"] == "squared." and sp["words"][-1]["t1"] == seconds_to_flicks(SECONDS_PER_CHAR * (len(TEXT) - 1))
    prov = entry["provenance"]
    item = next(iter(fake.items.values()))
    assert prov["cost"] == {"amount": str(len(TEXT)), "unit": "credits"} and prov["account"] == "elevenlabs:test"
    assert prov["provider_ids"] == {"request-id": item["request_id"], "history-item-id": item["history_item_id"]}
    assert entry["approval"]["by"] == "policy:speech-auto" and entry["approval"]["blob"] == entry["blob"]


def test_a_discarded_reply_is_recovered_from_speech_history_and_locked(env, fake):
    m, lock = env.checkout("a", manifest(narr()))
    assert env.materialize(m, lock, faults="elevenlabs:replied").returncode == -9  # reply received, never read
    (row,) = env.rows()
    assert row["state"] == "SUBMITTING" and row["provider_ids"] == "{}"
    p = env.cli("reconcile")
    assert outcomes(p)["narr/intro"]["outcome"] == "locked", p.stdout + p.stderr
    assert len(fake.charged()) == 1  # found again, never sent again
    entry = read_lock(lock).assets["narr/intro"]
    item = next(iter(fake.items.values()))
    assert entry["provenance"]["provider_ids"] == {"history-item-id": item["history_item_id"], "request-id": item["request_id"],
                                                   "source": "history"}
    assert entry["provenance"]["cost"] == {"amount": str(len(TEXT)), "unit": "credits"}
    pcm, al = synthesize(TEXT, 42)
    assert _wav(_blob(env, entry["blob"]))[2] == pcm
    # History stores durations where the reply has ends; the words are the reply's all the same.
    starts, ends = al["character_start_times_seconds"], al["character_end_times_seconds"]
    for w in entry["speech"]["words"]:
        first, last = w["c0"], w["c1"] - 1
        while not TEXT[last].isalnum():
            last -= 1
        assert (w["t0"], w["t1"]) == (seconds_to_flicks(starts[first]), seconds_to_flicks(ends[last]))
    # The alignment blob is the item's nested alignment, sliced from the bytes as delivered (durations and all).
    durations = dict(al, character_end_times_seconds=[e - st for st, e in zip(starts, ends)])
    assert _blob(env, entry["speech"]["alignment_blob"]).read_bytes() == alignment_json(durations).encode()
    query = fake.queries[-1]
    assert f"voice_id={VOICE}" in query and "model_id=eleven_multilingual_v2" in query and "date_after_unix=" in query


def test_a_lost_call_with_no_history_item_stays_unknown_until_a_person_resolves_it(env, fake):
    fake.faults["drop_uncreated"] = True
    m, lock = env.checkout("a", manifest(narr()))
    assert outcomes(env.materialize(m, lock))["narr/intro"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    fake.faults.clear()
    for _ in range(2):  # absence from history proves nothing; no run calls again
        assert outcomes(env.materialize(m, lock))["narr/intro"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert fake.charged() == [] and env.states() == ["UNKNOWN_PENDING_RECONCILE"]
    p = env.cli("resolve", "narr/intro", "--not-created", "--by", "owner", "--note", "no history item, no charge")
    assert outcomes(p)["narr/intro"]["outcome"] == "failed"
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"


def test_two_history_items_that_could_be_the_call_leave_it_to_a_person(env, fake):
    # Another call, same text, inside this call's window (stamped "now", it fell before the
    # submission whenever the clock's second turned in between, and the call was bound).
    fake.add_item(TEXT, VOICE, "eleven_multilingual_v2", at=time.time() + 5, settings={"stability": 0.5})
    fake.faults["drop"] = True  # created, reply lost
    m, lock = env.checkout("a", manifest(narr()))
    assert outcomes(env.materialize(m, lock))["narr/intro"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    fake.faults.clear()
    assert outcomes(env.cli("reconcile"))["narr/intro"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert env.states() == ["UNKNOWN_PENDING_RECONCILE"] and len(fake.charged()) == 1


def test_history_items_of_another_text_voice_model_or_setting_are_not_the_call(env, fake):
    fake.add_item(TEXT + " ", VOICE, "eleven_multilingual_v2", settings={"stability": 0.5})
    fake.add_item(TEXT, "otherVoice", "eleven_multilingual_v2", settings={"stability": 0.5})
    fake.add_item(TEXT, VOICE, "eleven_flash_v2_5", settings={"stability": 0.5})
    fake.add_item(TEXT, VOICE, "eleven_multilingual_v2", settings={"stability": 0.9})
    fake.add_item(TEXT, VOICE, "eleven_multilingual_v2", at=1.0, settings={"stability": 0.5})  # long before the call
    fake.faults["drop"] = True
    m, lock = env.checkout("a", manifest(narr()))
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"
    assert read_lock(lock).assets["narr/intro"]["provenance"]["provider_ids"]["history-item-id"] == "hist0006"


def test_a_history_item_still_processing_is_waited_on(env, fake):
    fake.faults.update(drop=True, history_lag=True)
    m, lock = env.checkout("a", manifest(narr()))
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"


def test_a_matching_item_made_before_the_call_was_sent_is_not_taken_for_it(env, fake):
    """Offline, a restart must not adopt a take another call made before this one's SUBMITTING commit."""
    fake.add_item(TEXT, VOICE, "eleven_multilingual_v2", at=time.time() - 10, settings={"stability": 0.5})
    fake.faults["drop_uncreated"] = True  # this call created nothing
    m, lock = env.checkout("a", manifest(narr()))
    assert outcomes(env.materialize(m, lock))["narr/intro"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    fake.faults.clear()
    for _ in range(2):
        assert outcomes(env.cli("reconcile"))["narr/intro"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert fake.charged() == [] and env.states() == ["UNKNOWN_PENDING_RECONCILE"]


@pytest.mark.parametrize("fault", ["bad_audio", "no_cost"])
def test_an_unusable_reply_is_recovered_from_the_history_id_it_carries(env, fake, fault):
    fake.faults[fault] = True
    m, lock = env.checkout("a", manifest(narr()))
    # A second item of the same request inside the window: a search would be ambiguous, the reply's id is not.
    fake.add_item(TEXT, VOICE, "eleven_multilingual_v2", at=time.time() + 5, settings={"stability": 0.5})
    p = env.materialize(m, lock)
    assert outcomes(p)["narr/intro"]["outcome"] == "locked", p.stdout + p.stderr
    assert len(fake.charged()) == 1
    ids = read_lock(lock).assets["narr/intro"]["provenance"]["provider_ids"]
    assert ids["source"] == "history" and ids["history-item-id"] == "hist0002"  # the call's item, not the decoy hist0001


def test_a_known_history_item_answering_404_is_left_to_a_person_and_never_resent(env, fake):
    fake.faults.update(bad_audio=True, vanish=True)
    m, lock = env.checkout("a", manifest(narr()))
    for _ in range(3):
        o = outcomes(env.materialize(m, lock))["narr/intro"]
        assert o["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert len(fake.charged()) == 1 and env.states() == ["UNKNOWN_PENDING_RECONCILE"]


def test_an_item_stamped_in_the_second_before_the_commit_is_still_this_calls(env, fake):
    """History stamps whole seconds on its own clock: a provider clock a second behind still recovers."""
    fake.clock_offset = -1.0
    fake.faults["drop"] = True
    m, lock = env.checkout("a", manifest(narr()))
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"
    assert len(fake.charged()) == 1


def test_a_recovered_item_whose_audio_is_gone_is_left_for_a_charged_lost_ruling(env, fake):
    fake.faults.update(drop=True, audio_gone=True)
    m, lock = env.checkout("a", manifest(narr()))
    o = outcomes(env.materialize(m, lock))["narr/intro"]
    assert o["code"] == "UNKNOWN_PENDING_RECONCILE" and "cannot be used" in o["message"], o
    queries = len(fake.queries)
    for _ in range(2):  # permanent: neither retried nor searched for again, and nothing is sent
        assert outcomes(env.materialize(m, lock))["narr/intro"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert len(fake.queries) == queries and len(fake.charged()) == 1
    resolve = ("resolve", "narr/intro", "--by", "owner", "--note", "history shows the charge; audio gone")
    assert env.cli(*resolve, "--not-created").returncode == 2  # it was made and charged
    assert outcomes(env.cli(*resolve, "--charged-lost", "--cost", str(len(TEXT))))["narr/intro"]["outcome"] == "lost"


def test_a_delivery_whose_text_the_aligner_cannot_time_after_a_fallback_is_left_for_a_ruling(env, fake):
    fake.faults["zero_alignment"] = True  # provider timing unusable: forced alignment is the fallback
    m, lock = env.checkout("a", manifest(narr(text="你好 世界")))
    o = outcomes(env.materialize(m, lock))["narr/intro"]
    assert o["code"] == "UNKNOWN_PENDING_RECONCILE" and "cannot time" in o["message"], o
    assert outcomes(env.materialize(m, lock))["narr/intro"]["code"] == "UNKNOWN_PENDING_RECONCILE"
    assert len(fake.charged()) == 1 and not (lock / "assets").exists()


def test_forced_alignment_of_text_it_cannot_time_is_refused_before_anything_is_reserved(env, fake):
    m, lock = env.checkout("a", manifest(narr(text="你好 世界", model="eleven_v3", timestamps="forced_alignment")))
    p = env.materialize(m, lock)
    o = outcomes(p)["narr/intro"]
    assert p.returncode == 1 and o["outcome"] == "refused" and "你好" in o["message"]
    assert env.rows() == [] and fake.charged() == []


def test_a_rival_sent_while_history_is_listed_stops_a_searched_binding(env, fake):
    """The rival snapshot precedes the listing: the binding transaction checks the ledger again."""
    import sqlite3

    from palladion_materializer.ledger import now

    def rival_enters_submitting():
        fake.on_list = None
        db = sqlite3.connect(env.home / "ledger.sqlite3", timeout=30)
        try:
            (a,) = db.execute("SELECT * FROM attempts").fetchall()
            cols = [c[1] for c in db.execute("PRAGMA table_info(attempts)")]
            row = dict(zip(cols, a))
            row.update(id=None, client_request_id="pldn-" + "9" * 32, asset="narr/other", state="SUBMITTING",
                       owner=None, provider_ids="{}", submitted_at=now(), lock_base=None)
            db.execute(f"INSERT INTO attempts ({','.join(row)}) VALUES ({','.join('?' * len(row))})", tuple(row.values()))
            db.commit()
        finally:
            db.close()

    fake.faults["drop"] = True  # created, reply lost: recovery searches history at once
    fake.on_list = rival_enters_submitting
    m, lock = env.checkout("a", manifest(narr()))
    o = outcomes(env.materialize(m, lock))["narr/intro"]
    assert o["code"] == "UNKNOWN_PENDING_RECONCILE" and "may have made" in o["message"], o
    mine = next(r for r in env.rows() if r["asset"] == "narr/intro")
    assert mine["state"] == "UNKNOWN_PENDING_RECONCILE" and json.loads(mine["provider_ids"]) == {}


@pytest.mark.parametrize("status", [429, 401, 422])
def test_a_refusal_at_submit_creates_nothing_and_uses_no_take(env, fake, status):
    fake.faults["submit_status"] = status
    m, lock = env.checkout("a", manifest(dict(narr(), attempt_cap=1)))
    o = outcomes(env.materialize(m, lock))["narr/intro"]
    assert o["outcome"] == "failed" and str(status) in o["message"]
    fake.faults.clear()
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"  # the cap of 1 still has its take


def test_a_server_error_after_the_call_was_made_is_recovered(env, fake):
    fake.faults["submit_status"] = 503
    m, lock = env.checkout("a", manifest(narr()))
    assert outcomes(env.materialize(m, lock))["narr/intro"]["outcome"] == "locked"
    assert len(fake.charged()) == 1


def test_spec_keys_or_settings_the_adapter_cannot_send_are_refused_before_sending(env, fake):
    m, lock = env.checkout("a", manifest(narr(settings={"stability": "0.5", "pitch": "2"})))
    p = env.materialize(m, lock)  # refused by manifest validation, before any reservation
    assert p.returncode == 1 and "MANIFEST_INVALID" in p.stderr and "pitch" in p.stderr
    assert fake.charged() == [] and fake.refused == [] and env.rows() == []


# --- the adapter in-process: timestamps, and when forced alignment takes over ----------


def _view(tmp_path, fake, model="eleven_multilingual_v2", text=TEXT, faults=(), timestamps=None):
    store = BlobStore(tmp_path / "blobs")
    key = tmp_path / "k"
    key.write_text(KEY)
    a = ElevenLabsSpeech(store, key, "elevenlabs:test")
    spec = {"provider": "elevenlabs", "model": model, "voice": VOICE, "text": text}
    if timestamps:
        spec["timestamps"] = timestamps
    call = Call("pldn-" + "0" * 32, "speech", "final", spec, {"output_format": "pcm_24000"})
    for f in faults:
        fake.faults[f] = True
    return a, View(call, {}, a.submit(call))


@pytest.fixture
def adapter_env(monkeypatch, fake):
    monkeypatch.setenv("PALLADION_ELEVENLABS_API", fake.url)
    calls = []

    def fa(pcm, rate, text):
        calls.append(text)
        return {"timestamps": {"source": "forced_alignment", "trust": "caption", "aligner": "stub", "lexicon": "stub"},
                "words": []}, b"{}"

    from palladion_materializer import align

    monkeypatch.setattr(align, "forced_alignment", fa)
    return calls


@pytest.mark.parametrize("case", ["v3", "asked", "late", "unmapped", "zero", "shuffled", "repeated"])
def test_forced_alignment_takes_over_where_provider_timestamps_are_unusable(tmp_path, fake, adapter_env, case):
    kwargs = {"v3": {"model": "eleven_v3", "timestamps": "forced_alignment"}, "asked": {"timestamps": "forced_alignment"},
              "late": {"faults": ("late_alignment",)}, "unmapped": {}, "zero": {"faults": ("zero_alignment",)},
              "shuffled": {"faults": ("shuffled",)}, "repeated": {"faults": ("repeated",)}}[case]
    a, view = _view(tmp_path, fake, **kwargs)
    if case == "unmapped":  # an alignment of other characters than the text's
        head, _, body = view.journal.partition(b"\r\n\r\n")
        body = body.replace(b'"characters":["H"', b'"characters":["h"', 1)
        view = View(view.call, {}, head + b"\r\n\r\n" + body)
    d = a.fetch(view)
    assert adapter_env == [TEXT] and d.speech["timestamps"]["source"] == "forced_alignment" and d.alignment == b"{}"


def test_provider_timestamps_are_used_when_they_map_and_fit(tmp_path, fake, adapter_env):
    a, view = _view(tmp_path, fake)
    d = a.fetch(view)
    assert adapter_env == [] and d.speech["timestamps"]["source"] == "provider"
    assert d.cost.as_json() == {"amount": str(len(TEXT)), "unit": "credits"}
    assert d.media["samples"] * FLICKS_PER_SECOND // 24000 >= d.speech["words"][-1]["t1"]


def test_without_the_align_extra_the_fallback_says_what_to_install(tmp_path, fake, monkeypatch):
    import builtins

    real_import = builtins.__import__

    def no_torch(name, *args, **kwargs):
        if name in ("torch", "torchaudio") or name.startswith("torchaudio."):
            raise ImportError(f"No module named {name!r}")
        return real_import(name, *args, **kwargs)

    monkeypatch.setenv("PALLADION_ELEVENLABS_API", fake.url)
    monkeypatch.setattr(builtins, "__import__", no_torch)
    from palladion_materializer import align

    monkeypatch.delitem(__import__("sys").modules, "palladion_materializer.align.mms", raising=False)
    monkeypatch.delattr(align, "mms", raising=False)
    a, view = _view(tmp_path, fake, model="eleven_v3", timestamps="forced_alignment")
    with pytest.raises(OSError, match="'align' extra"):
        a.fetch(view)


def test_the_request_body_carries_language_only_where_the_model_takes_it(tmp_path):
    key = tmp_path / "k"
    key.write_text(KEY)
    a = ElevenLabsSpeech(BlobStore(tmp_path / "b"), key, None)
    assert a.account.startswith("elevenlabs:") and len(a.account) == len("elevenlabs:") + 12
    spec = {"provider": "elevenlabs", "voice": VOICE, "text": "x", "language": "en",
            "settings": {"speed": "1.1", "use_speaker_boost": False}}
    flash = a.body(Call("c", "speech", "final", dict(spec, model="eleven_flash_v2_5"), {"output_format": "pcm_24000"}))
    assert flash["language_code"] == "en" and flash["voice_settings"] == {"speed": 1.1, "use_speaker_boost": False}
    with pytest.raises(NotCreated, match="decimal string"):
        a.body(Call("c", "speech", "final", dict(spec, model="eleven_flash_v2_5", settings={"speed": 1.1}), {"output_format": "pcm_24000"}))
    est = a.reserve_estimate(Call("c", "speech", "final", dict(spec, model="eleven_flash_v2_5", text="abc"), {}))
    assert est.as_json() == {"amount": "2", "unit": "credits"}


def test_member_bytes_slices_a_value_exactly_as_written():
    body = b'{"audio_base64": "QUJD", "alignment" : {"characters":["a"],"t":[0.10, 1E-3]} ,"x":{"alignment":1}}'
    assert member_bytes(body, "alignment") == b'{"characters":["a"],"t":[0.10, 1E-3]}'
    assert member_bytes(body, "x", "alignment") == b"1"
    assert member_bytes('{"k": "é", "k": [1, 2]}'.encode(), "k") == b"[1, 2]"  # the last duplicate, as json.loads
    with pytest.raises(KeyError):
        member_bytes(body, "normalized_alignment")


def test_the_journal_holds_the_reply_as_received():
    r = Response(200, {"request-id": "r1", "history-item-id": "h1", "set-cookie": "s"}, b'{"audio_base64":""}')
    assert journal_bytes(r) == b'HTTP/1.1 200\r\nrequest-id: r1\r\nhistory-item-id: h1\r\n\r\n{"audio_base64":""}'
    assert base64 and Decimal  # imported for the cases above


def test_recovery_never_binds_an_item_bound_to_or_possibly_made_by_another_attempt(tmp_path, fake, monkeypatch):
    from palladion_materializer.adapters import Found
    from palladion_materializer.ledger import now

    monkeypatch.setenv("PALLADION_ELEVENLABS_API", fake.url)
    key = tmp_path / "k"
    key.write_text(KEY)
    a = ElevenLabsSpeech(BlobStore(tmp_path / "b"), key, "elevenlabs:test")
    spec = {"provider": "elevenlabs", "model": "eleven_multilingual_v2", "voice": VOICE, "text": TEXT, "settings": {"stability": "0.5"}}
    call = Call("pldn-" + "1" * 32, "speech", "final", spec, {"output_format": "pcm_24000"})
    at = now()
    item = fake.add_item(TEXT, VOICE, "eleven_multilingual_v2", settings={"stability": 0.5})
    mine = View(call, {}, None, at)
    assert a.recover(mine) == Found({"history-item-id": item["history_item_id"], "request-id": item["request_id"]})
    other_call = Call("pldn-" + "2" * 32, "speech", "final", spec, {"output_format": "pcm_24000"})
    bound = View(other_call, {"history-item-id": item["history_item_id"]}, None, at)
    assert a.recover(View(call, {}, None, at, others=(bound,))) is None  # already another attempt's
    unaccounted = View(other_call, {}, None, at)  # the same request, sent in the window, its call unaccounted for
    assert a.recover(View(call, {}, None, at, others=(unaccounted,))) is None
    for settings in ({"stability": "0.50"}, None):  # judged by the same match as the recovering call's
        spec2 = dict(spec, settings=settings) if settings else {k: v for k, v in spec.items() if k != "settings"}
        rival = View(Call("pldn-" + "4" * 32, "speech", "final", spec2, {"output_format": "pcm_24000"}), {}, None, at)
        assert a.recover(View(call, {}, None, at, others=(rival,))) is None
    elsewhere = View(Call("pldn-" + "3" * 32, "speech", "final", dict(spec, text="Another line."), {"output_format": "pcm_24000"}),
                     {}, None, at)
    assert isinstance(a.recover(View(call, {}, None, at, others=(elsewhere,))), Found)  # another request is no rival



def test_the_ledger_binds_a_history_item_to_one_attempt_of_an_account(tmp_path):
    from palladion_materializer import ledger as L

    led = L.Ledger(tmp_path)
    try:
        cols = ("client_request_id, project, scene, asset, tier, kind, provider, model, account, account_label, period, "
                "request_hash, submission_hash, identity, call, ordinal, state, owner, lock_dir, estimate_amount, "
                "estimate_unit, created_at, updated_at, submitted_at")
        for cid, asset, account in (("pldn-a", "narr/a", "elevenlabs:x"), ("pldn-b", "narr/b", "elevenlabs:x"),
                                    ("pldn-c", "narr/c", "elevenlabs:y")):
            led.db.execute(f"INSERT INTO attempts ({cols}) VALUES ({','.join('?' * 24)})",
                           (cid, "p", "s", asset, "final", "speech", "elevenlabs", "m", account, account, "2026-12",
                            "h", "h", "{}", "{}", 1, L.UNKNOWN, led.owner.token, "d", "1", "credits", "t", "t", "t"))
        a, b, c = (led.find("client_request_id = ?", (cid,))[0].id for cid in ("pldn-a", "pldn-b", "pldn-c"))
        led.transition(a, L.UNKNOWN, L.SUBMITTED, provider_ids={"history-item-id": "H"})
        with pytest.raises(L.ProviderIdBound):  # whatever a recovery's snapshot said, the binding transaction refuses
            led.transition(b, L.UNKNOWN, L.SUBMITTED, provider_ids={"history-item-id": "H"})
        assert led.get(b).state == L.UNKNOWN and led.get(b).provider_ids == {}
        led.transition(c, L.UNKNOWN, L.SUBMITTED, provider_ids={"history-item-id": "H"})  # another account's history
    finally:
        led.close()
