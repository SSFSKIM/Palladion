"""The build loop of C6-D11 through a faked builder: the order, SPEECH_REQUEST_DRIFT, partial
manifests, and the stops. ``test_run_engine.py`` runs the same through C1's runner and engine."""

from __future__ import annotations

from palladion_materializer.adapters.mock import MockAdapter
from palladion_materializer.blobstore import BlobStore
from palladion_materializer.blobstore.remote import DirectoryRemote
from palladion_materializer.codes import SPEECH_REQUEST_DRIFT
from palladion_materializer.core import Materializer
from palladion_materializer.engine import Build
from palladion_materializer.formats import read_lock
from palladion_materializer.orchestrate import run

from fakes import FakeBuilder, FakeFrameSource
from helpers import image, manifest, speech, video

MOCK = ("mock", "unrecoverable/speech")


def _materializer(tmp_path):
    store = BlobStore(tmp_path / "blobs")
    return Materializer(home=tmp_path / "home", store=store, remote=DirectoryRemote(tmp_path / "remote"),
                        adapters=[MockAdapter(store, tmp_path / "mock")], frame_source=FakeFrameSource())


def _calls(m):
    """(kind, text or prompt) of each call in the mock's log, through the ledger's attempt."""
    out = []
    for c in m.adapters[MOCK].calls():
        (row,) = m.ledger.find("client_request_id = ?", (c["client_request_id"],))
        out.append((c["kind"], row.identity["spec"].get("text") or row.identity["spec"].get("prompt")))
    return out


def test_steps_run_in_order(tmp_path):
    lock = tmp_path / "riemann.lock"
    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(lambda bound: ([speech(), image()], True), lock), m, lock)
        assert log.ok and log.stopped is None
        assert [s["step"] for s in log.steps] == ["build", "speech", "build", "generation", "push", "done"]
        assert [s["status"] for s in log.builds] == [4, 0]
        assert [o["outcome"] for o in log.steps[1]["outcomes"]] == ["locked"]
        assert [o["outcome"] for o in log.steps[3]["outcomes"]] == ["candidate"]
        assert [k for k, _ in _calls(m)] == ["speech", "image"]
    assert list(read_lock(lock).assets) == ["narr/intro"]


def test_the_run_ends_with_the_remote_holding_every_blob_the_lock_names(tmp_path):
    lock = tmp_path / "riemann.lock"
    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(lambda bound: ([speech()], True), lock), m, lock)
        entry = read_lock(lock).assets["narr/intro"]
        named = sorted({entry["blob"], entry["speech"]["alignment_blob"]})
        assert log.ok and log.steps[-2] == {"step": "push", "ids": named}
        assert all(m.remote.has_blob(i) is not None for i in named)
    store = BlobStore(tmp_path / "blobs")  # no remote: nothing to push, and the run still succeeds
    with Materializer(home=tmp_path / "home", store=store, remote=None, adapters=[MockAdapter(store, tmp_path / "mock")]) as m:
        log = run(FakeBuilder(lambda bound: ([speech()], True), lock), m, lock)
        assert log.ok and [s["step"] for s in log.steps] == ["build", "done"]


def test_a_lock_that_cannot_be_read_for_the_push_stops_the_run(tmp_path, monkeypatch):
    lock = tmp_path / "riemann.lock"
    with _materializer(tmp_path) as m:
        def unreadable(lock_dir):
            raise PermissionError(13, "Permission denied", str(lock_dir))
        monkeypatch.setattr(m, "lock_push", unreadable)
        log = run(FakeBuilder(lambda bound: ([speech()], True), lock), m, lock)
        assert not log.ok and log.steps[-1]["step"] == "stop" and "Permission denied" in log.stopped


def test_a_rehearsal_is_never_taken_for_the_build(tmp_path):
    """`--rehearse` exits 0 with its speech unbound: a silent package over estimated words."""
    class Rehearsing(FakeBuilder):
        def build(self):
            b = super().build()
            b.status, b.package = 0, tmp_path / "rehearsed"
            return b

    lock = tmp_path / "riemann.lock"
    with _materializer(tmp_path) as m:
        log = run(Rehearsing(lambda bound: ([speech(), image()], True), lock), m, lock)
        assert not log.ok and "rehearsal" in log.stopped and not lock.exists()
        assert [s["step"] for s in log.steps] == ["build", "stop"]


