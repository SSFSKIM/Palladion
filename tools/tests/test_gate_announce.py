"""tools/lib/gate_announce.py: the line the gate keeps on a shared machine while it holds the slot."""

import os
import re
import signal
import subprocess
import sys
import time
from datetime import datetime, timedelta, timezone

import pytest
from conftest import REPO, write

sys.path.insert(0, str(REPO / "tools/lib"))
import gate_announce  # noqa: E402

# The drop-in's format as its owner gave it: two UTC stamps to the minute, no seconds,
# single spaces, a non-empty reason, one line.
FORMAT = re.compile(r"^(\d{4}-\d{2}-\d{2}T\d{2}:\d{2})Z (\d{4}-\d{2}-\d{2}T\d{2}:\d{2})Z (\S.*)\n$")


def at(s: str) -> datetime:
    return datetime.fromisoformat(s).replace(tzinfo=timezone.utc)


def stamps(text: str) -> tuple[datetime, datetime, str]:
    m = FORMAT.match(text)
    assert m, repr(text)
    return at(m[1]), at(m[2]), m[3]


def test_the_line_is_to_the_minute_from_this_minute_for_20_to_30_minutes():
    text = gate_announce.line(at("2026-12-08T03:10:47.25"), "palladion run 20261207-191005-c1-k3-f614710-51736")
    assert text == "2026-12-08T03:10Z 2026-12-08T03:35Z palladion run 20261207-191005-c1-k3-f614710-51736\n"
    start, until, _ = stamps(text)
    assert timedelta(minutes=20) <= until - start <= timedelta(minutes=30)
    # across midnight and a year's end, and from a clock that is not UTC
    later = datetime(2027, 1, 1, 9, 50, 59, tzinfo=timezone(timedelta(hours=9)))
    assert gate_announce.line(later, "r") == "2027-01-01T00:50Z 2027-01-01T01:15Z r\n"
    assert gate_announce.line(at("2026-12-31T23:59:59"), "r") == "2026-12-31T23:59Z 2027-01-01T00:24Z r\n"


@pytest.mark.parametrize("reason", ["", " lead", "two\nlines", "a # b", "trailing\n"])
def test_a_reason_their_reader_could_misread_is_refused(reason):
    with pytest.raises(ValueError):
        gate_announce.line(at("2026-12-08T03:10"), reason)


class Clock:
    """A fake time: waiting advances it, and the node ends at `end`."""

    def __init__(self, t, end):
        self.t, self.end = t, end

    def now(self):
        return self.t

    def wait(self, seconds):  # the keeper's stop.wait: True once the node is over
        self.t = min(self.t + timedelta(seconds=seconds), self.end)
        return self.t >= self.end


def test_the_refresh_keeps_until_ahead_of_a_node_that_runs_long(tmp_path):
    path = tmp_path / "ci-quiet.d" / "palladion"
    path.parent.mkdir()
    start = at("2026-12-08T03:10:30")
    clock = Clock(start, start + timedelta(hours=3, minutes=7, seconds=13))
    written = []  # (when, the line)
    a = gate_announce.Announcement(str(path), "palladion run x", say=pytest.fail, now=clock.now)
    real_write = a.write

    def write_and_record():
        real_write()
        written.append((clock.now(), path.read_text()))

    a.write = write_and_record
    a.write()  # when the slot is taken
    a.keep(clock.wait)
    assert len(written) > 30
    for (t, text), (t_next, _) in zip(written, written[1:] + [(clock.end, None)]):
        line_from, until, reason = stamps(text)
        assert line_from <= t < until and reason == "palladion run x"
        # in force from this write until past the next one (or the node's end): never a gap
        assert until - t_next >= timedelta(minutes=15), (t, text, t_next)
        assert until - t <= gate_announce.WINDOW


def test_the_file_is_written_through_a_dotfile_and_removed_when_the_slot_goes(tmp_path):
    d = tmp_path / "ci-quiet.d"
    d.mkdir()
    (d / "other").write_text("2026-12-08T03:10Z 2026-12-08T03:40Z someone else\n")
    seen = []
    real_replace = os.replace

    def replace(src, dst):
        seen.append((os.path.basename(src), os.path.basename(dst)))
        real_replace(src, dst)

    os.replace = replace
    try:
        with gate_announce.Announcement(str(d / "palladion"), "palladion run x", say=pytest.fail):
            assert FORMAT.match((d / "palladion").read_text())
    finally:
        os.replace = real_replace
    assert seen == [(".palladion.tmp", "palladion")]
    assert sorted(p.name for p in d.iterdir()) == ["other"]  # nothing of ours left, nothing else touched


