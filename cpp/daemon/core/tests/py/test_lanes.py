"""The daemon's lanes (jobs.h, Lane; job_queue.h): a job that needs no GPU never waits for one that
does, and the queue's other rules hold in each lane. The `test.*` jobs are the device's lane's,
`test.processor.*` the processor's. Helpers and the private runtime are test_daemon's.
"""

from __future__ import annotations

import os
import random
import signal
import threading
import time
from pathlib import Path

import pytest

from palladion.client import DaemonDied, DeadlineExceeded, JobFailed, Math, QueueTimeout, protocol
from palladion.client import wire_fb as w
from test_daemon import (WAIT, alive, hello_frame, in_thread, kills, raw_connect, read_message, rt,  # noqa: F401
                         wait_dead, wait_for)


class Hold:
    """A job that runs until it is released, from a client of its own."""

    def __init__(self, rt, name: str, job: str = "test.hold", wait: bool = True, **client):
        self.release, self.started = rt.dir / f"{name}.release", rt.dir / f"{name}.release.started"
        self.client = rt.client(rt.roots(name), **client)
        self.queued: list[int] = []
        self.client.progress = lambda what, ahead: self.queued.append(ahead) if what == "queued" else None
        self.thread, self.out = in_thread(self.client.call, job, str(self.release).encode(), deadline=WAIT)
        wait_for(self.started.exists if wait else lambda: self.queued, f"{name} to start" if wait else f"{name} to be queued")

    def end(self):
        self.release.touch()
        self.thread.join(WAIT)
        return self.out[0]


def session(rt):
    s = raw_connect(rt)
    s.sendall(hello_frame())
    assert isinstance(read_message(s), protocol.Welcome)
    return s


def submit(s, request: int, job: str, payload: bytes = b"") -> int:
    s.sendall(protocol.submit(request, job, {}, payload, []))
    queued = read_message(s)
    assert isinstance(queued, protocol.Queued), queued
    return queued.ahead


def test_a_job_that_needs_no_gpu_runs_beside_one_that_holds_the_device(rt):
    device = Hold(rt, "device")
    c = rt.client(rt.roots("c"))
    queued = []
    c.progress = lambda what, ahead: queued.append(ahead) if what == "queued" else None
    assert c.call("test.processor.echo", b"beside", deadline=WAIT).payload == b"beside"
    assert c.measure([Math("a^2")], deadline=WAIT)[0].ok
    assert queued == [0, 0]
    with pytest.raises(QueueTimeout, match="withdrawn before it started"):
        c.call("test.echo", b"the device's", queue_timeout=0.3)
    assert queued[2:] == [1] and not device.out
    assert device.end().payload == b""
    assert c.call("test.echo", b"the device's", deadline=WAIT).payload == b"the device's"


def test_the_device_does_not_wait_for_a_full_processor_lane(rt):
    holds = [Hold(rt, f"p{i}", "test.processor.hold", processors=2) for i in range(2)]  # both at once
    c = rt.client(rt.roots("c"))
    assert c.call("test.echo", b"x", deadline=WAIT).payload == b"x"
    third = Hold(rt, "p2", "test.processor.hold", wait=False)
    assert third.queued == [2] and not third.started.exists()
    holds[1].end()  # either of the two makes room
    wait_for(third.started.exists, "the third to take the worker that became free")
    assert not holds[0].out
    holds[0].end(), third.end()


@pytest.mark.parametrize("job", ["test.hold", "test.processor.hold"])
def test_jobs_of_a_lane_start_in_the_order_they_arrived(rt, job):
    first = Hold(rt, "first", job, processors=1)
    other = "test.processor.echo" if job == "test.hold" else "test.echo"
    c = rt.client(rt.roots("c"))
    rest = []
    for i in range(5):
        rest.append(Hold(rt, f"n{i}", job, wait=False))
        rest[-1].release.touch()
        assert rest[-1].queued == [i + 1]
        assert c.call(other, b"", deadline=WAIT).payload == b""  # the other lane's come and go between them
    first.end()
    for r in rest:
        r.thread.join(WAIT)
    times = [r.started.stat().st_mtime_ns for r in rest]
    assert times == sorted(times)


