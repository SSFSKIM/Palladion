"""Conditioning and plates (C6 M2; A5): staleness against a fake frame source; no spend throughout."""

from __future__ import annotations

import pytest

from palladion_materializer.adapters.mock import MODELS, MockAdapter
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote, push
from palladion_materializer.codes import MaterializerError
from palladion_materializer.core import Materializer, UsageError
from palladion_materializer.formats import LockDirectory, read_lock
from palladion_materializer.formats.capabilities import output_size
from PIL import Image

from palladion_materializer.pngio import png_size
from palladion_materializer.plates import declared_size, plate

from fakes import FakeFrameSource
from helpers import image, manifest, speech, video

FIRST = {"scene": "intro", "object_x": 0, "texture": "t1", "epoch": 1}
LAST = {"scene": "intro", "object_x": 20, "texture": "t1", "epoch": 1}


def _clip(first=FIRST, last=LAST, final="720p", prompt="push in", tier="final"):
    return video(
        "gen/clip", tier=tier, model="unrecoverable/video", prompt=prompt,
        renditions={"final": {"resolution": final}},
        conditioning=[
            {"role": "first_frame", "source": {"kind": "render", "frame": dict(first)}},
            {"role": "last_frame", "source": {"kind": "render", "frame": dict(last)}},
        ],
    )


def _still(ref_blob):
    return image("gen/still", model="unrecoverable/image",
                 conditioning=[{"role": "reference", "source": {"kind": "blob", "blob": ref_blob}}])


@pytest.fixture
def world(tmp_path):
    """A checkout with a locked final video (first and last frames) and a locked draft image (a blob reference)."""
    store = BlobStore(tmp_path / "blobs")
    remote = DirectoryRemote(tmp_path / "remote")
    fs = FakeFrameSource()
    ref = store.put_bytes(fs.render_png({"scene": "ref", "texture": "a"}, (300, 200)))
    lock = tmp_path / "riemann.lock"
    doc = manifest(_clip(), _still(ref), speech())
    setup = MockAdapter(store, tmp_path / "setup-mock")
    with Materializer(home=tmp_path / "home", store=store, remote=remote, adapters=[setup], frame_source=fs) as m:
        m.go_ahead(doc, "gen/clip", "owner")
        m.materialize(doc, lock)
        for row in m.candidates():
            assert m.approve(row.asset, row.blob, "owner", lock).outcome == "locked"
    assert sorted(read_lock(lock).assets) == ["gen/clip", "gen/still", "narr/intro"]
    checks = MockAdapter(store, tmp_path / "mock")  # the log that must stay empty
    m = Materializer(home=tmp_path / "home", store=store, remote=remote, adapters=[checks], frame_source=fs)
    yield m, doc, lock, fs, checks, setup, ref
    m.close()
    assert checks.calls() == []


def _status(m, request, lock):
    return m.status(request, LockDirectory(lock))


def test_frozen_frames_are_at_the_final_size_and_a_draft_sends_scaled_copies(world, tmp_path):
    m, doc, lock, fs, checks, setup, _ = world
    entry = read_lock(lock).assets["gen/clip"]
    assert [(p["width"], p["height"]) for p in entry["conditioning"]] == [(1280, 720), (1280, 720)]
    for p in entry["conditioning"]:
        assert png_size(m.store.get(p["blob"]).read_bytes()) == (1280, 720)
    # A draft of the same request: frozen at the final size, sent at 854x480.
    lock2 = tmp_path / "draft" / "riemann.lock"
    lock2.parent.mkdir()
    draft = manifest(_clip(tier="draft"))
    with Materializer(home=tmp_path / "home2", store=m.store, remote=m.remote, adapters=[MockAdapter(m.store, tmp_path / "m2")], frame_source=fs) as m2:
        assert m2.materialize(draft, lock2).outcomes[0].outcome == "candidate"
        call = m2.ledger.find()[0].call
    assert [i["blob"] for i in call["inputs"]] == [p["blob"] for p in entry["conditioning"]]
    for i in call["inputs"]:
        assert i["sent"] != i["blob"] and png_size(m.store.get(i["sent"]).read_bytes()) == (854, 480)


