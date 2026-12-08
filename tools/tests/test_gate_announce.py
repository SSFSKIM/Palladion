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
    held = gate.take_slot(1)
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
