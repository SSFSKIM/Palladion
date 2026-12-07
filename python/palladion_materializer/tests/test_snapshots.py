"""A decision is made on a snapshot, and its write is conditioned on exactly that snapshot (C6-D9)."""

from __future__ import annotations

import pytest

from palladion_materializer import ledger as L
from palladion_materializer.adapters.mock import MockAdapter
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.core import Materializer
from palladion_materializer.formats import read_lock

from helpers import image, manifest, speech, video


def _m(tmp_path, store, **kw):
    return Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"),
                        adapters=[MockAdapter(store, tmp_path / "mock")], **kw)


def test_a_rejection_landing_after_approve_looked_up_the_candidate_wins(tmp_path, monkeypatch):
    store = BlobStore(tmp_path / "blobs")
    lock = tmp_path / "riemann.lock"
    with _m(tmp_path, store) as a, _m(tmp_path, store) as b:
        (o,) = a.materialize(manifest(image()), lock).outcomes
        assert o.outcome == "candidate"
        looked_up = a._attempt_with_blob

        def then_rejected(*args):
            row = looked_up(*args)
            assert row.state == L.DELIVERED
            assert b.reject("gen/sketch", o.blob, "editor", lock).outcome == "rejected"
            return row

        monkeypatch.setattr(a, "_attempt_with_blob", then_rejected)
        out = a.approve("gen/sketch", o.blob, "owner", lock)
        assert out.outcome == "rejected" and "not approved" in out.message
        assert a.ledger.writes() == [] and [r.state for r in a.ledger.find()] == [L.REJECTED]
    assert "gen/sketch" not in read_lock(lock).assets


def test_an_adoption_is_journaled_only_for_a_locked_attempt_with_those_entry_bytes(tmp_path):
    store = BlobStore(tmp_path / "blobs")
    lock = tmp_path / "riemann.lock"
    with _m(tmp_path, store) as m:
        (o,) = m.materialize(manifest(image()), lock).outcomes
        (row,) = m.ledger.find()
        args = ("adopt", "demo", "riemann", "gen/sketch", str(tmp_path / "b.lock"))
        with pytest.raises(L.StateConflict):  # DELIVERED, not LOCKED
            m.ledger.intend(*args, b"{}", "sha256:" + "0" * 64, None, source=row.id)
        assert m.approve("gen/sketch", o.blob, "owner", lock).outcome == "locked"
        locked = m.ledger.get(row.id)
        with pytest.raises(L.StateConflict):  # other bytes than the attempt's recorded entry
            m.ledger.intend(*args, locked.entry + b" ", "sha256:" + "0" * 64, None, source=row.id)
        assert [w.kind for w in m.ledger.writes()] == ["lock"]


class Counting(MockAdapter):
    """Counts recoveries, and fails loudly past a bound instead of looping forever."""

    recoveries = 0

    def recover(self, view):
        self.recoveries += 1
        if self.recoveries > 20:
            raise AssertionError("recovery keeps returning the same job; the row loops")
        return super().recover(view)


def test_recovery_that_names_the_stored_job_again_stops_until_it_answers(tmp_path, monkeypatch):
    store = BlobStore(tmp_path / "blobs")
    lock = tmp_path / "riemann.lock"
    adapter = Counting(store, tmp_path / "mock")
    monkeypatch.setenv("PALLADION_MOCK_FAULTS", "job_vanished")
    with Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"),
                      adapters=[adapter], wait_s=0.3, poll_interval=0.05) as m:
        (o,) = m.materialize(manifest(video()), lock).outcomes
        assert o.outcome == "unknown" and "no longer answers" in o.message
        (row,) = m.ledger.find()
        assert row.state == L.UNKNOWN and row.provider_ids["job"].startswith("mockjob-")
        assert m.walk().walked[0].outcome == "unknown"  # the walk stops at once too
        monkeypatch.delenv("PALLADION_MOCK_FAULTS")
        (w,) = m.walk().walked  # the job answers again: fetched, never resubmitted
        assert w.outcome == "candidate" and m.ledger.get(row.id).provider_ids == row.provider_ids
    assert len(adapter.calls()) == 1


def test_a_run_does_not_adopt_over_an_approval_landing_after_its_own_lock_write(tmp_path, monkeypatch):
    store = BlobStore(tmp_path / "blobs")
    lock = tmp_path / "riemann.lock"
    doc = manifest(speech())
    with _m(tmp_path, store) as a, _m(tmp_path, store) as b:
        (first,) = a.materialize(doc, lock).outcomes
        first_bytes = (lock / "assets/narr/intro.json").read_bytes()
        drive = a._drive

        def then_take_one_approved_again(*args, **kw):
            o = drive(*args, **kw)  # take two is locked into the checkout by this run
            assert o.outcome == "locked" and o.blob != first.blob
            assert b.approve("narr/intro", first.blob, "owner", lock).outcome == "adopted"
            return o

        monkeypatch.setattr(a, "_drive", then_take_one_approved_again)
        (second,) = a.materialize(doc, lock, ids=["narr/intro"], regenerate=True).outcomes
        assert second.outcome == "locked"
    assert (lock / "assets/narr/intro.json").read_bytes() == first_bytes  # the later approval stands
