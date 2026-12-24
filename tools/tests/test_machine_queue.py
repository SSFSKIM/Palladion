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
        assert self.t < 1_800_000_000 + 86400, "the queue waits for ever"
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


def test_short_jobs_take_the_next_gap_until_they_have_used_it_up(tmp_path, clock):
    q = queue(tmp_path, clock)
    short = lambda run, **kw: mq.Who(run, "j", mq.SHORT_MIN, arrived=clock.now(), **kw)  # noqa: E731
    with q.ticket(who(clock, "long")) as long:
        clock.sleep(5)
        with q.ticket(who(clock, "land", landing=True)) as land, q.ticket(short("s"), q.goes_first(short("s"))) as s:
            assert q.waiting(s) == [land, s, long]
        assert not q.goes_first(short("s", timed=True)) and not q.goes_first(short("s", landing=True))
        assert not q.goes_first(who(clock, "s", limit=mq.SHORT_MIN + 1))
        for used in range(0, mq.SHORT_RUN_S, 100):
            assert q.goes_first(short("next")) and q.short_used() == used
            s = q.take(short("one"), quiet)
            clock.sleep(mq.SHORT_GAP_S + 30)  # it waits for the other CI: not its own time, and the same gap
            s.begin()
            clock.sleep(100)
            s.close()
            clock.sleep(5)
        assert not q.goes_first(short("two"))
        (q.q / "short").write_text(json.dumps({"end": clock.now()}))  # an older checkout's: one was the whole gap
        assert not q.goes_first(short("two"))
    # the next one has only its place by arrival until a while after the last, and then moves up
    order = []
    held = q.try_slot(who(clock, "busy"))
    with q.ticket(who(clock, "long")) as long:
        clock.sleep(1)
        clock.at(10, lambda: order.append([n == long for n in q.waiting()]))
        clock.at(mq.SHORT_GAP_S + 5, lambda: (order.append([n == long for n in q.waiting()]), held.close()))
        os.utime(q.q / long, (clock.now() + 60,) * 2)
        q.take(short("two"), quiet).close()
    assert order == [[True, False], [False, True]]


def test_a_dead_waiter_blocks_nobody(tmp_path):
    q = mq.Queue(tmp_path / "slots")
    p = subprocess.Popen([sys.executable, "-c", "import sys; sys.path.insert(0, sys.argv[1]); from pathlib import Path\n"
                          "import machine_queue as mq, time\nq = mq.Queue(Path(sys.argv[2]))\n"
                          "with q.ticket(mq.Who('gone', 'j', 1, True, 0)):\n    print('in', flush=True); time.sleep(60)\n",
                          str(REPO / "tools/lib"), str(tmp_path / "slots")], stdout=subprocess.PIPE, text=True)
    assert p.stdout.readline() == "in\n" and len(q.waiting()) == 1
    p.kill()
    p.wait()
    assert q.waiting() == [] and list(q.q.glob("0-*")) == []
    q.take(mq.Who("next", "j", 1), quiet).close()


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
    other = who(clock, "land2", landing=True)  # another landing does not cut in either, even one that waited first
    clock.sleep(1)
    with q.ticket(other) as waits, q.ticket(who(clock, "land", landing=True)) as own:
        assert q.waiting() == [own, waits] and "landing land is between" in q.blocked(other)
    t = clock.now()
    q.run_over("someone-else")
    assert (q.q / "landing").exists()
    q.run_over("land")
    q.take(who(clock, "other"), quiet).close()
    assert clock.now() == t


