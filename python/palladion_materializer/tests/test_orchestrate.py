"""The order of root I2 through faked ports; SPEECH_REQUEST_DRIFT (C6-D11)."""

from __future__ import annotations

import pytest

from palladion_materializer.adapters.mock import MockAdapter
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.codes import SPEECH_REQUEST_DRIFT, MaterializerError
from palladion_materializer.core import Materializer
from palladion_materializer.formats import read_lock
from palladion_materializer.orchestrate import run

from fakes import FakeBuilder, FakeFrameSource
from helpers import image, manifest, speech


def _materializer(tmp_path):
    store = BlobStore(tmp_path / "blobs")
    return Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"),
                        adapters=[MockAdapter(store, tmp_path / "mock")], frame_source=FakeFrameSource())


def test_steps_run_in_order(tmp_path):
    doc = manifest(speech(), image())
    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(doc, doc), m, tmp_path / "riemann.lock")
        assert log.steps == ["1 build", "2 speech", "3 build", "7-8 conditioning and generation"]
        assert [o.outcome for o in log.speech.outcomes] == ["locked"]
        assert [o.outcome for o in log.generation.outcomes] == ["candidate"]
        assert [c["kind"] for c in m.adapters[("mock", "unrecoverable/speech")].calls()] == ["speech", "image"]
    assert list(read_lock(tmp_path / "riemann.lock").assets) == ["narr/intro"]


def test_a_changed_speech_request_in_the_second_build_fails_naming_the_asset(tmp_path):
    first = manifest(speech(), speech("narr/outro", text="That is all."), image())
    second = manifest(speech(), speech("narr/outro", text="That is all, folks."), image())
    with _materializer(tmp_path) as m:
        with pytest.raises(MaterializerError) as e:
            run(FakeBuilder(first, second), m, tmp_path / "riemann.lock")
        assert e.value.code == SPEECH_REQUEST_DRIFT and e.value.ids == ("narr/outro",)
        assert "narr/outro" in str(e.value)
        assert [c["kind"] for c in m.adapters[("mock", "unrecoverable/speech")].calls()] == ["speech", "speech"]  # no generation after drift


def test_the_second_build_waits_until_every_speech_request_is_bound(tmp_path, monkeypatch):
    doc = manifest(speech(), image())
    builder = FakeBuilder(doc, doc)
    with _materializer(tmp_path) as m:
        monkeypatch.setenv("PALLADION_MOCK_FAULTS", "drop_reply")
        log = run(builder, m, tmp_path / "riemann.lock")
    assert builder.builds == 1 and log.steps == ["1 build", "2 speech"] and log.generation is None
    assert [(o.asset, o.code) for o in log.stopped] == [("narr/intro", "UNKNOWN_PENDING_RECONCILE")]
