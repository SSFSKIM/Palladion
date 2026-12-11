"""Frames that show clips (C6-D10): a conditioning frame within clip B depends on B, and a ring
over those edges and ``asset`` sources is CONDITIONING_CYCLE. Against a fake frame source that
prints ``index`` and ``within`` (the real one does from C1's next head)."""

from __future__ import annotations

import pytest

from palladion_materializer.adapters.mock import MockAdapter
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.codes import CONDITIONING_CYCLE, MaterializerError
from palladion_materializer.core import Materializer
from palladion_materializer.formats import read_lock
from palladion_materializer.orchestrate import run

from fakes import FakeBuilder, FakeFrameSource
from helpers import manifest, video

MODEL = ("mock", "recoverable/video")


def clip(rid, *, within=(), index=None):
    """A draft video whose first frame is a render source; ``within`` and ``index`` are what the
    fake frame source prints for it (no ``index``/``within``: an older daemon's row)."""
    frame = {"scene": rid, "object_x": 3}
    if within is not None:
        frame["within"] = list(within)
    if index is not None:
        frame["index"] = index
    cond = [{"role": "first_frame", "source": {"kind": "render", "frame": frame}}]
    return video(rid, model="recoverable/video", conditioning=cond)


@pytest.fixture
def m(tmp_path):
    store = BlobStore(tmp_path / "blobs")
    fs = FakeFrameSource()
    with Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"),
                      adapters=[MockAdapter(store, tmp_path / "mock")], frame_source=fs) as mat:
        mat.fs = fs
        yield mat


def _nothing_happened(m, tmp_path):
    assert m.adapters[MODEL].calls() == [] and m.ledger.find() == [] and m.fs.renders == 0
    assert not (tmp_path / "blobs" / "sha256").exists()  # nothing frozen


def test_a_frame_within_its_own_clip_is_a_cycle(m, tmp_path):
    with pytest.raises(MaterializerError) as e:
        m.materialize(manifest(clip("gen/a", within=["gen/a"], index=10)), tmp_path / "riemann.lock")
    assert e.value.code == CONDITIONING_CYCLE and e.value.ids == ("gen/a",) and "gen/a -> gen/a" in e.value.message
    _nothing_happened(m, tmp_path)


def test_two_requests_each_within_the_others_clip_are_a_cycle_naming_the_ring(m, tmp_path):
    doc = manifest(clip("gen/a", within=["gen/b"]), clip("gen/b", within=["gen/a"]))
    with pytest.raises(MaterializerError) as e:
        m.materialize(doc, tmp_path / "riemann.lock")
    assert e.value.code == CONDITIONING_CYCLE and e.value.ids == ("gen/a", "gen/b")
    _nothing_happened(m, tmp_path)
    items = {i["id"]: i for i in m.plan(doc, tmp_path / "riemann.lock")}  # plan reports it too
    assert {i["code"] for i in items.values()} == {CONDITIONING_CYCLE}


RING_FIX = ("Break the ring: each request on it drops every first=, last=, references= or reference_video= input "
            "that is a frame or output of a request on the ring, itself included; a video that drops first= drops "
            "its last= too. Conditioning forward inside the ring is then yours to re-add.")


def test_the_rings_message_names_the_agreed_remedy_and_no_alternative(m, tmp_path):
    """The words the registry's fix line and the SDK's ring end with: one remedy whoever raises it."""
    import sys
    from pathlib import Path

    if sys.version_info >= (3, 11):
        import tomllib
    else:  # the materializer's Python 3.10 hosts
        import tomli as tomllib

    with pytest.raises(MaterializerError) as e:
        m.materialize(manifest(clip("gen/a", within=["gen/b"]), clip("gen/b", within=["gen/a"])),
                      tmp_path / "riemann.lock")
    assert RING_FIX in e.value.message and "move the frame outside the clip's span" not in e.value.message.lower()
    registry = Path(__file__).resolve().parents[3] / "cpp" / "ir" / "diagnostics" / "c6.toml"
    assert tomllib.loads(registry.read_text())[CONDITIONING_CYCLE]["fix"] == RING_FIX


def test_a_ring_through_an_asset_source_is_a_cycle(m, tmp_path):
    doc = manifest(clip("gen/a", within=["gen/b"]),
                   video("gen/b", model="recoverable/video",
                         conditioning=[{"role": "first_frame", "source": {"kind": "render", "frame": {"scene": "b"}}}]),
                   )
    doc["requests"][1]["conditioning"] = [{"role": "reference_video", "source": {"kind": "asset", "id": "gen/c"}}]
    doc["requests"].append(video("gen/c", model="recoverable/video", conditioning=[
        {"role": "first_frame", "source": {"kind": "render", "frame": {"scene": "c", "within": ["gen/a"]}}}]))
    with pytest.raises(MaterializerError) as e:
        m.materialize(doc, tmp_path / "riemann.lock")
    assert e.value.code == CONDITIONING_CYCLE and e.value.ids == ("gen/a", "gen/b", "gen/c")
    _nothing_happened(m, tmp_path)


