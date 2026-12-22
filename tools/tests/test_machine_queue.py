"""tools/lib/machine_queue.py: the order in which waiters get a machine's slot, what a landing keeps,
the turn of the other projects' CI, and the same queue for a command outside the gate."""

import json
import os
import signal
import subprocess
import sys
import threading
import time
from datetime import datetime, timezone
from pathlib import Path

import pytest

from conftest import REPO

sys.path.insert(0, str(REPO / "tools/lib"))
import machine_queue as mq  # noqa: E402

PROG = str(REPO / "tools/lib/machine_queue.py")


def quiet(*_):
    pass


class Clock:
    """The queue's clock: sleeping advances it, and `at` runs something once a time has come."""

    def __init__(self, t: float = 1_800_000_000.0):
        self.t, self.due = t, []

    def now(self) -> float:
        return self.t

    def sleep(self, s: float) -> None:
        self.t += s
        for x in [x for x in self.due if x[0] <= self.t]:
            self.due.remove(x)
            x[1]()

    def at(self, after: float, what) -> None:
        self.due.append((self.t + after, what))


@pytest.fixture
def clock():
    return Clock()


def queue(tmp_path, clock, **kw) -> mq.Queue:
    return mq.Queue(tmp_path / "slots", now=clock.now, sleep=clock.sleep, **kw)


def who(clock, run="r", landing=False, limit=10.0) -> mq.Who:
    return mq.Who(run, "unit", limit, landing, clock.now())


def stamp(t: float) -> str:
    return datetime.fromtimestamp(t, timezone.utc).strftime("%Y-%m-%dT%H:%MZ")


def test_waiters_start_in_order_of_arrival_and_a_landing_before_them(tmp_path):
    """Real processes on the real lock: each notes when it starts, and none runs beside another."""
    log = tmp_path / "log"
    child = ("import sys, time; sys.path.insert(0, sys.argv[1]); from pathlib import Path; import machine_queue as mq\n"
             "mq.POLL_S = 0.02\n"
             "s = mq.Queue(Path(sys.argv[2])).take(mq.Who(sys.argv[3], 'j', 1, sys.argv[4] == '1'), lambda x: None)\n"
             "f = open(sys.argv[5], 'a', buffering=1); f.write(sys.argv[3] + ' in\\n'); time.sleep(0.1)\n"
             "f.write(sys.argv[3] + ' out\\n'); s.run_over = True; s.close()\n")
    q = mq.Queue(tmp_path / "slots")
    first = q.try_slot(mq.Who("holder", "j", 1))
    procs = []
    for n, (name, landing) in enumerate([("a", "0"), ("b", "0"), ("c", "0"), ("land", "1")], 1):
        procs.append(subprocess.Popen([sys.executable, "-c", child, str(REPO / "tools/lib"), str(tmp_path / "slots"),
                                       name, landing, str(log)]))
        end = time.time() + 20
        while len(q.waiting()) < n and time.time() < end:
            time.sleep(0.02)
    first.close()
    assert [p.wait(timeout=30) for p in procs] == [0, 0, 0, 0]
    assert log.read_text().split("\n")[:-1] == [f"{n} {x}" for n in ("land", "a", "b", "c") for x in ("in", "out")]
    assert q.waiting() == [] and q.running() == []


def test_a_dead_waiter_blocks_nobody(tmp_path, clock):
    q = queue(tmp_path, clock)
    p = subprocess.Popen([sys.executable, "-c", "import sys; sys.path.insert(0, sys.argv[1]); from pathlib import Path\n"
                          "import machine_queue as mq, time\nq = mq.Queue(Path(sys.argv[2]))\n"
                          "with q.ticket(mq.Who('gone', 'j', 1, True, 0)):\n    print('in', flush=True); time.sleep(60)\n",
                          str(REPO / "tools/lib"), str(tmp_path / "slots")], stdout=subprocess.PIPE, text=True)
    assert p.stdout.readline() == "in\n" and len(q.waiting()) == 1
    p.kill()
    p.wait()
    t = clock.now()
    q.take(who(clock), quiet).close()
    assert clock.now() == t and q.waiting() == []