def test_what_a_wait_saw_is_checked_again_once_the_slot_is_held(tmp_path, clock):
    """A landing that lets go just as a waiter looks still keeps the machine, and a slot refused for a
    host hold goes back as if never taken."""
    q = queue(tmp_path, clock, announce_file=str(tmp_path / "d/palladion"))
    real, keep = q.try_slot, [True]

    def slips(w=None):
        s = real(w)
        if keep and keep.pop():
            mq.write_json(q.q / "landing", {"run": "land", "until": clock.now() + mq.KEEP_S})
        return s
    q.try_slot = slips
    t = clock.now()
    q.take(who(clock), quiet).close()
    assert clock.now() - t >= mq.KEEP_S
    assert q.take(who(clock, "land", landing=True), quiet, held=lambda: True) is None
    assert q.running() == [] and not q.kept() and real() is not None


def test_a_suspended_waiter_is_passed_over_and_keeps_its_place(tmp_path):
    q = mq.Queue(tmp_path / "slots")
    with q.ticket(mq.Who("asleep", "j", 1)) as stuck:
        os.utime(q.q / stuck, (time.time() - mq.STALL_S - 5,) * 2)
        assert q.waiting() == [] and q.waiting(all=True) == [stuck]
        q.take(mq.Who("next", "j", 1), quiet).close()
        os.utime(q.q / stuck)
        assert q.waiting() == [stuck]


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
    q, line = turned(tmp_path, clock, lambda _: [] if free_at and (clock.now() >= free_at[0] or 200 < free_at[0]
                                                                   - clock.now() < 210) else [1])
    t = clock.now()
    free_at.append(t + 11 * 60)
    said = []
    s = q.take(who(clock), said.append)
    # ten seconds between two of its jobs did not end the turn; the end of the last one did, a little later
    assert 11 * 60 + mq.TURN_GAP_S - 5 <= clock.now() - t < 11 * 60 + mq.TURN_GAP_S + 5 and not line.exists() and "a turn for the other" in said[0], said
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


def test_a_gap_under_our_own_line_is_no_break_and_a_line_that_comes_up_during_the_turn_counts(tmp_path, clock):
    q, line = turned(tmp_path, clock, lambda _: [1])
    clock.sleep(mq.BREAK_S)
    t = clock.now()
    line.write_text(f"{stamp(t - 600)} {stamp(t + 900)} palladion run x\n")  # up all the while
    (line.parent / "maws").write_text(f"{stamp(t + 600)} {stamp(t + 3600)} measured run\n")
    q.take(who(clock), quiet).close()
    assert clock.now() >= t + 3600 - 60 and not line.exists()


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


def test_short_jobs_that_overlap_on_two_slots_use_the_gap_up_together(tmp_path, clock):
    q, first = queue(tmp_path, clock, slots=2), []
    short = lambda: mq.Who("s", "j", mq.SHORT_MIN, arrived=clock.now())  # noqa: E731
    held = [q.try_slot(short())]
    held[0].begin()
    for _ in range(20):
        clock.sleep(50)
        first.append(q.goes_first(short()))
        held.append(q.try_slot(short()))
        held[-1].begin()
        clock.sleep(50)
        held.pop(0).close()
    # the first runs for 100 s and each later one for 150: 0, 100, 250, 400, 550, then 700 s used
    assert first == [True] * 5 + [False] * 15, first


def test_short_jobs_stand_in_order_of_arrival(tmp_path, clock):
    q, at = queue(tmp_path, clock), lambda s: mq.Who("s", "j", 1, arrived=clock.now() + s)
    up = mq.Who("up", "j", 1, arrived=clock.now() + 20, ahead_h=3)
    with q.ticket(at(9), True) as c, q.ticket(at(-9000), True) as a, q.ticket(at(0), True) as b, \
            q.ticket(at(-86400)) as long, q.ticket(up, True) as moved:
        assert q.waiting() == [moved, a, b, c, long]