def test_a_frame_within_another_clip_waits_until_it_is_bound_then_is_frozen_and_sent(m, tmp_path):
    lock = tmp_path / "riemann.lock"
    doc = manifest(clip("gen/b", within=["gen/a"], index=42), clip("gen/a", within=[]))
    out = {o.asset: o for o in m.materialize(doc, lock).outcomes}
    assert out["gen/a"].outcome == "candidate"
    assert out["gen/b"].outcome == "waiting" and "gen/a" in out["gen/b"].message
    assert len(m.adapters[MODEL].calls()) == 1 and m.fs.renders == 1  # gen/a's frame only
    assert m.approve("gen/a", out["gen/a"].blob, "owner", lock).outcome == "locked"
    out = {o.asset: o for o in m.materialize(doc, lock).outcomes}
    assert out["gen/b"].outcome == "candidate" and len(m.adapters[MODEL].calls()) == 2
    assert m.approve("gen/b", out["gen/b"].blob, "owner", lock).outcome == "locked"
    (pin,) = read_lock(lock).assets["gen/b"]["conditioning"]
    assert pin["frame"] == {"scene": "gen/b", "object_x": 3, "within": ["gen/a"], "index": 42} and pin["index"] == 42


def test_rows_without_index_or_within_behave_as_before_and_unknown_ids_are_no_edge(m, tmp_path):
    lock = tmp_path / "riemann.lock"
    doc = manifest(clip("gen/a", within=None), clip("gen/b", within=["gen/elsewhere"]))
    out = {o.asset: o.outcome for o in m.materialize(doc, lock).outcomes}
    assert out == {"gen/a": "candidate", "gen/b": "candidate"}
    for row in m.candidates():
        m.approve(row.asset, row.blob, "owner", lock)
    (pin,) = read_lock(lock).assets["gen/a"]["conditioning"]
    assert pin["frame"] == {"scene": "gen/a", "object_x": 3} and "index" not in pin


def test_each_run_reads_the_frames_of_its_own_last_build(m, tmp_path):
    """A frame source is made per built package; one run's resolution never answers another's."""
    lock = tmp_path / "riemann.lock"
    doc = manifest(clip("gen/b", within=None), clip("gen/a"))
    made = []

    class Rows(FakeFrameSource):  # pkg1 resolves gen/b's frame inside gen/a; pkg2 outside it
        def __init__(self, package):
            super().__init__()
            self.package = package

        def frame_row(self, descriptor, size):
            row = super().frame_row(descriptor, size)
            if descriptor["scene"] == "gen/b":
                row["within"] = ["gen/a"] if self.package.name == "pkg1" else []
            return row

    def _generation(log):
        (step,) = [s for s in log.steps if s["step"] == "generation"]
        return step

    def frames(package):
        made.append(Rows(package))
        return made[-1]

    builder = FakeBuilder(lambda bound: (doc["requests"], True), lock)
    log = run(builder, m, lock, frames=frames)
    assert {o["asset"]: o["outcome"] for o in _generation(log)["outcomes"]}["gen/b"] == "waiting"
    log = run(builder, m, lock, frames=frames)
    assert {o["asset"]: o["outcome"] for o in _generation(log)["outcomes"]}["gen/b"] == "candidate"
    assert [f.package.name for f in made] == ["pkg1", "pkg2"] and made[0] is not made[1]


def test_a_pin_records_frame_and_index_only_on_a_render_source(m, tmp_path):
    lock = tmp_path / "riemann.lock"
    doc = manifest(clip("gen/a", index=7))
    (o,) = m.materialize(doc, lock).outcomes
    m.approve("gen/a", o.blob, "owner", lock)
    entry = read_lock(lock).assets["gen/a"]
    from palladion_materializer.formats import validate_entry

    for bad in ({"index": -1}, {"frame": "7"}):
        e = dict(entry, conditioning=[dict(entry["conditioning"][0], **bad)])
        with pytest.raises(MaterializerError):
            validate_entry(e)
    assert entry["conditioning"][0]["index"] == 7


def test_a_cycle_stops_a_run_at_generation_with_nothing_spent(m, tmp_path):
    lock = tmp_path / "riemann.lock"
    doc = manifest(clip("gen/a", within=["gen/a"]))
    log = run(FakeBuilder(lambda bound: (doc["requests"], True), lock), m, lock,
              frames=lambda package: m.fs)
    assert not log.ok and log.code == CONDITIONING_CYCLE and log.ids == ["gen/a"]
    _nothing_happened(m, tmp_path)


def test_a_clip_bound_after_the_frames_were_built_still_waits(m, tmp_path):
    lock = tmp_path / "riemann.lock"
    doc = manifest(clip("gen/b", within=["gen/a"]), clip("gen/a"))
    (o,) = [o for o in m.materialize(doc, lock).outcomes if o.asset == "gen/a"]
    m.approve("gen/a", o.blob, "owner", lock)
    out = {o.asset: o for o in m.materialize(doc, lock, bound_before={}).outcomes}  # built before the approval
    assert out["gen/b"].outcome == "waiting" and "build again" in out["gen/b"].message
    other = {"gen/a": "sha256:" + "0" * 64}  # built when another take was bound
    out = {o.asset: o for o in m.materialize(doc, lock, bound_before=other).outcomes}
    assert out["gen/b"].outcome == "waiting"
    out = {o.asset: o for o in m.materialize(doc, lock, bound_before={"gen/a": o.blob}).outcomes}
    assert out["gen/b"].outcome == "candidate"