def test_an_error_inside_removes_the_file_too(tmp_path):
    path = tmp_path / "palladion"
    with pytest.raises(RuntimeError):
        with gate_announce.Announcement(str(path), "palladion run x", say=pytest.fail):
            assert path.exists()
            raise RuntimeError
    assert not path.exists()


def test_a_drop_in_directory_that_is_missing_is_said_once_and_nothing_is_made(tmp_path, monkeypatch):
    monkeypatch.setenv("HOME", str(tmp_path))
    said = []
    clock = Clock(at("2026-12-08T03:10"), at("2026-12-08T04:10"))
    a = gate_announce.Announcement("~/gone/palladion", "palladion run x", say=said.append, now=clock.now)
    a.write()
    a.keep(clock.wait)
    assert said == ["could not announce this run in ~/gone/palladion: No such file or directory; "
                    "the machine's other CI will not yield to it"]  # the path as configured, never expanded
    assert list(tmp_path.iterdir()) == []


def test_the_refresh_stops_at_the_nodes_deadline_even_if_the_node_hangs(tmp_path):
    path = tmp_path / "palladion"
    start = at("2026-12-08T03:10:30")
    clock = Clock(start, start + timedelta(days=30))  # a node that never ends
    deadline = start + timedelta(minutes=65)
    a = gate_announce.Announcement(str(path), "palladion run x", say=pytest.fail, now=clock.now, deadline=deadline)
    a.write()
    a.keep(clock.wait)  # returns: nothing refreshes after the deadline
    _, until, _ = stamps(path.read_text())
    assert clock.now() < deadline + timedelta(minutes=10)
    assert deadline <= until <= deadline + gate_announce.WINDOW


# ------------------------------------------------------------------ through the gate

def hosts_with(path, slots=1):
    from test_gate import HOSTS
    return HOSTS.replace('description = "first"', f'description = "first"\nslots = {slots}\nannounce_file = "{path}"')


def test_the_line_stays_from_a_runs_first_node_on_the_machine_to_its_last(checkout, tmp_path):
    from test_gate import run
    path = tmp_path / "d" / "palladion"
    path.parent.mkdir()
    write(checkout, "ci/hosts.toml", hosts_with(path))
    # x, then z on another host of the same machine (b announces nothing), then y: the
    # line x's node wrote is still there while z runs, and gone once y, the last, is done.
    write(checkout, "ci/jobs.d/k0.toml", f"""
        [[job]]
        name = "x"
        hosts = ["a"]
        run = 'cp "{path}" "$PALLADION_ARTIFACTS/seen"'
        [[job]]
        name = "z"
        hosts = ["b"]
        consumes = [{{ job = "x", hosts = ["a"] }}]
        run = 'cp "{path}" "$PALLADION_ARTIFACTS/seen"'
        [[job]]
        name = "y"
        hosts = ["a"]
        consumes = [{{ job = "z", hosts = ["b"] }}]
        run = 'cp "{path}" "$PALLADION_ARTIFACTS/seen"; exit 4'
    """)
    r, status, rd = run(checkout, tmp_path, "y")
    assert status == {("x", "a"): "pass", ("z", "b"): "pass", ("y", "a"): "fail"}, r.stdout + r.stderr
    run_id = (rd / "run-id").read_text().strip()
    seen = {h + j: stamps((rd / h / j / "artifacts/seen").read_text()) for h, j in (("a", "x"), ("b", "z"), ("a", "y"))}
    assert {reason for _, _, reason in seen.values()} == {f"palladion run {run_id}"}
    assert seen["bz"] == seen["ax"]  # x's line, left in place between the nodes
    assert not path.exists() and list(path.parent.iterdir()) == []
    assert f"gate: a: removed {path}" in r.stdout


def test_a_node_that_times_out_stops_its_refresh_and_the_run_removes_the_line(checkout, tmp_path):
    from test_gate import run
    path = tmp_path / "d" / "palladion"
    path.parent.mkdir()
    write(checkout, "ci/hosts.toml", hosts_with(path))
    write(checkout, "ci/jobs.d/k0.toml", '[[job]]\nname = "x"\nhosts = ["a"]\ntimeout = 0.02\nrun = "sleep 60"\n')
    r, status, rd = run(checkout, tmp_path, "x")
    assert status == {("x", "a"): "fail"} and "timed out" in r.stdout, r.stdout + r.stderr
    assert not path.exists()