def test_unrelated_edit_and_identical_pixels_reuse_the_asset(world):
    m, doc, lock, fs, *_ = world
    renders = fs.renders
    assert _status(m, doc["requests"][0], lock).status == "LOCKED"
    assert fs.renders == renders  # same render keys: no rendering
    epoch = _clip(first=dict(FIRST, epoch=2), last=dict(LAST, epoch=2))
    assert _status(m, epoch, lock).status == "LOCKED"
    assert fs.renders == renders + 2  # new keys: the frames were rendered and compared
    assert _status(m, epoch, lock).status == "LOCKED"
    assert fs.renders == renders + 2  # the equivalence was remembered: the fast path again


@pytest.mark.parametrize("changed", [
    _clip(first=dict(FIRST, object_x=6)),  # a visibly different frame under a new render key
    _clip(last=dict(LAST, texture="t2")),  # a changed input blob (texture) that changes the frame
    _clip(prompt="pull out"),  # a prompt edit
    _clip(final="1080p"),  # a changed final resolution
])
def test_visible_changes_are_stale(world, changed):
    m, doc, lock, *_ = world
    st = _status(m, changed, lock)
    assert st.status == "STALE_CONDITIONING" and st.bound


def test_a_changed_reference_blob_that_changes_the_pixels_is_stale(world):
    m, doc, lock, fs, *_ = world
    other = m.store.put_bytes(fs.render_png({"scene": "ref", "texture": "b"}, (300, 200)))
    assert _status(m, _still(other), lock).status == "STALE_CONDITIONING"


def test_accept_repins_without_spending_and_the_next_check_is_fresh(world):
    m, doc, lock, *_ = world
    before = read_lock(lock).assets["gen/clip"]
    changed = _clip(first=dict(FIRST, object_x=6), prompt="pull out")
    edited = manifest(changed, *doc["requests"][1:])
    out = m.materialize(edited, lock)
    assert out.outcomes[0].code == "STALE_CONDITIONING"  # a plain run makes no call
    assert m.accept(edited, "gen/clip", "editor", lock).outcome == "accepted"
    after = read_lock(lock).assets["gen/clip"]
    assert _status(m, changed, lock).status == "LOCKED"
    for key in ("blob", "approval", "provenance", "go_ahead", "media"):
        assert after[key] == before[key]
    assert after["request_hash"] != before["request_hash"]
    assert after["accepted"][0]["by"] == "editor" and after["accepted"][0]["from_request_hash"] == before["request_hash"]
    assert after["conditioning"][0]["blob"] != before["conditioning"][0]["blob"]
    assert m.remote.has_blob(after["conditioning"][0]["blob"])
    assert m.ledger.find("state = 'LOCKED'") and not m.ledger.find("state = 'RESERVED'")


def test_accept_refuses_speech(world):
    m, doc, lock, *_ = world
    with pytest.raises(UsageError):
        m.accept(doc, "narr/intro", "editor", lock)


def test_a_go_ahead_at_720p_does_not_release_a_1080p_final(world, tmp_path):
    m, doc, lock, *_ = world
    (tmp_path / "other").mkdir()  # another checkout of the project
    (tmp_path / "other" / "palladion.json").write_text('{"format": "palladion.project/1", "project": "demo"}')
    lock2 = tmp_path / "other" / "riemann.lock"
    at_720 = manifest(_clip(prompt="a new shot"))
    m.go_ahead(at_720, "gen/clip", "owner")
    at_1080 = manifest(_clip(prompt="a new shot", final="1080p"))
    assert m.materialize(at_1080, lock2).outcomes[0].code == "GO_AHEAD_REQUIRED"


def test_a_fresh_clone_hydrates_the_frozen_pin_to_compare(world, tmp_path):
    m, doc, lock, fs, checks, *_ = world
    clone_store = BlobStore(tmp_path / "clone-blobs")  # an empty cache and an empty ledger
    with Materializer(home=tmp_path / "clone-home", store=clone_store, remote=m.remote,
                      adapters=[MockAdapter(clone_store, tmp_path / "mock")], frame_source=fs) as c:
        epoch = _clip(first=dict(FIRST, epoch=2), last=dict(LAST, epoch=2))
        assert c.status(epoch, LockDirectory(lock)).status == "LOCKED"
        moved = _clip(first=dict(FIRST, object_x=6))
        assert c.status(moved, LockDirectory(lock)).status == "STALE_CONDITIONING"
    entry = read_lock(lock).assets["gen/clip"]
    assert all(clone_store.has(p["blob"]) for p in entry["conditioning"])