def test_shutdown_runs_after_what_is_ahead_of_it_in_every_lane_and_before_what_is_behind(rt):
    device, processor = Hold(rt, "device"), Hold(rt, "processor", "test.processor.hold")
    daemon = device.client.pid
    s = session(rt)
    assert submit(s, 1, "shutdown") == 2
    late = Hold(rt, "late", "test.processor.hold", wait=False)  # a worker of its lane is free
    late.release.touch()
    time.sleep(0.3)
    assert not late.started.exists() and alive(daemon)
    device.end()
    time.sleep(0.3)
    assert not late.started.exists() and alive(daemon), "the shutdown waits for the other lane too"
    processor.end()
    assert read_message(s) == protocol.Started(1)
    assert isinstance(read_message(s), protocol.Result)
    wait_dead(daemon)
    late.thread.join(WAIT)
    assert late.out[0].payload == b"" and late.client.pid != daemon, "what was behind it ran on the next daemon"


@pytest.mark.parametrize("how", ["withdraw", "drop"])
def test_a_shutdown_that_is_taken_back_lets_what_was_behind_it_start(rt, how):
    device = Hold(rt, "device")
    s = session(rt)
    assert submit(s, 1, "shutdown") == 1
    behind = Hold(rt, "behind", "test.processor.hold", wait=False)
    time.sleep(0.2)
    assert not behind.started.exists()
    if how == "withdraw":
        s.sendall(protocol.withdraw(1))
        result = read_message(s)
        assert isinstance(result, protocol.Result) and result.status == w.JobStatus.Withdrawn
    else:
        s.close()
    wait_for(behind.started.exists, "what was behind the shutdown to start")
    behind.end(), device.end()
    assert behind.client.pid == device.client.pid


def test_an_unread_answer_holds_its_own_worker_only(rt):
    big = bytes(32 << 20)
    c = rt.client(rt.roots("c"), processors=1)
    c.connect()
    s = session(rt)
    s.sendall(protocol.submit(1, "test.processor.echo", {}, b"", [len(big)]) + protocol.frame(protocol.RESOURCE, big))
    seen = read_message(s)
    while not isinstance(seen, protocol.Result):
        seen = read_message(s)
    # Its Started is behind the unread resource, so the one processor worker waits with it.
    s.sendall(protocol.submit(2, "test.processor.echo", {}, b"", []))
    p = rt.client(rt.roots("p"))
    queued = []
    p.progress = lambda what, ahead: queued.append(ahead) if what == "queued" else None
    while True:
        t, out = in_thread(p.call, "test.processor.echo", b"p", deadline=WAIT)
        wait_for(lambda: queued, "the processor's job to be queued")
        if queued.pop():
            break
        t.join(WAIT)  # it went ahead of request 2: queue another
    assert c.call("test.echo", b"d", deadline=WAIT).payload == b"d"
    assert t.is_alive()
    s.close()
    t.join(WAIT)
    assert out[0].payload == b"p"


def test_what_a_job_leaves_for_after_its_reply_holds_its_own_lane_only(rt):
    c = rt.client(rt.roots("c"))
    release = rt.dir / "release"
    c.call("test.hold_after", str(release).encode(), deadline=WAIT)
    wait_for(Path(f"{release}.started").exists, "what the job left for later to start")
    assert c.call("test.processor.echo", b"p", deadline=WAIT).payload == b"p"
    with pytest.raises(QueueTimeout):
        c.call("test.echo", queue_timeout=0.3)
    release.touch()
    assert c.call("test.echo", b"d", deadline=WAIT).payload == b"d"


@pytest.mark.parametrize("no_edit", [True, False])
def test_a_client_that_says_it_is_no_edit_holds_no_master_up(rt, no_edit):
    beside = Hold(rt, "beside", "test.processor.hold", no_edit=no_edit)
    since = time.monotonic()
    master, log = rt.client(rt.roots("master")), rt.dir / "chunks"
    thread, out = in_thread(master.call, "test.patient", str(log).encode(), deadline=WAIT)
    if no_edit:
        wait_for(log.exists, "the master to start")
        assert time.monotonic() - since < 4, "it waited until the job had taken too long for an edit (Turns::work)"
        time.sleep(0.3)
        assert not out, "it gave way"
        Path(f"{log}.release").touch()
    else:
        time.sleep(0.5)
        assert not log.exists()
        Path(f"{log}.release").touch()
        beside.end()
        beside.client.close()
    thread.join(WAIT)
    assert out
    beside.end()