def test_a_failed_job_keeps_the_line_and_only_the_gate_dying_removes_it(tmp_path, monkeypatch):
    import gate
    monkeypatch.setenv("PALLADION_GATE_SLOTS_DIR", str(tmp_path / "slots"))
    path = tmp_path / "palladion"
    spec = {"announce_file": str(path), "slots": 1}
    with gate.holding_slot(spec, [], "r1", pytest.fail):
        status = "fail"  # the node's job failed: the run goes on
    assert status == "fail" and stamps(path.read_text())[2] == "palladion run r1"
    for death in (RuntimeError("the gate's own error"), SystemExit(128 + signal.SIGTERM), KeyboardInterrupt()):
        with pytest.raises(type(death)):
            with gate.holding_slot(spec, [], "r1", pytest.fail):
                raise death
        assert not path.exists()
        path.write_text("x")


def test_a_run_that_cannot_write_leaves_another_runs_line(tmp_path):
    path = tmp_path / "palladion"
    theirs = "2026-12-08T03:10Z 2026-12-08T03:35Z palladion run other\n"
    path.write_text(theirs)
    (tmp_path / ".palladion.tmp").mkdir()  # so this run's write fails
    said = []
    with pytest.raises(RuntimeError):
        with gate_announce.Announcement(str(path), "palladion run mine", say=said.append):
            raise RuntimeError
    assert path.read_text() == theirs and said


def test_a_run_that_cannot_write_still_withdraws_its_own_earlier_line(tmp_path):
    path = tmp_path / "palladion"
    path.write_text("2026-12-08T03:10Z 2026-12-08T03:35Z palladion run mine\n")  # its previous node's
    (tmp_path / ".palladion.tmp").mkdir()
    with pytest.raises(RuntimeError):
        with gate_announce.Announcement(str(path), "palladion run mine", say=lambda s: None):
            raise RuntimeError
    assert not path.exists()


def test_a_stop_before_the_refresh_thread_started_still_withdraws(tmp_path):
    path = tmp_path / "palladion"
    a = gate_announce.Announcement(str(path), "palladion run mine", say=pytest.fail)
    a.write()
    a.thread = gate_announce.threading.Thread(target=lambda: None)  # assigned, never started
    a.remove()
    assert not path.exists()


def test_release_leaves_a_line_that_is_not_the_runs_or_a_slot_that_is_held(tmp_path, monkeypatch):
    import gate
    monkeypatch.setenv("PALLADION_GATE_SLOTS_DIR", str(tmp_path / "slots"))
    path = tmp_path / "palladion"
    spec = {"announce_file": str(path), "slots": 1}
    path.write_text("2026-12-08T03:10Z 2026-12-08T03:35Z palladion run other\n")
    assert "no longer carries" in gate.release_here(spec, "mine") and path.exists()
    path.write_text("2026-12-08T03:10Z 2026-12-08T03:35Z palladion run mine\n")
    held = gate.slot_queue(spec).try_slot()
    try:
        assert "held by another run" in gate.release_here(spec, "mine") and path.exists()
    finally:
        held.close()
    assert gate.release_here(spec, "mine") == f"removed {path}" and not path.exists()


def test_announce_file_needs_one_slot(checkout):
    from test_gate import gate
    write(checkout, "ci/hosts.toml", hosts_with("~/.local/state/ci-quiet.d/palladion", slots=2))
    assert "announce_file needs slots = 1" in gate(checkout, "list").stderr
    write(checkout, "ci/hosts.toml", hosts_with("~/.local/state/ci-quiet.d/palladion").replace(
        'announce_file = "~/.local/state/ci-quiet.d/palladion"', "announce_file = 3"))
    assert "announce_file is a path on that machine" in gate(checkout, "list").stderr
    for bad in ("3", "{ after_min = 60, max_min = 20 }", '{ after_min = 0, max_min = 20, jobs = "x" }'):
        write(checkout, "ci/hosts.toml", hosts_with("x").replace('announce_file = "x"', f'announce_file = "x"\nci_turn = {bad}'))
        assert "ci_turn is {" in gate(checkout, "list").stderr
    write(checkout, "ci/hosts.toml", hosts_with("x").replace('announce_file = "x"', 'quiet_file = "x"'))
    assert "quiet_file" in gate(checkout, "list").stderr  # the gate reads no quiet file any more