def test_accept_is_journaled(world):
    m, doc, lock, *_ = world
    changed = _clip(first=dict(FIRST, object_x=6))
    m.accept(manifest(changed, *doc["requests"][1:]), "gen/clip", "editor", lock)
    (w,) = m.ledger.writes("kind = 'accept'")
    assert w.status == "done" and w.entry == (lock / "assets/gen/clip.json").read_bytes()


def test_accept_does_not_overwrite_an_entry_written_while_it_froze(world, tmp_path, monkeypatch):
    """accept decides on one read of the entry; a write landing after it blocks the accept."""
    m, doc, lock, fs, checks, *_ = world
    other = Materializer(home=tmp_path / "home", store=m.store, remote=m.remote, adapters=[checks], frame_source=fs)
    freeze = m.conditioner.freeze

    def concurrently(*args, **kw):
        pins = freeze(*args, **kw)
        moved = _clip(first=dict(FIRST, object_x=9))
        assert other.accept(manifest(moved, *doc["requests"][1:]), "gen/clip", "other editor", lock).outcome == "accepted"
        return pins

    monkeypatch.setattr(m.conditioner, "freeze", concurrently)
    try:
        changed = _clip(first=dict(FIRST, object_x=6))
        o = m.accept(manifest(changed, *doc["requests"][1:]), "gen/clip", "editor", lock)
        assert o.outcome == "error" and "accept blocked" in o.message
        assert read_lock(lock).assets["gen/clip"]["accepted"][0]["by"] == "other editor"
        assert [w.status for w in m.ledger.writes("kind = 'accept'")] == ["done", "blocked"]
    finally:
        other.close()


def test_a_reference_video_held_only_by_the_remote_is_hydrated_to_be_sent(tmp_path):
    first = BlobStore(tmp_path / "host1-blobs")
    remote = DirectoryRemote(tmp_path / "remote")
    clip = first.put_bytes(b"a reference clip, remote-only on the fresh host")
    push(first, remote, [clip])
    fresh = BlobStore(tmp_path / "host2-blobs")
    req = video("gen/styled", conditioning=[{"role": "reference_video", "source": {"kind": "blob", "blob": clip}}])
    adapter = MockAdapter(fresh, tmp_path / "mock")
    with Materializer(home=tmp_path / "home", store=fresh, remote=remote, adapters=[adapter]) as m:
        (o,) = m.materialize(manifest(req), tmp_path / "riemann.lock").outcomes
    assert o.outcome == "candidate" and fresh.has(clip)
    assert [c["sent"] for c in adapter.calls()] == [[clip]]


def test_a_plate_before_materialization(tmp_path, _isolated_home):
    store = BlobStore(tmp_path / "blobs")
    req = video("gen/new", duration=5, model="recoverable/video")
    caps = {k: spec.capabilities for k, spec in MODELS.items()}
    p1 = plate(req, store, caps)
    p2 = plate(req, BlobStore(tmp_path / "other-blobs"), caps)
    assert p1 == p2
    with Image.open(store.get(p1.blob)) as im:  # decodes as a PNG of the declared aspect
        im.load()
        assert (im.format, im.size, im.mode) == ("PNG", (640, 360), "RGB")
    # layout reads the final rendition's size, whatever the tier: a draft and its final lay out identically
    assert req["tier"] == "draft" and p1.duration_flicks == 5 * 705_600_000 and p1.size == (1920, 1080)
    assert plate(video("gen/new", tier="final", duration=5), store, caps).size == p1.size == declared_size(req, caps)
    assert declared_size(video(renditions={"final": {"resolution": "720p"}}), caps) == (1280, 720)
    sq = image("gen/sq", prompt="square")
    sq["spec"]["aspect"] = [1, 1]
    with Image.open(store.get(plate(sq, store, caps).blob)) as im:
        im.load()
        assert im.size == (360, 360)
    assert not _isolated_home.exists()  # no ledger, no state of any kind