def test_an_utterance_that_changes_once_bound_is_drift_and_nothing_is_spent_on_it(tmp_path):
    lock = tmp_path / "riemann.lock"

    def script(bound):
        text = "That is all, folks." if bound("narr/outro") else "That is all."
        return [speech(), speech("narr/outro", text=text), image()], True

    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(script, lock), m, lock)
        assert not log.ok and log.code == SPEECH_REQUEST_DRIFT and log.ids == ["narr/outro"]
        assert "narr/outro" in log.stopped
        assert _calls(m) == [("speech", "Here is x, squared."), ("speech", "That is all.")]  # none for the new text


def test_an_utterance_added_after_a_build_reached_run_is_drift(tmp_path):
    lock = tmp_path / "riemann.lock"

    def script(bound):
        return [speech()] + ([speech("narr/more", text="And more.")] if bound("narr/intro") else []), True

    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(script, lock), m, lock)
        assert log.code == SPEECH_REQUEST_DRIFT and log.ids == ["narr/more"]
        assert [t for _, t in _calls(m)] == ["Here is x, squared."]


def test_lengths_read_at_module_level_at_two_places_take_three_builds(tmp_path):
    lock = tmp_path / "riemann.lock"
    a, b = speech("narr/a", text="First."), speech("narr/b", text="Second.")

    def script(bound):  # stops at the first length it cannot read, with what it declared so far
        if not bound("narr/a"):
            return [a], False
        if not bound("narr/b"):
            return [a, b], False
        return [a, b], True

    builder = FakeBuilder(script, lock)
    with _materializer(tmp_path) as m:
        log = run(builder, m, lock)
        assert log.ok and builder.builds == 3
        assert [(s["status"], s["complete"]) for s in log.builds] == [(4, False), (4, False), (0, True)]
        assert [t for _, t in _calls(m)] == ["First.", "Second."]


def test_a_scene_made_and_not_run_is_reported_with_its_cost_not_refused(tmp_path):
    lock = tmp_path / "riemann.lock"
    other, own = speech("narr/other", text="Never played."), speech("narr/own", text="Played.")

    def script(bound):  # makes two scenes, reads the length of its own before run, then runs one
        if not bound("narr/own"):
            return [other, own], False  # the exit hook's manifest covers every scene made
        return [own], True

    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(script, lock), m, lock)
        assert log.ok
        assert [(u["id"], u["paid_this_run"]) for u in log.unused] == [("narr/other", True)]
        assert log.unused[0]["cost"]["unit"] and log.unused[0]["attempt"].startswith("pldn-")
        assert any("narr/other" in line and "did not run" in line for line in log.lines())
        assert len(_calls(m)) == 2


def _use_said(log) -> list[str]:
    """What the run log says of use: its unused steps and their lines."""
    return [s["id"] for s in log.steps if s["step"] == "unused"] + [ln for ln in log.lines() if "not used" in ln]


def test_a_video_the_package_does_not_play_is_reported_with_its_cost_not_refused(tmp_path):
    """A video the complete build declares and its package plays in no GeneratedClip (the
    runner's report `generated`, of the manifest served) was bought for no frame: materialized
    and not used, with what it cost."""
    lock = tmp_path / "riemann.lock"
    played, forgotten = video("gen/played"), video("gen/forgotten")
    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(lambda bound: ([played, forgotten], True), lock, generated=["gen/played"]), m, lock)
        assert log.ok
        assert [(u["id"], u["request_kind"], u["paid_this_run"]) for u in log.unused] == [
            ("gen/forgotten", "video", True)]
        assert log.unused[0]["attempt"].startswith("pldn-") and log.unused[0]["cost"]["unit"]
        said = "gen/forgotten was materialized and not used: no clip of the built package plays it; it cost"
        assert any(said in line for line in log.lines())
        assert log.as_json()["unused"] == log.unused
        assert len(_calls(m)) == 2  # declaring it still ordered it


def test_the_unused_final_candidate_is_reported_at_its_own_cost_and_attempt(tmp_path):
    """The draft is approved and locked; the final, given its go-ahead, arrives as a candidate
    while the lock still names the draft: the cost and attempt reported are the final's."""
    lock = tmp_path / "riemann.lock"
    draft, final = video("gen/a"), video("gen/a", tier="final")
    with _materializer(tmp_path) as m:
        run(FakeBuilder(lambda bound: ([draft], True), lock, generated=["gen/a"]), m, lock)
        [row] = m.candidates("demo", "riemann")
        assert m.approve("gen/a", row.blob, "owner", lock).outcome == "locked"
        m.go_ahead(manifest(final, project="demo", scene="riemann"), "gen/a", "owner")
        log = run(FakeBuilder(lambda bound: ([final], True), lock, generated=[]), m, lock)
        [cand] = m.candidates("demo", "riemann")
        [u] = log.unused
        assert (u["cost"], u["attempt"], u["paid_this_run"]) == (
            {"amount": "0.24", "unit": "USD"}, cand.client_request_id, True)
        assert u["attempt"] != read_lock(lock).assets["gen/a"]["provenance"]["client_request_id"]