def test_a_job_moved_up_goes_before_earlier_ones_but_after_landings_and_short_jobs(tmp_path, clock):
    q = queue(tmp_path, clock)
    up = mq.Who("up", "j", 30, arrived=clock.now() + 60, ahead_h=2)
    old = mq.Who("old", "j", 30, arrived=clock.now() - 3 * 3600)
    with q.ticket(who(clock, "early")) as early, q.ticket(old) as older, q.ticket(up) as moved, \
            q.ticket(who(clock, "s"), True) as short, q.ticket(who(clock, "land", landing=True)) as land:
        assert q.waiting() == [land, short, older, moved, early]
        assert q.show().count("moved up") == 1 and "of up (limit 30 min, moved up)" in q.show()


SHARE = {"cores": 10, "gb": 12, "gpu": 1}


def job(clock, run, cores=0.0, gb=1.0, gpu=0, limit=30.0, **kw) -> mq.Who:
    """A waiter that states its use, or with no `cores` one that wants the whole machine."""
    uses = {"cores": cores, "gb": gb, "gpu": gpu} if cores else None
    return mq.Who(run, "j", limit, arrived=clock.now(), uses=uses, **kw)


def begun(q, w) -> mq.Slot | None:
    """What `w` gets if it looks now, started."""
    with q.ticket(w, q.goes_first(w)) as own:
        s, _ = q.admit(w, own, q.waiting(own))
    if s is not None:
        s.begin()
    return s


def test_jobs_that_state_their_use_run_side_by_side_within_the_budget(tmp_path, clock):
    q = queue(tmp_path, clock, share=SHARE)
    a, b = begun(q, job(clock, "a", 4, 4, gpu=1)), begun(q, job(clock, "b", 4, 4))
    assert a and b and [r["run"] for r in q.running()] and len(q.running()) == 2
    assert not begun(q, job(clock, "cores", 3, 1)) and not begun(q, job(clock, "memory", 1, 5))
    assert not begun(q, job(clock, "gpu", 1, 1, gpu=1)) and not begun(q, job(clock, "whole"))
    assert not begun(q, job(clock, "timed", 1, 1, timed=True)), "a timed job has the machine to itself"
    c = begun(q, job(clock, "c", 2, 4))
    assert c and not begun(q, job(clock, "d", 1, 1))
    for s in (a, b, c):
        s.close()
    whole = begun(q, job(clock, "whole"))
    assert whole and not begun(q, job(clock, "d", 1, 1)) and len(q.running()) == 1
    whole.close()
    assert q.running() == [] and not list(q.q.glob("share-*"))


def test_a_later_job_passes_a_waiting_one_only_if_that_one_finds_room_no_later(tmp_path, clock):
    q = queue(tmp_path, clock, share=SHARE)
    long = begun(q, job(clock, "long", 4, 4, limit=60))
    clock.sleep(600)
    with q.ticket(job(clock, "whole")):
        clock.sleep(1)
        assert not begun(q, job(clock, "too long", 2, 2, limit=51))
        fill = begun(q, job(clock, "fits", 2, 2, limit=49))
        assert fill
        fill.close()
    with q.ticket(job(clock, "big", 8, 4)):  # it needs what `long` has, and leaves 2 cores
        clock.sleep(1)
        beside = begun(q, job(clock, "beside", 2, 2, limit=600))
        assert beside and not begun(q, job(clock, "in its way", 1, 1, limit=600))
        beside.close()
    with q.ticket(job(clock, "first", 5, 5)):  # it could start now, and has not looked yet
        clock.sleep(1)
        assert not begun(q, job(clock, "takes its room", 2, 2, limit=600)) and begun(q, job(clock, "other", 1, 1))
    long.close()


def test_a_checkout_that_knows_no_sharing_never_runs_beside_a_sharer_and_keeps_its_place(tmp_path, clock):
    new, old = queue(tmp_path, clock, share=SHARE), queue(tmp_path, clock)
    s = begun(new, job(clock, "s", 1, 1, limit=30))
    assert old.try_slot(who(clock, "old")) is None
    with old.ticket(who(clock, "old")):  # its ticket says nothing of its use
        clock.sleep(1)
        assert not begun(new, job(clock, "long", 1, 1, limit=60))
    s.close()
    held = old.try_slot(who(clock, "old"))
    assert held and not begun(new, job(clock, "s", 1, 1))
    held.close()