def test_the_plate_is_the_frozen_first_frame_when_one_exists(world, tmp_path):
    m, doc, lock, fs, *_ = world
    fresh = LockDirectory.create(tmp_path / "fresh.lock", "demo", "riemann")
    p = m.plate(doc["requests"][0], fresh)
    entry = read_lock(lock).assets["gen/clip"]
    assert p.blob == entry["conditioning"][0]["blob"] and (p.width, p.height) == (1280, 720)
    assert output_size(m.capabilities[("mock", "unrecoverable/video")], doc["requests"][0]["spec"], {"resolution": "720p"}) == (1280, 720)


def test_approving_a_locked_blob_again_keeps_an_accepted_pin(world):
    m, doc, lock, *_ = world
    changed = _clip(first=dict(FIRST, object_x=6))
    m.accept(manifest(changed, *doc["requests"][1:]), "gen/clip", "editor", lock)
    accepted = (lock / "assets/gen/clip.json").read_bytes()
    entry = read_lock(lock).assets["gen/clip"]
    assert m.approve("gen/clip", entry["blob"], "owner", lock).outcome == "locked"
    assert (lock / "assets/gen/clip.json").read_bytes() == accepted


def test_a_blob_first_frame_that_was_frozen_is_the_plate(tmp_path):
    store = BlobStore(tmp_path / "blobs")
    fs = FakeFrameSource()
    start = store.put_bytes(fs.render_png({"scene": "still"}, (1600, 900)))
    req = video("gen/from-still", model="unrecoverable/video", renditions={"final": {"resolution": "720p"}},
                conditioning=[{"role": "first_frame", "source": {"kind": "blob", "blob": start}}])
    lock = LockDirectory.create(tmp_path / "riemann.lock", "demo", "riemann")
    with Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"),
                      adapters=[MockAdapter(store, tmp_path / "mock")]) as m:
        before = m.plate(req, lock)
        assert before.blob != start and (before.width, before.height) == (640, 360)  # nothing frozen yet
        m.materialize(manifest(req), lock.path)
        frozen = m.ledger.find()[0].call["inputs"][0]["blob"]
        after = m.plate(req, lock)
    assert after.blob == frozen and (after.width, after.height) == (1280, 720)
    with Image.open(store.get(after.blob)) as im:
        im.load()
        assert im.size == (1280, 720)


def test_an_entry_of_another_kind_conditions_nothing_and_is_not_accepted(world):
    """`gen/still` is locked as an image; the script now declares a video there and a clip styled on it."""
    m, doc, lock, *_ = world
    styled = video("gen/styled", conditioning=[{"role": "reference_video", "source": {"kind": "asset", "id": "gen/still"}}])
    edited = manifest(video("gen/still"), styled)
    before = (lock / "assets" / "gen" / "still.json").read_bytes()
    got = {o.asset: o for o in m.materialize(edited, lock).outcomes}
    assert (got["gen/still"].outcome, got["gen/still"].code) == ("rejected", "LOCK_KIND_MISMATCH")
    assert got["gen/styled"].outcome == "waiting" and "locked as image, not video" in got["gen/styled"].message
    out = m.accept(edited, "gen/still", "editor", lock)
    assert (out.outcome, out.code) == ("rejected", "LOCK_KIND_MISMATCH") and "another id" in out.message
    assert (lock / "assets" / "gen" / "still.json").read_bytes() == before  # and the fixture checks no call was made


def test_lock_push_sends_frozen_inputs_and_takes_the_remotes_word_for_blobs_not_here(world, tmp_path):
    m, doc, lock, *_ = world
    entries = read_lock(lock).assets
    pins = {p["blob"] for p in entries["gen/clip"]["conditioning"]}
    named = pins | {e["blob"] for e in entries.values()} | {entries["narr/intro"]["speech"]["alignment_blob"]}
    assert pins and set(m.lock_push(lock)) >= named
    assert all(m.remote.has_blob(b) is not None for b in named)
    fresh = BlobStore(tmp_path / "clone-blobs")  # a clone that fetched nothing
    with Materializer(home=tmp_path / "clone-home", store=fresh, remote=m.remote, adapters=[]) as clone:
        assert set(clone.lock_push(lock)) >= named and not any(fresh.has(b) for b in named)
        gone = sorted(pins)[0]
        m.remote.delete_object("sha256/" + gone.split(":", 1)[1])
        with pytest.raises(MaterializerError) as e:
            clone.lock_push(lock)
        assert e.value.code == "LOCK_BLOB_MISSING" and gone in e.value.message