def test_paid_this_run_is_whether_this_run_made_the_call(tmp_path):
    lock = tmp_path / "riemann.lock"
    builder = FakeBuilder(lambda bound: ([video("gen/a")], True), lock, generated=[])
    with _materializer(tmp_path) as m:
        first = run(builder, m, lock)
        second = run(builder, m, lock)  # the candidate awaits approval: no call
        assert [u["paid_this_run"] for u in first.unused] == [True]
        assert [u["paid_this_run"] for u in second.unused] == [False]
        assert first.unused[0]["attempt"] == second.unused[0]["attempt"]
        assert len(_calls(m)) == 1


def _generation(log) -> list[dict]:
    return next(s for s in log.steps if s["step"] == "generation")["outcomes"]


def test_a_final_left_pending_on_the_remote_is_reported_at_its_own_cost_paid_on_its_run_only(tmp_path, monkeypatch):
    """The draft ($0.10) is locked; the final ($0.24) is called while the blob remote is down,
    so it waits FETCHED: both that run and the retry name the final at its own cost, paid on
    the first only, and neither names the draft."""
    from palladion_materializer.blobstore.remote import RemoteError

    lock = tmp_path / "riemann.lock"
    draft, final = video("gen/a"), video("gen/a", tier="final")
    with _materializer(tmp_path) as m:
        run(FakeBuilder(lambda bound: ([draft], True), lock, generated=["gen/a"]), m, lock)
        [row] = m.candidates("demo", "riemann")
        assert m.approve("gen/a", row.blob, "owner", lock).outcome == "locked"
        drafted = read_lock(lock).assets["gen/a"]["provenance"]
        m.go_ahead(manifest(final, project="demo", scene="riemann"), "gen/a", "owner")

        def down(*_a, **_k):
            raise RemoteError("the remote is unavailable")

        builder = FakeBuilder(lambda bound: ([final], True), lock, generated=[])
        with monkeypatch.context() as mp:
            mp.setattr(m.remote, "push_blob", down)
            first = run(builder, m, lock)
        second = run(builder, m, lock)
        [made] = m.ledger.find("tier = ?", ("final",))
        assert [o["outcome"] for o in _generation(first)] == ["pending-remote"]
        [u1], [u2] = first.unused, second.unused
        paid = {"amount": "0.24", "unit": "USD"}
        assert (u1["cost"], u1["attempt"], u1["paid_this_run"]) == (paid, made.client_request_id, True)
        assert (u2["cost"], u2["attempt"], u2["paid_this_run"]) == (paid, made.client_request_id, False)
        assert drafted["client_request_id"] not in (u1["attempt"], u2["attempt"])
        assert len(_calls(m)) == 2


def test_a_call_the_provider_charged_and_then_failed_is_this_runs_call(tmp_path, monkeypatch):
    """The provider accepted and charged the call, and its job failed: the outcome is `failed`,
    and this invocation made the call all the same."""
    lock = tmp_path / "riemann.lock"
    with _materializer(tmp_path) as m:
        monkeypatch.setenv("PALLADION_MOCK_FAULTS", "job_fails")
        log = run(FakeBuilder(lambda bound: ([video("gen/a")], True), lock, generated=[]), m, lock)
        [o] = log.outcomes  # the failed outcome stops the run
        assert o.outcome == "failed" and o.called is True
        [u] = log.unused
        assert (u["attempt"], u["paid_this_run"]) == (o.attempt, True)
        assert len(_calls(m)) == 1