def test_the_remote_half_removes_the_file_and_stops_its_job_when_it_is_stopped(checkout, tmp_path):
    path = tmp_path / "d" / "palladion"
    path.parent.mkdir()
    pidfile = tmp_path / "job.pid"
    write(checkout, "ci/hosts.toml", hosts_with(path))
    write(checkout, "ci/jobs.d/k0.toml", f'[[job]]\nname = "x"\nhosts = ["a"]\nrun = "echo $$ > {pidfile}; exec sleep 60"\n')
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE")}
    env.update(HOME=str(tmp_path / "home"), PALLADION_GATE_SLOTS_DIR=str(checkout / ".slots"))
    # at once (the slot just taken, the job starting) and once the job runs
    for sig, wait_for in ((signal.SIGTERM, path), (signal.SIGHUP, path), (signal.SIGTERM, pidfile),
                          (signal.SIGHUP, pidfile)):
        pidfile.unlink(missing_ok=True)
        p = subprocess.Popen([str(checkout / "tools/gate"), "exec", "x", "--host", "a", "--run-id", f"r{sig}"],
                             cwd=checkout, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        deadline = time.time() + 60
        while not (wait_for.exists() and wait_for.stat().st_size):
            assert p.poll() is None and time.time() < deadline, p.stdout.read()
            time.sleep(0.01)
        p.send_signal(sig)
        assert p.wait(30) != 0
        assert not path.exists() and list(path.parent.iterdir()) == []
        if pidfile.exists() and pidfile.read_text().strip():
            pid = int(pidfile.read_text())
            for _ in range(100):  # the job's process group is killed and reaped
                try:
                    os.kill(pid, 0)
                except ProcessLookupError:
                    break
                time.sleep(0.05)
            else:
                raise AssertionError(f"job {pid} still runs")


# ------------------------------------------------------------------ timed nodes: settle and foreign jobs

class SlotClock:
    """Time for holding_slot: sleeping advances it; the foreign job ends at `foreign_until`."""

    def __init__(self, t, foreign_until=None):
        self.t, self.foreign_until, self.slept = t, foreign_until, []

    def now(self):
        return self.t

    def sleep(self, s):
        self.slept.append(s)
        self.t += timedelta(seconds=s)

    def foreign(self, pattern):
        return [4242] if self.foreign_until and self.t < self.foreign_until else []


def timed_entry(timed=True, timeout=10):
    import gate
    return gate.Entry(name="m", run="true", hosts=["a"], needs=[], consumes=[], groups=[], timeout=timeout,
                      source="t", timed=timed)


@pytest.fixture
def slot_env(tmp_path, monkeypatch):
    import gate
    monkeypatch.setenv("PALLADION_GATE_SLOTS_DIR", str(tmp_path / "slots"))
    monkeypatch.setattr(gate, "RUNS_ROOT", tmp_path / "runs")
    return gate, tmp_path / "ci-quiet.d" / "palladion"


def test_a_timed_node_waits_for_the_line_to_settle_and_other_nodes_do_not(slot_env):
    gate, path = slot_env
    path.parent.mkdir()
    spec = {"announce_file": str(path), "slots": 1}
    clock = SlotClock(at("2026-12-08T03:10:00"))
    said = []
    with gate.holding_slot(spec, [timed_entry(timed=False)], "r1", said.append, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign) as held:
        assert held == {} and clock.slept == []
    clock.t += timedelta(seconds=30)  # the run's next node, a timed one, 30 s after the line went up
    with gate.holding_slot(spec, [timed_entry()], "r1", said.append, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign) as held:
        assert held == {} and clock.slept == [60.0]
    assert any("waiting 60 s for the line to settle" in s for s in said)
    clock.t += timedelta(minutes=5)  # long settled: no wait
    clock.slept.clear()
    with gate.holding_slot(spec, [timed_entry()], "r1", pytest.fail, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign):
        assert clock.slept == []


def test_a_timed_node_waits_out_a_foreign_job_with_the_line_kept_true(slot_env):
    gate, path = slot_env
    path.parent.mkdir()
    spec = {"announce_file": str(path), "slots": 1, "foreign_job": "Runner.Worker", "foreign_wait_min": 45}
    start = at("2026-12-08T03:10:00")
    clock = SlotClock(start, foreign_until=start + timedelta(minutes=17))
    said = []
    with gate.holding_slot(spec, [timed_entry(timeout=10)], "r1", said.append, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign) as held:
        # the settle (90 s) first, then the foreign job's remaining time, polled every 15 s
        assert "refused" not in held and 17 * 60 - 90 <= held["foreign_wait_s"] < 17 * 60 - 90 + 15
        _, until, reason = stamps(path.read_text())
        assert reason == "palladion run r1"
    assert any("a foreign job runs here (Runner.Worker)" in s for s in said)
    assert any("the foreign job ended after" in s for s in said)
    assert all(s <= 90 for s in clock.slept)  # polled, never one long sleep


def test_past_the_ceiling_a_timed_node_runs_nothing_and_keeps_the_line(slot_env):
    gate, path = slot_env
    path.parent.mkdir()
    spec = {"announce_file": str(path), "slots": 1, "foreign_job": "Runner.Worker", "foreign_wait_min": 2}
    start = at("2026-12-08T03:10:00")
    clock = SlotClock(start, foreign_until=start + timedelta(hours=3))
    with gate.holding_slot(spec, [timed_entry()], "r1", lambda s: None, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign) as held:
        assert held["refused"] == "a foreign job (Runner.Worker) held this machine for 2 min; no measurement was taken"
        assert 120 <= held["foreign_wait_s"] < 120 + 15
    assert stamps(path.read_text())[2] == "palladion run r1"  # the run's later nodes still hold the machine


def test_a_host_without_a_foreign_job_pattern_waits_for_none(slot_env):
    gate, path = slot_env
    spec = {"announce_file": str(path), "slots": 1}
    path.parent.mkdir()
    start = at("2026-12-08T03:10:00")
    clock = SlotClock(start, foreign_until=start + timedelta(hours=3))
    with gate.holding_slot(spec, [timed_entry()], "r1", lambda s: None, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign) as held:
        assert held == {} and clock.slept == [90.0]


def test_the_waiting_line_is_refreshed_past_the_nodes_own_timeout(tmp_path):
    """The refresher's deadline covers the ceiling while the node waits (a 10-minute job
    behind a 40-minute foreign job keeps its line), and is tightened when the wait ends."""
    path = tmp_path / "palladion"
    start = at("2026-12-08T03:10:30")
    clock = Clock(start, start + timedelta(minutes=40))
    a = gate_announce.Announcement(str(path), "palladion run x", say=pytest.fail, now=clock.now,
                                   deadline=start + timedelta(minutes=15 + 45))
    a.write()
    a.keep(clock.wait)
    _, until, _ = stamps(path.read_text())
    assert until > start + timedelta(minutes=40)


def test_the_foreign_job_probe_reads_processes_and_signals_none(tmp_path, monkeypatch):
    import gate
    p = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(30)", "Runner.Worker-standin"],
                         start_new_session=True)
    time.sleep(0.3)
    try:
        assert p.pid in gate.foreign_jobs("Runner.Worker-standin")
        assert gate.foreign_jobs("no-such-process-pattern-k0f") == []
        assert p.poll() is None
    finally:
        p.kill()
        p.wait()