def test_a_landing_keeps_the_machine_between_its_jobs_and_no_longer(tmp_path, clock):
    q = queue(tmp_path, clock, announce_file=str(tmp_path / "d/palladion"))
    q.take(who(clock, "land", landing=True), quiet).close()
    t, said = clock.now(), []
    q.take(who(clock, "other"), said.append).close()
    assert mq.KEEP_S <= clock.now() - t < mq.KEEP_S + 5 and "landing land is between two of its jobs" in said[0], said
    q.take(who(clock, "land", landing=True), quiet).close()
    t = clock.now()
    q.take(who(clock, "land", landing=True), quiet).close()  # its own next job starts at once
    assert clock.now() == t
    q.run_over("someone-else")
    assert (q.q / "landing").exists()
    q.run_over("land")
    q.take(who(clock, "other"), quiet).close()
    assert clock.now() == t


def test_only_a_landing_starts_while_another_projects_line_is_in_force(tmp_path, clock):
    lines = tmp_path / "ci-quiet.d"
    lines.mkdir()
    now = clock.now()
    (lines / "palladion").write_text(f"{stamp(now - 60)} {stamp(now + 1500)} palladion run x\n")  # ours holds no one
    (lines / ".maws.tmp").write_text(f"{stamp(now - 60)} {stamp(now + 1500)} half written\n")
    (lines / "later").write_text(f"{stamp(now + 1200)} {stamp(now + 2400)} not yet\nnot a line\n9999-99-99T00:00Z x\n")
    q = queue(tmp_path, clock, announce_file=str(lines / "palladion"))
    q.take(who(clock), quiet).close()
    assert clock.now() == now
    (lines / "maws").write_text(f"{stamp(now - 60)} {stamp(now + 600)} lanes=vm measured run\n")
    q.take(who(clock, "land", landing=True), quiet).close()
    q.run_over("land")
    assert clock.now() == now
    said = []
    q.take(who(clock), said.append).close()
    assert clock.now() >= now + 600 - 60 and "maws: " in said[0] and "measured run" in said[0], said


def turned(tmp_path, clock, jobs, landing=False):
    """A queue whose jobs have run without a break for longer than `after_min`, and its next waiter."""
    line = tmp_path / "ci-quiet.d" / "palladion"
    line.parent.mkdir(exist_ok=True)
    q = queue(tmp_path, clock, announce_file=str(line), jobs=jobs,
              turn={"after_min": 60, "max_min": 20, "jobs": "x"})
    for _ in range(4):
        s = q.take(who(clock, "busy"), quiet)
        clock.sleep(16 * 60)
        s.close()
        clock.sleep(5)
    line.write_text("the line a run left for its next job\n")
    return q, line


def test_the_other_ci_gets_a_turn_after_a_long_stretch(tmp_path, clock):
    free_at = []
    q, line = turned(tmp_path, clock, lambda _: [] if free_at and clock.now() >= free_at[0] else [1])
    t = clock.now()
    free_at.append(t + 11 * 60)
    said = []
    s = q.take(who(clock), said.append)
    assert 11 * 60 <= clock.now() - t < 11 * 60 + 5 and not line.exists() and "a turn for the other" in said[0], said
    s.close()
    t = clock.now()
    q.take(who(clock), quiet).close()  # and the count starts again
    assert clock.now() == t


@pytest.mark.parametrize("jobs, least", [([], mq.TURN_LOOK_S), ([1], 20 * 60)])
def test_the_turn_is_short_when_nothing_waits_and_never_longer_than_its_ceiling(tmp_path, clock, jobs, least):
    q, _ = turned(tmp_path, clock, lambda _: jobs)
    t = clock.now()
    q.take(who(clock), quiet).close()
    assert least <= clock.now() - t < least + 5


def test_a_break_between_our_jobs_was_the_turn(tmp_path, clock):
    q, line = turned(tmp_path, clock, lambda _: pytest.fail("no turn is owed"))
    clock.sleep(mq.BREAK_S)
    t = clock.now()
    q.take(who(clock), quiet).close()
    assert clock.now() == t and line.exists()