def test_a_sharer_whose_process_is_gone_holds_nothing(tmp_path, clock):
    q = queue(tmp_path, clock, share=SHARE)
    child = ("import sys, os; sys.path.insert(0, sys.argv[1]); from pathlib import Path; import machine_queue as mq\n"
             f"q = mq.Queue(Path(sys.argv[2]), share={SHARE})\n"
             "s = q.join(mq.Who('r', 'j', 1, uses={'cores': 10, 'gb': 1}))\nprint('in', flush=True); sys.stdin.read()\n")
    p = subprocess.Popen([sys.executable, "-c", child, str(REPO / "tools/lib"), str(tmp_path / "slots")],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    assert p.stdout.readline() == "in\n" and not begun(q, job(clock, "next", 1, 1))
    p.kill()
    p.wait()
    assert begun(q, job(clock, "whole"))


def test_what_a_killed_process_leaves_behind_blocks_nobody(tmp_path, clock):
    (tmp_path / "d").mkdir()
    q = queue(tmp_path, clock, share=SHARE, announce_file=str(tmp_path / "d/palladion"))
    (q.q / "running-0").write_text(json.dumps({**who(clock, "killed").said(), "pid": 1}))  # its pid is in use again
    line = tmp_path / "d/palladion.4242"
    line.write_text(f"{stamp(clock.now() - 60)} {stamp(clock.now() + 1200)} killed\n")
    (q.q / "share-4242-ab").write_text(json.dumps(job(clock, "killed", 10, 1).said()))
    assert mq.lines_in_force(str(tmp_path / "d/other"), clock.now()), "an older checkout would obey it"
    s = begun(q, job(clock, "next", 10, 1))
    assert s and [r["run"] for r in q.running()] == ["next"] and not line.exists()
    s.close()


def test_a_job_that_would_run_past_the_other_cis_turn_does_not_pass_a_waiting_one(tmp_path, clock):
    q = queue(tmp_path, clock, share=SHARE, turn={"after_min": 30, "max_min": 30, "jobs": "x"}, jobs=lambda _: [])
    long = begun(q, job(clock, "long", 4, 4, limit=60))
    clock.sleep(60)
    with q.ticket(job(clock, "first", 8, 4)):  # 2 cores are free beside it, but at its turn it needs all
        clock.sleep(1)
        assert not begun(q, job(clock, "past the end", 2, 2, limit=600))
        assert begun(q, job(clock, "within", 2, 2, limit=50))
    long.close()


def test_short_jobs_that_overlap_do_not_keep_a_whole_machine_job_out(tmp_path, clock):
    q = queue(tmp_path, clock, share=SHARE)
    t = clock.now()
    run, whole = [(begun(q, job(clock, "short", 2, 1, limit=2)), t + 100)], job(clock, "whole")
    while clock.now() - t < 3600:
        for s in [s for s, end in run if end <= clock.now()]:
            s.close()
        run = [(s, end) for s, end in run if end > clock.now()]
        with q.ticket(whole) as own:
            if (s := q.admit(whole, own, q.waiting(own))[0]):
                break
            if len(run) < 3 and (x := begun(q, job(clock, "short", 2, 1, limit=2))):
                run.append((x, clock.now() + 100))
        clock.sleep(20)
    assert s and 300 < clock.now() - t < mq.SHORT_RUN_S + 300, clock.now() - t


def test_a_turn_of_the_other_ci_needs_the_whole_machine_and_costs_its_giver_no_place(tmp_path, clock):
    seen = []
    q = queue(tmp_path, clock, share=SHARE, turn={"after_min": 30, "max_min": 30, "jobs": "x"},
              jobs=lambda _: seen.append(len(q.running())) or [])
    long = begun(q, job(clock, "long", 2, 2, limit=60))
    clock.sleep(31 * 60)
    giver = job(clock, "giver", 2, 2)
    with q.ticket(giver) as own:  # due, but the machine is not empty: it waits, and only a job of minutes passes it
        assert q.admit(giver, own, q.waiting(own)) == (None, "the machine is busy")
        clock.sleep(1)
        assert not begun(q, job(clock, "20 min", 1, 1, limit=20))
        short = begun(q, job(clock, "10 min", 1, 1, limit=10))
        assert short
        short.close()
    long.close()
    said = []
    s = q.take(giver, said.append)
    assert s.mark is not None and any("a turn for the other projects' CI" in x for x in said) and set(seen) == {1}
    assert begun(q, job(clock, "after", 1, 1)), "the turn is over"


def test_show_names_what_runs_what_waits_and_the_longest_wait(tmp_path, clock):
    q = queue(tmp_path, clock)
    assert q.show() == "running  nothing\nwaiting  nobody"
    s = q.take(who(clock, "one", limit=30), quiet)
    clock.sleep(900)  # it still waits for a CI job: none of its limit has gone
    with q.ticket(who(clock, "two")):
        assert "up to 30 min" in q.show()
        assert q.show().startswith("next ") and "has not started" in q.show() and "has not started" in q.holder()
    s.begin()
    clock.sleep(600)
    with q.ticket(who(clock, "two", limit=15)), q.ticket(who(clock, "three", landing=True, limit=5)):
        x = q.show().split("\n")
    assert x[0].startswith("running  unit of one (limit 30 min)")
    assert "landing three" in x[1] and "up to 20 min" in x[1] and " two " in x[2] and "up to 25 min" in x[2], x
    s.who = None  # as an older checkout's gate holds it, saying nothing of itself
    (q.q / "running-0").unlink()
    with q.ticket(who(clock, "two")):
        assert "older checkout" in q.show() and "up to 0 min and the running job" in q.show()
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
    r = subprocess.run(cli(tmp_path, "--limit", "1", "--landing", "--lanes", "vm", "--", "sh", "-c", show), capture_output=True,
                       text=True, timeout=60)
    assert r.returncode == 7, r
    line, running = r.stdout.split("\n", 1)
    assert line.endswith("Z lanes=vm maws: load run") and json.loads(running)["limit_min"] == 1
    assert json.loads(running)["landing"] and not (tmp_path / "slots/queue/landing").exists()
    assert not (tmp_path / "d/palladion").exists() and mq.Queue(tmp_path / "slots").try_slot() is not None


def test_two_commands_that_state_their_use_run_at_once_each_with_its_own_line(tmp_path):
    (tmp_path / "d").mkdir()
    a = cli(tmp_path, "--limit", "1", "--cores", "2", "--gb", "1")
    at = a.index("run")
    a[at:at] = ["--share", "cores=4,gb=4,gpu=1"]
    # each ends once it has seen both lines, so one after the other they would both run into their limit
    d = tmp_path / "d"
    see = f"until [ $(ls {d}/palladion.* | wc -l) -eq 2 ]; do sleep 0.1; done; sleep 2; cat {d}/palladion.$PPID"
    ps = [subprocess.Popen([*a, "--", "sh", "-c", see], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
          for _ in range(2)]
    for out, err in [p.communicate(timeout=60) for p in ps]:
        assert out.endswith("Z maws: load run\n") and "it used at most about" in err, (out, err)
    assert [p.returncode for p in ps] == [0, 0] and not list((tmp_path / "d").iterdir())
    for bad, why in [(["--gb", "1"], "states both"), (["--cores", "5", "--gb", "1"], "share 4 cores, 4 GB"),
                     (["--cores", "1", "--gb", "1", "--alone"], "--alone takes the whole machine")]:
        r = subprocess.run([*a[:-4], *bad, "--", "true"], capture_output=True, text=True, timeout=60)
        assert r.returncode == 2 and why in r.stderr, r


def test_a_measured_command_holds_both_lanes_until_it_starts(tmp_path):
    (tmp_path / "d").mkdir()
    line = tmp_path / "d/palladion"
    prog = ("import sys; sys.path.insert(0, sys.argv.pop(1)); import machine_queue as mq\n"
            f"mq.await_alone = lambda *a: (print(open({str(line)!r}).read(), end='', flush=True), '')[1]\n"
            "sys.exit(mq.main(sys.argv[1:]))\n")
    r = subprocess.run([sys.executable, "-c", prog, str(REPO / "tools/lib"), *cli(
        tmp_path, "--limit", "1", "--alone", "--lanes", "vm", "--", "cat", str(line))[2:]], capture_output=True,
        text=True, timeout=60)
    before, during = r.stdout.splitlines()
    assert before.endswith("Z maws: load run") and during.endswith("Z lanes=vm maws: load run") and not line.exists(), r


@pytest.mark.parametrize("how", ["limit", "signal", "two at once"])
def test_a_command_over_its_limit_or_stopped_leaves_nothing_behind(tmp_path, how):
    (tmp_path / "d").mkdir()
    pid = tmp_path / "pid"
    p = subprocess.Popen(cli(tmp_path, "--limit", "0.03" if how == "limit" else "5", "--", "sh", "-c",
                             f"trap '' TERM; echo $$ > {pid}; sleep 60; true"))
    end = time.time() + 30
    while not (pid.exists() and pid.read_text().strip()) and time.time() < end:
        time.sleep(0.05)
    if how == "signal":
        p.send_signal(signal.SIGTERM)
        time.sleep(1)
        p.send_signal(signal.SIGTERM)  # impatient, while the command still ignores the first
    if how == "two at once":
        p.send_signal(signal.SIGTERM)
        p.send_signal(signal.SIGHUP)
    assert p.wait(timeout=30) in ({124} if how == "limit" else {143} if how == "signal" else {143, 129})
    end = time.time() + 10  # its own parent is gone: on a loaded machine the system takes a moment to clear it away
    with pytest.raises(ProcessLookupError):
        while time.time() < end:
            os.kill(int(pid.read_text()), 0)
            time.sleep(0.05)
    assert not (tmp_path / "d/palladion").exists() and mq.Queue(tmp_path / "slots").try_slot() is not None


def test_a_process_the_command_leaves_behind_is_ended_before_the_slot_goes(tmp_path):
    (tmp_path / "d").mkdir()
    r = subprocess.run(cli(tmp_path, "--limit", "1", "--", "sh", "-c", f"sleep 60 & echo $! > {tmp_path}/pid"),
                       stderr=subprocess.PIPE, text=True, timeout=50)
    assert r.returncode == 0 and "left processes running" in r.stderr
    end = time.time() + 5  # reaped by init, not by us
    while time.time() < end:
        try:
            os.kill(int((tmp_path / "pid").read_text()), 0)
        except ProcessLookupError:
            return
        time.sleep(0.05)
    pytest.fail("it still runs")


def test_a_measured_command_waits_for_the_ci_jobs_already_running():
    class Ann:
        published = True
    left, slept = [[1], [1], []], []
    assert mq.await_alone(Ann, "x", 60, quiet, slept.append, lambda _: left.pop(0)) == ""
    assert slept == [mq.SETTLE_S, 5, 5]
    assert "still runs" in mq.await_alone(Ann, "x", -1, quiet, quiet, lambda _: [1])
    lost = [[1], []]
    ann = Ann()

    def refresh_fails(_):
        ann.published = len(lost) == 2
    assert "could not be kept" in mq.await_alone(ann, "x", 60, quiet, refresh_fails, lambda _: lost.pop(0))
    Ann.published = False
    assert "could not be written" in mq.await_alone(Ann, "x", 60, quiet, quiet, lambda _: [])