def test_hold_runs_a_command_under_the_slot_and_the_line_and_removes_it(checkout, tmp_path):
    path = tmp_path / "d" / "palladion"
    path.parent.mkdir()
    write(checkout, "ci/hosts.toml", hosts_with(path))
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE")}
    env.update(HOME=str(tmp_path / "home"), PALLADION_GATE_SLOTS_DIR=str(checkout / ".slots"))
    r = subprocess.run([str(checkout / "tools/gate"), "hold", "--here", "a", "--", f'cp "{path}" "{tmp_path}/seen"'],
                       cwd=checkout, env=env, capture_output=True, text=True, timeout=60)
    assert r.returncode == 0, r.stdout + r.stderr
    _, _, reason = stamps((tmp_path / "seen").read_text())
    assert reason.startswith("palladion run ") and "-hold-" in reason
    assert not path.exists()
    r = subprocess.run([str(checkout / "tools/gate"), "hold", "--here", "a", "--", "exit 3"],
                       cwd=checkout, env=env, capture_output=True, text=True, timeout=60)
    assert r.returncode == 1 and not path.exists()


def test_a_timed_node_measures_nothing_when_its_line_could_not_be_written(slot_env, tmp_path):
    gate, _ = slot_env
    spec = {"announce_file": str(tmp_path / "gone" / "palladion"), "slots": 1}
    clock = SlotClock(at("2026-12-08T03:10:00"))
    with gate.holding_slot(spec, [timed_entry()], "r1", lambda s: None, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign) as held:
        assert held["refused"].startswith("the run's line could not be written") and clock.slept == []
    with gate.holding_slot(spec, [timed_entry(timed=False)], "r1", lambda s: None, now=clock.now,
                           sleep=clock.sleep, foreign=clock.foreign) as held:
        assert held == {}  # an untimed node runs, as before


