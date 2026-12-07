"""What M3's adapters rely on: registration by (provider, model), the row's account, the recovery view."""

from __future__ import annotations

from palladion_materializer.adapters.mock import MODELS, MockAdapter
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.core import Materializer

from helpers import image, manifest, speech


class OneModel(MockAdapter):
    """A mock adapter serving only some models, under its own account."""

    def __init__(self, store, state_dir, models, account="mock:local"):
        super().__init__(store, state_dir, account_label=account)
        self.only = {k: v for k, v in MODELS.items() if k[1] in models}
        self.recover_views = []

    def capabilities(self):
        return self.only

    def recover(self, view):
        self.recover_views.append(view)
        return super().recover(view)


def _m(tmp_path, adapters):
    store = adapters[0].store
    return Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"), adapters=adapters)


def test_two_adapters_of_one_provider_each_serve_their_models(tmp_path):
    store = BlobStore(tmp_path / "blobs")
    images = OneModel(store, tmp_path / "mock-images", {"unrecoverable/image"})
    voices = OneModel(store, tmp_path / "mock-speech", {"unrecoverable/speech"})
    with _m(tmp_path, [images, voices]) as m:
        rep = m.materialize(manifest(speech(), image()), tmp_path / "riemann.lock")
    assert [o.outcome for o in rep.outcomes] == ["locked", "candidate"]
    assert [c["kind"] for c in images.calls()] == ["image"] and [c["kind"] for c in voices.calls()] == ["speech"]


def test_a_row_is_resumed_only_under_its_own_account_and_recovery_sees_the_submit_time(tmp_path, monkeypatch):
    store = BlobStore(tmp_path / "blobs")
    first = OneModel(store, tmp_path / "mock", {"recoverable/image"})
    monkeypatch.setenv("PALLADION_MOCK_FAULTS", "drop_reply")
    with _m(tmp_path, [first]) as m:
        # Recovery is attempted at once; hold it back by making the adapter find nothing yet.
        monkeypatch.setattr(first, "recover", lambda view: first.recover_views.append(view))
        m.materialize(manifest(image(model="recoverable/image")), tmp_path / "riemann.lock")
        row = m.ledger.find()[0]
        assert row.state == "UNKNOWN_PENDING_RECONCILE" and len(first.calls()) == 1
        assert first.recover_views[0].submitted_at == row.submitted_at is not None
    monkeypatch.delenv("PALLADION_MOCK_FAULTS")
    other = OneModel(store, tmp_path / "mock", {"recoverable/image"}, account="mock:other")
    with _m(tmp_path, [other]) as m:
        rep = m.walk()
        assert other.recover_views == [] and m.ledger.find()[0].state == "UNKNOWN_PENDING_RECONCILE"
        assert "not the one this attempt was reserved under" in rep.walked[0].message
    same = OneModel(store, tmp_path / "mock", {"recoverable/image"})
    with _m(tmp_path, [same]) as m:
        m.walk()
        assert m.ledger.find()[0].state == "DELIVERED" and len(same.calls()) == 1