def test_a_deadline_ends_the_daemon_and_the_job_beside_it_runs_again(rt):
    device = Hold(rt, "device")
    daemon = device.client.pid
    device.started.unlink()
    c = rt.client(rt.roots("c"))
    with pytest.raises(DeadlineExceeded):
        c.call("test.processor.hang", deadline=0.5)
    wait_dead(daemon)
    assert len(kills(c.events)) == 1 and not kills(device.client.events)
    wait_for(device.started.exists, "the device's job to run again")
    assert device.end().payload == b"" and device.client.pid != daemon


def test_a_job_that_says_it_hangs_is_answered_and_the_job_beside_it_runs_again(rt):
    device = Hold(rt, "device")
    daemon = device.client.pid
    device.started.unlink()
    c = rt.client(rt.roots("c"))
    with pytest.raises(JobFailed, match="test.processor.hung does not end"):
        c.call("test.processor.hung", deadline=WAIT)
    wait_dead(daemon)
    wait_for(device.started.exists, "the device's job to run again")
    assert device.end().payload == b"" and device.client.pid != daemon
    assert not kills(c.events + device.client.events)


def test_a_signal_ends_a_daemon_with_both_lanes_at_work(rt):
    device = Hold(rt, "device", replay=False)
    processor = Hold(rt, "processor", "test.processor.hold", replay=False)
    began = time.monotonic()
    os.kill(device.client.pid, signal.SIGTERM)
    wait_dead(device.client.pid)
    assert time.monotonic() - began < 30
    for h in (device, processor):
        h.thread.join(WAIT)
        assert isinstance(h.out[0], DaemonDied)
    assert "a job still runs; exiting without waiting for it" in rt.log.read_text()


def test_many_clients_with_jobs_of_every_lane(rt):
    """Requests of every kind from many connections at once, some withdrawn and some dropped, while a
    long job holds the device for a part of it. Each is answered with its own answer."""
    rng = random.Random(20261223)
    device = Hold(rt, "device")
    daemon = device.client.pid
    wrong, done = [], [0, 0]
    until = time.monotonic() + 8

    def client(seed: int):
        r = random.Random(seed)
        c = rt.client(rt.roots(f"s{seed % 3}"))
        n = 0
        while time.monotonic() < until or n < 20:
            n += 1
            what, word = r.random(), f"{seed}.{n}".encode()
            early = time.monotonic() < until - 6  # the device is held for longer, so a shutdown cannot run
            try:
                if what < 0.45:
                    blob = bytes(r.randrange(1, 60_000))
                    reply = c.call("test.processor.echo", word, [blob], deadline=WAIT)
                    ok = reply.payload == word and [bytes(x) for x in reply.resources] == [blob]
                elif what < 0.6:
                    ok = all(m.ok for m in c.measure([Math(f"x_{{{r.randrange(40)}}}"), Math("a+b")], deadline=WAIT))
                elif what < 0.8:
                    try:
                        ok = c.call("test.echo", word, queue_timeout=r.choice([0.02, 0.2]), deadline=WAIT).payload == word
                    except QueueTimeout:
                        ok = True
                elif what < 0.9:
                    s = session(rt)
                    submit(s, 1, r.choice(["test.echo", "test.processor.echo", "shutdown"][:2 + early]), word)
                    s.close()  # gone while queued, or while its answer is on its way
                    ok = True
                else:
                    s = session(rt)
                    submit(s, 1, "test.echo", word)
                    s.sendall(protocol.withdraw(1))
                    seen = read_message(s)
                    while not isinstance(seen, protocol.Result):
                        seen = read_message(s)
                    ok = seen.status in (w.JobStatus.Withdrawn, w.JobStatus.Ok)
                    s.close()
            except Exception as e:  # noqa: BLE001 - reported below
                ok = e
            if ok is not True:
                wrong.append((seed, n, what, ok))
                return
            done[bool(device.out)] += 1
        if c.pid != daemon:
            wrong.append((seed, "the daemon changed", c.pid))

    threads = [threading.Thread(target=client, args=(rng.randrange(1 << 30),), daemon=True) for _ in range(16)]
    for t in threads:
        t.start()
    time.sleep(4)
    device.release.touch()
    for t in threads:
        t.join(WAIT)
    assert not wrong, wrong[:5]
    assert not any(t.is_alive() for t in threads) and min(done) > 50, done
    assert alive(daemon)
    last = rt.client(rt.roots("last"))
    assert last.call("test.echo", b"d", deadline=WAIT).payload == b"d"
    assert last.call("test.processor.echo", b"p", deadline=WAIT).payload == b"p"