def test_called_serializes_as_an_outcome_without_it(capsys):
    """`called` is the run's own reading: materialize.json (the run log), a run-log step and the
    CLI's JSON carry an outcome as they did before the field existed."""
    import argparse

    from palladion_materializer import cli
    from palladion_materializer.core import Outcome
    from palladion_materializer.formats.jsonio import dump_bytes
    from palladion_materializer.orchestrate import RunLog

    base = dict(asset="gen/a", outcome="failed", tier="draft", attempt="pldn-1", message="the job failed")
    made, plain = Outcome(**base, called=True), Outcome(**base)
    logs = []
    for o in (made, plain):
        log = RunLog()
        log.step("generation", outcomes=[o.as_json()], walked=[])
        log.stop("generation is not done", [o.asset], [o])
        logs.append((log.steps, dump_bytes(log.as_json())))
    assert logs[0] == logs[1] and b"called" not in logs[0][1]
    for o in (made, plain):
        cli._outcomes(argparse.Namespace(json=True), [o])
    out = capsys.readouterr().out.splitlines()
    assert len(out) == 2 and out[0] == out[1] and "called" not in out[0]


def test_a_take_the_provider_refused_is_not_reported_unused(tmp_path, monkeypatch):
    lock = tmp_path / "riemann.lock"
    with _materializer(tmp_path) as m:
        monkeypatch.setenv("PALLADION_MOCK_FAULTS", "reject")
        log = run(FakeBuilder(lambda bound: ([video("gen/a")], True), lock, generated=[]), m, lock)
    assert log.unused == [] and _use_said(log) == []


def test_a_report_without_generated_says_nothing_of_use(tmp_path):
    """An older runner's report: nothing is known of which videos the package plays."""
    lock = tmp_path / "riemann.lock"
    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(lambda bound: ([video("gen/a")], True), lock), m, lock)
        assert log.ok and log.unused == [] and _use_said(log) == []


def test_a_report_of_another_manifest_says_nothing_of_use(tmp_path):
    """The report names another requests.json than the one served (an earlier build's, another
    scene's): its `generated` is not this manifest's package's."""
    lock = tmp_path / "riemann.lock"
    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(lambda bound: ([video("gen/a")], True), lock, generated=[],
                              manifest_id="sha256:" + "0" * 64), m, lock)
        assert log.ok and log.unused == [] and _use_said(log) == []


def test_a_run_that_stops_at_unbound_requests_says_nothing_of_use(tmp_path, monkeypatch):
    """A run stopped before a package was built: even a report that claims one plays nothing
    is not read for use."""
    lock = tmp_path / "riemann.lock"

    class Claims(FakeBuilder):
        def build(self):
            b = super().build()
            b.report["generated"] = []  # as if a package played nothing
            return b

    with _materializer(tmp_path) as m:
        monkeypatch.setenv("PALLADION_MOCK_FAULTS", "drop_reply")  # the speech step leaves it unbound
        log = run(Claims(lambda bound: ([speech(), video("gen/a")], True), lock), m, lock)
    assert not log.ok and log.stopped and log.unused == [] and _use_said(log) == []


def test_a_build_that_still_reports_what_this_run_bound_stops_and_a_rerun_makes_no_call(tmp_path):
    lock = tmp_path / "riemann.lock"
    blind = lambda bound: ([speech()], True)  # noqa: E731

    class Blind(FakeBuilder):  # reads another blob store: never sees the entry as bound
        def build(self):
            b = super().build()
            return Build(4, b.manifest, {**b.report, "unbound": ["narr/intro"]})

    with _materializer(tmp_path) as m:
        log = run(Blind(blind, lock), m, lock)
        assert not log.ok and log.ids == ["narr/intro"] and len(log.builds) == 2
        log = run(Blind(blind, lock), m, lock)
        assert not log.ok and log.ids == ["narr/intro"]
        assert len(_calls(m)) == 1


def test_any_other_failing_status_stops_with_nothing_spent(tmp_path):
    lock = tmp_path / "riemann.lock"

    class Failing:
        def build(self):
            return Build(1, None, {"job_error": "x"}, output="Traceback ...")

    with _materializer(tmp_path) as m:
        log = run(Failing(), m, lock)
        assert not log.ok and "status 1" in log.stopped and _calls(m) == []
        assert log.builds[0]["output"] == "Traceback ..."


def test_speech_that_is_not_bound_after_its_step_stops_before_the_next_build(tmp_path, monkeypatch):
    lock = tmp_path / "riemann.lock"
    builder = FakeBuilder(lambda bound: ([speech(), image()], True), lock)
    with _materializer(tmp_path) as m:
        monkeypatch.setenv("PALLADION_MOCK_FAULTS", "drop_reply")
        log = run(builder, m, lock)
    assert builder.builds == 1 and not log.ok
    assert [(o.asset, o.code) for o in log.outcomes] == [("narr/intro", "UNKNOWN_PENDING_RECONCILE")]