def test_a_landing_waits_for_no_turn_and_ends_one(tmp_path, clock):
    q, _ = turned(tmp_path, clock, lambda _: [1])
    t = clock.now()
    q.take(who(clock, "land", landing=True), quiet).close()
    q.run_over("land")
    assert clock.now() == t
    ticket, ran = q.ticket(who(clock, "land2", landing=True)), []

    def landing_runs():
        ticket.__exit__(None, None, None)
        s = q.take(who(clock, "land2", landing=True), quiet)
        ran.append(clock.now() - t)
        clock.sleep(300)
        s.close()
        q.run_over("land2")
    clock.at(100, ticket.__enter__)
    clock.at(110, landing_runs)
    q.take(who(clock), quiet).close()
    assert ran and ran[0] < 115  # the slot was free for it within a poll or two of its arrival
    assert clock.now() - t >= 110 + 300 + 20 * 60  # and the CI's whole turn came after


def test_show_names_what_runs_what_waits_and_the_longest_wait(tmp_path, clock):
    q = queue(tmp_path, clock)
    assert q.show() == "running  nothing\nwaiting  nobody"
    s = q.take(who(clock, "one", limit=30), quiet)
    clock.sleep(600)
    with q.ticket(who(clock, "two", limit=15)), q.ticket(who(clock, "three", landing=True, limit=5)):
        x = q.show().split("\n")
    assert x[0].startswith("running  unit of one (limit 30 min)")
    assert "landing three" in x[1] and "within 20 min" in x[1] and " two " in x[2] and "within 25 min" in x[2], x
    s.close()
    r = subprocess.run([sys.executable, "-I", "-", "--slots-dir", str(tmp_path / "slots"), "--announce", "", "show"],
                       stdin=open(PROG), capture_output=True, text=True)  # as `tools/gate queue` sends it
    assert r.returncode == 0 and r.stdout == "running  nothing\nwaiting  nobody\n", r


def cli(tmp_path, *args, **kw):
    return [sys.executable, PROG, "--slots-dir", str(tmp_path / "slots"), "--announce", str(tmp_path / "d/palladion"),
            "run", "--name", "maws: load run", *args]


def test_a_command_outside_the_gate_holds_the_slot_and_the_line_only_while_it_runs(tmp_path):
    (tmp_path / "d").mkdir()
    show = f"cat {tmp_path}/d/palladion {tmp_path}/slots/queue/running-0; exit 7"
    r = subprocess.run(cli(tmp_path, "--limit", "1", "--lanes", "vm", "--", "sh", "-c", show), capture_output=True,
                       text=True, timeout=60)
    assert r.returncode == 7, r
    line, running = r.stdout.split("\n", 1)
    assert line.endswith("Z lanes=vm maws: load run") and json.loads(running)["limit_min"] == 1
    assert not (tmp_path / "d/palladion").exists() and mq.Queue(tmp_path / "slots").try_slot() is not None


@pytest.mark.parametrize("how", ["limit", "signal"])
def test_a_command_over_its_limit_or_stopped_leaves_nothing_behind(tmp_path, how):
    (tmp_path / "d").mkdir()
    pid = tmp_path / "pid"
    p = subprocess.Popen(cli(tmp_path, "--limit", "0.03" if how == "limit" else "5", "--", "sh", "-c",
                             f"echo $$ > {pid}; sleep 60; true"))
    end = time.time() + 30
    while not (pid.exists() and pid.read_text().strip()) and time.time() < end:
        time.sleep(0.05)
    if how == "signal":
        p.send_signal(signal.SIGTERM)
    assert p.wait(timeout=30) == (124 if how == "limit" else 143)
    with pytest.raises(ProcessLookupError):
        os.kill(int(pid.read_text()), 0)
    assert not (tmp_path / "d/palladion").exists() and mq.Queue(tmp_path / "slots").try_slot() is not None


def test_a_measured_command_waits_for_the_ci_jobs_already_running():
    class Ann:
        published = True
    left, slept = [[1], [1], []], []
    assert mq.await_alone(Ann, "x", 60, quiet, slept.append, lambda _: left.pop(0)) == ""
    assert slept == [mq.SETTLE_S, 5, 5]
    assert "still runs" in mq.await_alone(Ann, "x", -1, quiet, quiet, lambda _: [1])
    Ann.published = False
    assert "could not be written" in mq.await_alone(Ann, "x", 60, quiet, quiet, lambda _: [])