def test_a_line_that_lapsed_settles_again(slot_env):
    gate, path = slot_env
    path.parent.mkdir()
    spec = {"announce_file": str(path), "slots": 1}
    clock = SlotClock(at("2026-12-08T03:10:00"))
    with gate.holding_slot(spec, [timed_entry(timed=False)], "r1", lambda s: None, now=clock.now,
                           sleep=clock.sleep, foreign=clock.foreign):
        pass
    clock.t += timedelta(minutes=40)  # the run's line expired before its next node
    with gate.holding_slot(spec, [timed_entry()], "r1", lambda s: None, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign):
        assert clock.slept == [90.0]


def test_the_ceiling_is_kept_even_when_the_foreign_job_ends_just_after_it(slot_env):
    gate, path = slot_env
    path.parent.mkdir()
    spec = {"announce_file": str(path), "slots": 1, "foreign_job": "Runner.Worker", "foreign_wait_min": 1}
    start = at("2026-12-08T03:10:00")
    clock = SlotClock(start, foreign_until=start + timedelta(seconds=90 + 61))  # ends 1 s past the ceiling
    with gate.holding_slot(spec, [timed_entry()], "r1", lambda s: None, now=clock.now, sleep=clock.sleep,
                           foreign=clock.foreign) as held:
        assert held.get("refused") and held["foreign_wait_s"] == 60


def test_a_process_probe_that_fails_refuses_the_timed_node(slot_env):
    gate, path = slot_env
    path.parent.mkdir()
    spec = {"announce_file": str(path), "slots": 1, "foreign_job": "("}
    clock = SlotClock(at("2026-12-08T03:10:00"))

    def broken(pattern):
        raise OSError("pgrep -f '(' failed (exit 2)")

    with gate.holding_slot(spec, [timed_entry()], "r1", lambda s: None, now=clock.now, sleep=clock.sleep,
                           foreign=broken) as held:
        assert held["refused"].startswith("could not read the process list")
    with pytest.raises(OSError):
        gate.foreign_jobs("(")  # a real bad pattern: pgrep exits 2, which is not "idle"


def test_hold_takes_its_options_before_the_command(checkout, tmp_path):
    path = tmp_path / "d" / "palladion"
    path.parent.mkdir()
    write(checkout, "ci/hosts.toml", hosts_with(path))
    env = {k: v for k, v in os.environ.items() if not k.startswith("PALLADION_GATE")}
    env.update(HOME=str(tmp_path / "home"), PALLADION_GATE_SLOTS_DIR=str(checkout / ".slots"))
    r = subprocess.run([str(checkout / "tools/gate"), "hold", "--here", "a", "--timeout", "0.02", "--",
                        "sleep 30; echo", "--timed"], cwd=checkout, env=env, capture_output=True, text=True, timeout=60)
    assert r.returncode == 1 and "timed out after 0.02 min" in r.stdout, r.stdout + r.stderr
    assert not path.exists()


def test_idle_seen_only_after_the_deadline_still_refuses(slot_env):
    gate, path = slot_env
    path.parent.mkdir()
    spec = {"announce_file": str(path), "slots": 1, "foreign_job": "Runner.Worker", "foreign_wait_min": 1}
    start = at("2026-12-08T03:10:00")
    clock = SlotClock(start, foreign_until=start + timedelta(seconds=90 + 59))

    def slow_probe(pattern):  # each look takes 5 s, so the last one returns past the deadline
        busy = clock.foreign(pattern)
        clock.t += timedelta(seconds=5)
        return busy

    with gate.holding_slot(spec, [timed_entry()], "r1", lambda s: None, now=clock.now, sleep=clock.sleep,
                           foreign=slow_probe) as held:
        assert held.get("refused")


def test_a_drop_in_path_that_cannot_be_read_does_not_stop_an_untimed_node(slot_env, tmp_path):
    gate, _ = slot_env
    d = tmp_path / "is-a-directory"
    d.mkdir()
    clock = SlotClock(at("2026-12-08T03:10:00"))
    with gate.holding_slot({"announce_file": str(d), "slots": 1}, [timed_entry(timed=False)], "r1", lambda s: None,
                           now=clock.now, sleep=clock.sleep, foreign=clock.foreign) as held:
        assert held == {}