def test_a_partial_build_that_replaces_what_stopped_the_last_one_stops_before_spending_again(tmp_path):
    lock = tmp_path / "riemann.lock"
    n = [0]

    def script(bound):  # a fresh id on every run, its length read at module level: never complete
        n[0] += 1
        return [speech(f"narr/take{n[0]}", text=f"Take {n[0]}.")], False

    with _materializer(tmp_path) as m:
        log = run(FakeBuilder(script, lock), m, lock)
        assert not log.ok and log.ids == ["narr/take1"] and len(log.builds) == 2
        assert len(_calls(m)) == 1


def test_a_build_that_exits_0_without_a_package_of_its_own_stops(tmp_path):
    class NoRun:  # a script that never reaches palladion.run: status 0, no report, no package
        def build(self):
            return Build(0, None, {})

    with _materializer(tmp_path) as m:
        log = run(NoRun(), m, tmp_path / "riemann.lock")
        assert not log.ok and "palladion.run" in log.stopped


def test_a_second_run_on_the_same_output_directory_is_refused(tmp_path):
    import fcntl
    import subprocess
    import sys

    (tmp_path / "scene.py").write_text("")
    out = tmp_path / "out"
    out.mkdir()
    with open(out / ".materialize.lock", "a") as held:
        fcntl.flock(held, fcntl.LOCK_EX)
        p = subprocess.run([sys.executable, "-m", "palladion_materializer.cli", "--home", str(tmp_path / "home"),
                            "--remote", "none", "run", str(tmp_path / "scene.py"), "--out", str(out)],
                           capture_output=True, text=True)
    assert p.returncode == 2 and "another palladion-materializer run" in p.stderr


def test_a_fresh_clone_fetches_what_its_lock_names_and_builds_again(tmp_path):
    lock, script = tmp_path / "riemann.lock", lambda bound: ([speech()], True)
    with _materializer(tmp_path / "first") as m:
        assert run(FakeBuilder(script, lock), m, lock).ok
    (blob,) = {e["blob"] for e in read_lock(lock).assets.values()}

    class Clone(FakeBuilder):
        def build(self):  # as the runner: a blob that isn't here ends the build, and the manifest says what was asked for
            b = super().build()
            if m.store.has(blob):
                return b
            return Build(1, b.manifest, {**b.report, "diagnostic": {"code": "LOCK_BLOB_MISSING"}}, output="narr/intro: not in the store")

    store = BlobStore(tmp_path / "clone" / "blobs")
    for remote, ok in ((DirectoryRemote(tmp_path / "nothing"), False), (DirectoryRemote(tmp_path / "first" / "remote"), True)):
        with Materializer(home=tmp_path / "clone" / "home", store=store, remote=remote, adapters=[MockAdapter(store, tmp_path / "clone" / "mock")],
                          frame_source=FakeFrameSource()) as m:
            log = run(Clone(script, lock), m, lock)
            assert log.ok is ok and _calls(m) == []
            assert [s["step"] for s in log.steps][:3] == (["build", "restore", "build"] if ok else ["build", "stop"])
            assert ("  narr/intro: not in the store" in log.lines()) is not ok  # why it stopped, in the script's own words


def test_the_times_of_letters_are_there_before_the_build_that_moves_lips_by_them(tmp_path):
    """A build without them fails not at all, and lips go by the words alone: also where the sound is here and they aren't."""
    lock, script = tmp_path / "riemann.lock", lambda bound: ([speech()], True)
    with _materializer(tmp_path / "first") as m:
        assert run(FakeBuilder(script, lock), m, lock).ok
        entry = read_lock(lock).assets["narr/intro"]
        sound = m.store.get(entry["blob"]).read_bytes()
    seen = []

    class Clone(FakeBuilder):
        def build(self):
            seen.append(m.store.has(entry["speech"]["alignment_blob"]))
            return super().build()

    remote = DirectoryRemote(tmp_path / "first" / "remote")
    for here in (True, False):
        store = BlobStore(tmp_path / f"clone-{here}" / "blobs")
        with Materializer(home=tmp_path / f"clone-{here}" / "home", store=store, remote=remote, adapters=[MockAdapter(store, tmp_path / "mock")]) as m:
            if here:
                store.put_bytes(sound)
                assert run(Clone(script, lock), m, lock).ok and seen == [True]
            else:
                assert m.restore(lock) == ["narr/intro"] and store.has(entry["speech"]["alignment_blob"])
