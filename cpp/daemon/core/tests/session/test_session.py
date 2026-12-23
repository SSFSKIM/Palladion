"""The bake session's tests, 1 to 13 of its plan (docs/doperpowers/plans/2026-12-12-p1-c3-bake-y-session.md,
section 4; contract Y8 as amended for the Python stepped bake), against the fake driver and the fake
builders (session_helpers.py). Each test's docstring opens with the plan's name for it.

ctest runs these with PALLADION_DAEMON naming pld-session-testd, so the sanitize build runs every
daemon here under its sanitizers. Waits are on events (files the driver writes, frames, a
process's exit); where time must pass (a clock under test), the test waits a margin past it.
"""

from __future__ import annotations

import fcntl
import os
import signal
import struct
import sys
import termios
import threading
import time
from pathlib import Path

import pytest

from palladion.client import DaemonDied, DeadlineExceeded, JobFailed, protocol
from palladion.client import wire_fb as w
from palladion.client.client import AnswerStalled, ReentrantCall, SessionCall, SessionEnded
from session_helpers import (WAIT, FakeDaemon, Raw, alive, answer, end, finish_runtime, in_thread, make_runtime,
                             package_is_whole, query, rebuild, script, transcript, wait_for, writes)

R1, R2 = b"\x01" * 15, b"\x02" * 15  # two reads, opaque to the session
A, B = "before", "after"            # two state tags of the driver's set
STATES = f"states {A} {B}"


@pytest.fixture
def rt():
    runtime = make_runtime()
    try:
        yield runtime
    finally:
        finish_runtime(runtime)


def serve_lines(*pairs) -> list[str]:
    return [f"serve {read.hex()} {state}" for read, state in pairs]


def answering(answers: dict[int, bytes] | None = None, queries: dict[int, list] | None = None, entered=None,
              release=None):
    """A handler: for call n, asks queries[n] ((read, state) pairs), waits for `release` (an
    Event) after signalling `entered`, and answers answers[n] (writes of the call's number by
    default)."""
    seen = []

    def handler(call: SessionCall) -> bytes:
        values = [call.query(read, state) for read, state in (queries or {}).get(call.number, [])]
        seen.append((call.number, call.payload, values))
        if entered is not None:
            entered.set()
        if release is not None:
            assert release.wait(WAIT)
        return (answers or {}).get(call.number, writes(b"%d" % call.number))

    handler.seen = seen
    return handler


def failed_with(rt, text: str) -> bool:
    return text in rt.log_text()


# --------------------------------------------------------------------- 1


def test_session_concurrent_while_both_withhold(rt):
    """Session.ConcurrentWhileBothWithhold: two sessions hold their calls open, unanswered, while a
    build on the worker completes; then each finishes and equals its serial run."""
    scripts = [script("timeout_ms 60000", STATES, *serve_lines((R1, A)), "call 61", "call 62"),
               script("timeout_ms 60000", STATES, *serve_lines((R2, B)), "call 71", "call 72", "call 73")]
    queries = [{1: [(R1, A)]}, {2: [(R2, B)]}]
    entered = [threading.Event(), threading.Event()]
    release = threading.Event()
    clients = [rt.client(), rt.client()]
    runs = [in_thread(clients[i].call, "test.session", scripts[i], deadline=60.0,
                      on_call=answering(queries=queries[i], entered=entered[i], release=release)) for i in range(2)]
    for e in entered:
        assert e.wait(WAIT)
    # Both sessions withhold their first call: the worker is free for another client's job.
    worker = rt.client()
    marker = rt.dir / "hold"
    held = in_thread(worker.call, "test.hold", str(marker).encode(), deadline=60.0)
    wait_for(lambda: Path(str(marker) + ".started").exists(), "the worker's job to start beside two parked sessions")
    marker.write_text("go")
    held[0].join(WAIT)
    assert not isinstance(held[1][0], BaseException), held[1]
    release.set()
    concurrent = []
    for t, out in runs:
        t.join(WAIT)
        assert not isinstance(out[0], BaseException), out
        concurrent.append(out[0].payload)
    serial = [rt.client().call("test.session", scripts[i], deadline=60.0, on_call=answering(queries=queries[i])).payload
              for i in range(2)]
    assert concurrent == serial
    assert transcript(serial[0])[-1] == "outcome built"
    assert transcript(serial[1])[1].endswith("queries 1")


# --------------------------------------------------------------------- 2


def test_session_closed_mid_call(rt):
    """Session.ClosedMidCall: one builder's connection closes mid-call; its session ends and its
    build is freed before its timeout, while the other session continues and finishes."""
    rt.started_daemon()
    gone = Raw(rt)
    gone.submit(1, "test.session", script("timeout_ms 600000", "call 01", "call 02"))
    gone.until(protocol.Call)
    entered, release = threading.Event(), threading.Event()
    other = rt.client()
    run = in_thread(other.call, "test.session", script("timeout_ms 600000", "call 05", "call 06"), deadline=60.0,
                    on_call=answering(entered=entered, release=release))
    assert entered.wait(WAIT)
    t0 = time.monotonic()
    gone.close()
    wait_for(lambda: failed_with(rt, "request 1: Failed: request 1, call 1: the client closed its connection"),
             "the closed builder's session to end")
    assert time.monotonic() - t0 < 60  # far inside its timeout of 600 s
    release.set()
    run[0].join(WAIT)
    assert transcript(run[1][0].payload)[-1] == "outcome built"


# --------------------------------------------------------------------- 3


def test_session_daemon_lost_after_answer(rt):
    """Session.DaemonLostAfterAnswer: the daemon is lost after a builder's answer; the answering
    process submits nothing again, and nothing is partly published."""
    runs, answered, dest = rt.dir / "runs", rt.dir / "answered", rt.dir / "out" / "scene.pldn"
    dest.parent.mkdir()
    c = rt.client()
    body = script(f"started {runs}", "call 01", f"answered {answered}", f"after_hold {rt.dir / 'never'}",
                  f"publish {dest} 1000000")
    run = in_thread(c.call, "test.session", body, deadline=60.0, on_call=answering())
    wait_for(answered.exists, "the answer to be taken")
    end(c.pid)
    run[0].join(WAIT)
    err = run[1][0]
    assert isinstance(err, DaemonDied), err
    assert "it had called this client" in str(err)
    assert not any("running it again" in e or "sending it again" in e for e in c.events), c.events
    assert runs.read_text() == "1\n"  # it ran once, in the daemon that died
    assert not dest.exists()
    assert list(dest.parent.iterdir()) == []


# --------------------------------------------------------------------- 4


def refused(raw: Raw, request: int, *says: str) -> protocol.Result:
    """The job's Result, failed, naming the refusal, with nothing else before it."""
    r = raw.recv()
    assert isinstance(r, protocol.Result) and r.request == request, r
    assert r.status == 1, r  # Failed
    for text in says:
        assert text in r.message, r.message
    return r


def session(rt, body: bytes, request: int = 1) -> tuple[Raw, protocol.Call]:
    raw = Raw(rt)
    raw.submit(request, "test.session", body)
    return raw, raw.until(protocol.Call)


TWO = script("timeout_ms 60000", STATES, *serve_lines((R1, A), (R1, B), (R2, A)), "call 01", "call 02")


def test_session_old_turn_cannot_advance(rt):
    """Session.OldTurnCannotAdvance: each is refused by name, advances nothing and ends that job."""
    rt.started_daemon()

    # An old answer delivered while the next call is outstanding.
    raw, c1 = session(rt, TWO)
    raw.send(answer(1, c1, writes()))
    c2 = raw.until(protocol.Call)
    assert c2.call == 2 and c2.grant != c1.grant
    raw.send(answer(1, c1, writes(), call_number=1))
    refused(raw, 1, "call 2", "grant already consumed")

    # A wrong-numbered turn.
    raw, c1 = session(rt, TWO)
    raw.send(answer(1, c1, writes(), call_number=2))
    refused(raw, 1, "a turn for call 2 while call 1 is outstanding")

    # A turn after the timeout: the job has failed by its clock, and the turn meets no session.
    raw, c1 = session(rt, script("timeout_ms 300", "call 01"))
    refused(raw, 1, "past the per-call timeout")
    raw.send(answer(1, c1, writes()))
    m = raw.recv()
    assert isinstance(m, protocol.ErrorMessage) and "no job of this connection calls its client" in m.message, m
    raw.eof()

    # A second query for one (read, state) within a call; one read in two states is served twice.
    raw, c1 = session(rt, TWO)
    raw.send(query(1, c1, 0, R1, A))
    v0 = raw.recv()
    assert isinstance(v0, protocol.Value) and (v0.index, v0.read, v0.state) == (0, R1, A)
    raw.send(query(1, v0, 1, R1, B))
    v1 = raw.recv()
    assert isinstance(v1, protocol.Value) and (v1.index, v1.read, v1.state) == (1, R1, B)
    raw.send(query(1, v1, 2, R1, A))
    refused(raw, 1, "query 2 repeats an earlier query's (read, state) in call 1")

    # An answer buffered in the socket before a value is flushed (formed before the value).
    raw, c1 = session(rt, TWO)
    raw.send(query(1, c1, 0, R1, A) + answer(1, c1, writes()))
    # The answer is read while the query is served: refused then, and the query's value, if it
    # was ready first, is the only frame before the Result.
    while isinstance(m := raw.recv(), protocol.Value):
        pass
    assert isinstance(m, protocol.Result) and m.status == 1, m
    assert "a turn while the daemon holds the turn" in m.message or "grant already consumed" in m.message, m

    # An answer split across that flush.
    raw, c1 = session(rt, TWO)
    late = answer(1, c1, writes())
    raw.send(query(1, c1, 0, R1, A) + late[:7])
    assert isinstance(raw.recv(), protocol.Value)
    raw.send(late[7:])
    refused(raw, 1, "grant already consumed")

    # A reordered query index, and a repeated one.
    raw, c1 = session(rt, TWO)
    raw.send(query(1, c1, 1, R1, A))
    refused(raw, 1, "query index 1 where 0 was due")
    raw, c1 = session(rt, TWO)
    raw.send(query(1, c1, 0, R1, A))
    v = raw.recv()
    raw.send(query(1, v, 0, R1, B))
    refused(raw, 1, "query index 0 where 1 was due")

    # A query after the answer (the job still works on before its commit).
    raw, c1 = session(rt, script("timeout_ms 60000", STATES, *serve_lines((R1, A)), "call 01", "work_ms 0",
                                 f"after_hold {rt.dir / 'q-after'}"))
    raw.send(answer(1, c1, writes()) + query(1, c1, 0, R1, A))  # read together: the query follows the answer
    time.sleep(0.3)
    (rt.dir / "q-after").write_text("go")
    refused(raw, 1, "a turn after the answer to call 1")

    # A stale turn from a previous request on the same connection.
    raw, c1 = session(rt, script("call 01"))
    raw.send(answer(1, c1, writes()))
    done = raw.until(protocol.Result)
    assert done.status == 0, done
    raw.submit(2, "test.session", TWO)
    d1 = raw.until(protocol.Call)
    assert d1.request == 2
    raw.send(answer(1, c1, writes(), call_number=1))
    refused(raw, 2, "a turn of request 1 in the session of request 2")
    raw.submit(3, "test.session", TWO)
    e1 = raw.until(protocol.Call)
    raw.send(protocol.turn(3, 1, d1.grant, writes()))
    refused(raw, 3, "a grant this session never sent")


def test_session_turn_before_its_grant_is_flushed(rt):
    """Session.OldTurnCannotAdvance, a turn formed before its grant's frame was all written: a
    builder that has read only the front of a large Call (its grant among the bytes read) and
    answers is refused by name, since nothing it formed can follow the whole call.

    The builder reads no more of the Call until the daemon has read its turn: another
    connection's Welcome proves that, and the bytes still unwritten prove the Call was not all
    written then. The proof rests on a property of the daemon's loop (Server::run in
    cpp/daemon/core/src/server.cpp): each pass reads every connection its poll found readable,
    the turn's among them, before it writes what that pass queued, the Welcome included. A loop
    that wrote first would break this test by name. Draining the Call first would let a daemon whose reader ran
    late finish writing it before reading the turn, which it then rightly accepts."""
    rt.started_daemon()
    raw = Raw(rt)
    raw.submit(1, "test.session", script("timeout_ms 600000", "call @4194304"))
    assert isinstance(raw.recv(), protocol.Queued)
    assert isinstance(raw.recv(), protocol.Started)
    front = raw.take(8 + 512)
    length, _ = protocol.check_header(front[:8])
    assert length > 4 << 20
    padded = front[8:] + bytes(length - 512)  # the table and its grant come first; the payload last
    m = w.Message.GetRootAs(padded, 0)
    assert m.BodyType() == w.Body.Call
    t = m.Body()
    call = w.Call()
    call.Init(t.Bytes, t.Pos)
    assert (call.Request(), call.Call()) == (1, 1) and call.Grant()
    raw.send(protocol.turn(1, 1, call.Grant(), writes()))
    Raw(rt).sock.close()  # its Welcome: the daemon has read the turn
    queued = bytearray(4)
    fcntl.ioctl(raw.sock, termios.FIONREAD, queued)
    held = len(raw.buf) + int.from_bytes(queued, sys.byteorder)
    assert held < 8 + length, f"the whole Call ({8 + length} bytes) was written before the turn was read"
    whole = raw.recv()  # the rest of the Call, then the refusal
    assert isinstance(whole, protocol.Call) and whole.grant == call.Grant(), whole
    refused(raw, 1, "a turn before the daemon's frame granting it was all written")


# --------------------------------------------------------------------- 5


def stall_the_reader(rt, release: Path, staller: Raw | None = None):
    """Stalls the daemon's loop (test.stall_loop's verifier runs in it) until `release` exists.
    A test timing a client's interval passes a `staller` connected beforehand: connecting and
    the handshake would be the client's time."""
    staller = staller or Raw(rt)
    staller.submit(1, "test.stall_loop", str(release).encode())
    wait_for(Path(str(release) + ".entered").exists, "the daemon's reader to stall")
    return staller


def test_session_timeout_is_cumulative(rt):
    """Session.TimeoutIsCumulative: two builder intervals within one call, each under the budget,
    that exceed it together fail that job only; a call whose queries are served slowly does not
    time out; a turn readable at expiry is read and served; the daemon's reader stalled past the
    deadline with the builder's turn written whole does not time out; one only partly arrived
    then does."""
    rt.started_daemon()

    # Two intervals of 0.7 s against a budget of 1 s.
    raw, c1 = session(rt, script("timeout_ms 1000", STATES, *serve_lines((R1, A)), "call 01"))
    time.sleep(0.7)
    raw.send(query(1, c1, 0, R1, A))
    v = raw.recv()
    assert isinstance(v, protocol.Value)
    time.sleep(0.7)
    raw.send(answer(1, v, writes()))  # each interval under the budget: only the sum is past it
    refused(raw, 1, "past the per-call timeout of 1.000 s")
    other = rt.client()
    assert transcript(other.call("test.session", script("call 01"), deadline=60.0, on_call=answering()).payload)

    # Slow service is the daemon's time: three queries served for 0.8 s each, budget 1 s.
    c = rt.client()
    body = script("timeout_ms 1000", "serve_ms 800", STATES, *serve_lines((R1, A), (R1, B), (R2, A)), "call 01")
    reply = c.call("test.session", body, deadline=60.0, on_call=answering(queries={1: [(R1, A), (R1, B), (R2, A)]}))
    assert transcript(reply.payload) == ["call 1 answer 31 queries 3", "outcome built"]

    # The reader stalled past the deadline, the turn already written whole: read, and on time.
    # The turn is a query, so the call goes on after it: the loop's lateness must not have been
    # charged to the client, or the answer after the value would be late. The client's time runs
    # from the Call until the query is sent, stalling the reader included: the staller connects
    # first, and the budget leaves that submit room on a slow (sanitizer) runner.
    release = rt.dir / "release-1"
    staller = Raw(rt)
    raw, c1 = session(rt, script("timeout_ms 3000", STATES, *serve_lines((R1, A)), "call 01"))
    stall_the_reader(rt, release, staller)
    raw.send(query(1, c1, 0, R1, A))
    time.sleep(3.5)  # past the deadline, with the loop not reading
    release.write_text("go")
    v = raw.recv()
    assert isinstance(v, protocol.Value), v
    raw.send(answer(1, v, writes(b"x")))
    done = raw.recv()
    assert isinstance(done, protocol.Result) and done.status == 0, done
    assert transcript(done.payload)[0] == "call 1 answer 78 queries 1"
    staller.close()

    # The same, with only part of the turn arrived: late.
    release = rt.dir / "release-2"
    staller = Raw(rt)
    raw, c1 = session(rt, script("timeout_ms 3000", "call 01"))
    stall_the_reader(rt, release, staller)
    turn = answer(1, c1, writes(b"x"))
    raw.send(turn[:10])
    time.sleep(3.5)
    release.write_text("go")
    refused(raw, 1, "past the per-call timeout")
    staller.close()


def padded_withdraw(request: int, pad: int) -> bytes:
    """A valid Withdraw frame whose body carries `pad` bytes past its FlatBuffer (which a
    verifier admits)."""
    frame = protocol.withdraw(request)
    length, kind = struct.unpack_from("<II", frame)
    return struct.pack("<II", length + pad, kind) + frame[8:] + bytes(pad)


def test_session_admits_only_its_turn_and_one_cancel_while_the_client_holds_the_turn(rt):
    """Session.OnlyTurnsWhileGranted (C12's ruling on #2's first ship-with of #338): while a grant
    is outstanding, the daemon admits from that connection only turns echoing it and the Withdraw
    of the session's own request; any other frame is refused by name and ends that session's job
    alone. The cancel is admitted once, and small: a second Withdraw, or one padded past a few
    hundred bytes, is refused, so no stream of bytes can keep the socket from emptying and hide
    the client's time from the per-call clock."""
    pid = rt.started_daemon()

    # A Withdraw of another request: refused by name, before the turn after it is served.
    raw, c1 = session(rt, script("timeout_ms 60000", STATES, *serve_lines((R1, A)), "call 01"))
    raw.send(protocol.withdraw(7) + query(1, c1, 0, R1, A))
    refused(raw, 1, "a Withdraw of request 7", "holds the turn")

    # The session's own Withdraw (a cancel racing the job's start) is admitted, and the job goes
    # on: the client's turn after it is served and the job answers as usual.
    raw, c1 = session(rt, script("timeout_ms 60000", STATES, *serve_lines((R1, A)), "call 01"))
    raw.send(protocol.withdraw(1) + query(1, c1, 0, R1, A))
    v = raw.recv()
    assert isinstance(v, protocol.Value), v
    raw.send(answer(1, v, writes(b"w")))
    done = raw.recv()
    assert isinstance(done, protocol.Result) and done.status == 0, done
    assert transcript(done.payload)[0] == "call 1 answer 77 queries 1"

    # A second Withdraw of its own request while it holds the turn: refused by name.
    raw, c1 = session(rt, script("timeout_ms 60000", STATES, *serve_lines((R1, A)), "call 01"))
    raw.send(protocol.withdraw(1) + protocol.withdraw(1) + query(1, c1, 0, R1, A))
    refused(raw, 1, "a second Withdraw of request 1", "holds the turn")

    # A Withdraw of its own request padded to many reads: refused by name.
    raw, c1 = session(rt, script("timeout_ms 60000", STATES, *serve_lines((R1, A)), "call 01"))
    raw.send(padded_withdraw(1, 1 << 20) + query(1, c1, 0, R1, A))
    refused(raw, 1, "a Withdraw of 1048", "holds the turn")

    # Frames streamed to keep the socket busy while the client computes past its budget: the
    # second ends the session, so the time cannot go uncharged.
    raw, c1 = session(rt, script("timeout_ms 1000", STATES, *serve_lines((R1, A)), "call 01"))
    stop = time.monotonic() + 1.5
    try:
        while time.monotonic() < stop:
            raw.send(protocol.withdraw(1))
    except (BrokenPipeError, ConnectionResetError):
        pass
    refused(raw, 1, "a second Withdraw of request 1")

    # Each refusal ended only its own session: the same daemon serves the next one.
    other = rt.client()
    assert transcript(other.call("test.session", script("call 01"), deadline=60.0, on_call=answering()).payload)
    assert other.pid == pid


def test_session_late_wakeup_is_not_charged(rt):
    """Session.TimeoutIsCumulative, a daemon that wakes late: the whole daemon is held (SIGSTOP)
    while it waits for the builder, the builder's query arrives whole meanwhile, and the daemon
    resumes past the budget. The query was there before the daemon looked: it is on time, and
    so is the answer after its value."""
    pid = rt.started_daemon()
    raw, c1 = session(rt, script("timeout_ms 1000", STATES, *serve_lines((R1, A)), "call 01"))
    time.sleep(0.1)  # the daemon back in its wait
    os.kill(pid, signal.SIGSTOP)
    try:
        raw.send(query(1, c1, 0, R1, A))
        time.sleep(1.5)
    finally:
        os.kill(pid, signal.SIGCONT)
    v = raw.recv()
    assert isinstance(v, protocol.Value), v
    raw.send(answer(1, v, writes(b"y")))
    done = raw.recv()
    assert isinstance(done, protocol.Result) and done.status == 0, done
    assert transcript(done.payload)[0] == "call 1 answer 79 queries 1"


@pytest.mark.parametrize("pace,noise", [(0.005, False), (0.0095, False), (0.012, False), (0.0095, True)],
                         ids=["5ms", "9.5ms", "12ms", "9.5ms-with-noise"])
def test_session_short_turns_add_up(rt, pace, noise):
    """Session.TimeoutIsCumulative, many short turns: a builder that takes `pace` before each of
    40 queries spends twice the budget (40 times the pace, against 20 times), each turn about
    as long as the daemon's sampling of its sockets, shorter or longer, so no alignment of a
    turn's arrival with the daemon's waits lets it go uncharged; the call times out. With
    `noise`, another connection's traffic wakes the daemon's waits as well. The same queries
    asked at once, with room to spare, build."""
    reads = [bytes([i + 1]) * 15 for i in range(40)]
    budget_ms = int(pace * 20 * 1000)
    body = script(f"timeout_ms {budget_ms}", STATES, *serve_lines(*[(r, A) for r in reads]), "call 01")
    c = rt.client()
    c.connect()

    def paced(call):
        for r in reads:
            time.sleep(pace)
            call.query(r, A)
        return writes()

    stop = threading.Event()
    if noise:
        spammer = Raw(rt)

        def spam():
            while not stop.is_set():
                spammer.send(protocol.withdraw(99))  # a request it never had: read, and ignored
                time.sleep(0.001)

        threading.Thread(target=spam, daemon=True).start()
    try:
        with pytest.raises(JobFailed, match=f"past the per-call timeout of {budget_ms / 1000:.3f} s"):
            c.call("test.session", body, deadline=60.0, on_call=paced)
    finally:
        stop.set()
    # With room for a loaded machine under a sanitizer, where 40 undelayed turns alone can pass 100 ms.
    body = script("timeout_ms 60000", STATES, *serve_lines(*[(r, A) for r in reads]), "call 01")
    reply = c.call("test.session", body, deadline=60.0, on_call=answering(queries={1: [(r, A) for r in reads]}))
    assert transcript(reply.payload)[0] == "call 1 answer 31 queries 40"


# --------------------------------------------------------------------- 6


def test_session_stalled_transfer(rt):
    """Session.StalledTransfer: a builder that stops reading a large call or value fails that
    session only, within the outbound bound."""
    rt.started_daemon()
    # A call of 48 MiB that the builder never reads.
    raw = Raw(rt)
    raw.submit(1, "test.session", script("timeout_ms 600000", "stall_ms 500", "call @50331648"))
    assert isinstance(raw.recv(), protocol.Queued)
    t0 = time.monotonic()
    wait_for(lambda: "stopped reading a session's frame" in rt.log_text(), "the stalled session to end", timeout=60)
    assert time.monotonic() - t0 < 30
    wait_for(lambda: "took none of the daemon's frame" in rt.log_text(), "the stalled job to fail by name")
    raw.eof()  # its connection is closed

    # A value of 48 MiB the builder does not read.
    raw, c1 = session(rt, script("timeout_ms 600000", "stall_ms 500", "value_bytes 50331648", STATES,
                                 *serve_lines((R1, A)), "call 01"))
    raw.send(query(1, c1, 0, R1, A))
    wait_for(lambda: rt.log_text().count("stopped reading a session's frame") == 2, "the second stall to end",
             timeout=60)
    raw.eof()
    # The daemon serves on.
    assert transcript(rt.client().call("test.session", script("call 01"), deadline=60.0,
                                       on_call=answering()).payload)[-1] == "outcome built"


# --------------------------------------------------------------------- 7


def test_client_deadline_per_turn(rt):
    """Client.DeadlinePerTurn: a step longer than the client's deadline builds. The deadline still
    fires while the daemon holds the turn, including after a partial next frame followed by a
    silent daemon (there by the no-kill stall bound: the frame's first byte ends the deadline)."""
    c = rt.client()

    def slow(call):
        time.sleep(1.5)
        return writes()

    reply = c.call("test.session", script("call 01", "call 02"), deadline=0.5, on_call=slow)
    assert transcript(reply.payload)[-1] == "outcome built"
    assert not [e for e in c.events if e.startswith("killed")]

    # The daemon holds the turn serving a query for 5 s; the deadline of 1 s kills it.
    pid = c.pid
    with pytest.raises(DeadlineExceeded, match="while the daemon held the turn"):
        c.call("test.session", script("serve_ms 5000", STATES, *serve_lines((R1, A)), "call 01"), deadline=1.0,
               on_call=answering(queries={1: [(R1, A)]}))
    assert any(e.startswith(f"killed palladiond pid {pid}") for e in c.events), c.events
    wait_for(lambda: not alive(pid), "the killed daemon to exit")

    # A partial frame, then silence: the stall bound ends the wait; nothing is killed.
    with FakeDaemon(rt, "partial-then-silent") as fake:
        f = rt.client(stall_timeout=1.0)
        f.socket = fake.path
        with pytest.raises(AnswerStalled):
            f.call("test.session", b"", deadline=0.5, on_call=lambda call: writes())
        assert fake.proc.poll() is None  # alive: not killed
        assert not [e for e in f.events if e.startswith("killed")]


# --------------------------------------------------------------------- 8


def test_session_rebuild_is_named(rt):
    """Session.RebuildIsNamed: a builder that answers rebuild ends the job with "a rebuild was
    asked" and nothing committed; a builder that exits mid-call ends it as a failure, not that
    outcome."""
    dest = rt.dir / "rebuilt.pldn"
    c = rt.client()
    reply = c.call("test.session", script("call 01", "call 02", f"publish {dest} 1000"), deadline=60.0,
                   on_call=answering(answers={2: rebuild(b"moves")}))
    assert transcript(reply.payload) == ["call 1 answer 31 queries 0", f"outcome rebuild {b'moves'.hex()}"]
    assert not dest.exists()

    raw, _ = session(rt, script("call 01", f"publish {dest} 1000"), request=9)
    raw.close()  # the builder exits mid-call
    wait_for(lambda: failed_with(rt, "request 9: Failed: request 9, call 1: the client closed its connection"),
             "the session to fail")
    assert "rebuild" not in rt.log_text()
    assert not dest.exists()

    # A named refusal is that job's failure, carrying the builder's name for it.
    with pytest.raises(JobFailed, match="the builder refused call 1: NOT_STEPPABLE"):
        c.call("test.session", script("call 01"), deadline=60.0, on_call=lambda call: b"XNOT_STEPPABLE")
    with pytest.raises(JobFailed, match="STEP_REPLY_INVALID"):
        c.call("test.session", script("call 01"), deadline=60.0, on_call=lambda call: b"?")


# --------------------------------------------------------------------- 9


def test_session_tag_echo(rt):
    """Session.TagEcho: a missing, unknown or mismatched tag and an unsupported read are each
    refused by name; the client rejects a value whose tag differs from its query's; per-call
    query counts are reported."""
    rt.started_daemon()
    raw, c1 = session(rt, TWO)
    raw.send(query(1, c1, 0, R1, ""))
    refused(raw, 1, "query 0 has no state tag")

    raw, c1 = session(rt, TWO)
    raw.send(query(1, c1, 0, R1, "during"))
    refused(raw, 1, 'the state tag "during" is not one of this job\'s')

    raw, c1 = session(rt, TWO)
    raw.send(query(1, c1, 0, R2, B))
    refused(raw, 1, f"an unsupported read {R2.hex()} in state {B}")

    raw, c1 = session(rt, TWO)
    raw.send(query(1, c1, 0, b"", A))
    refused(raw, 1, "query 0 names no read")

    with FakeDaemon(rt, "wrong-state") as fake:
        f = rt.client()
        f.socket = fake.path
        with pytest.raises(SessionEnded, match="echoes call 1, index 0, read 7231 and state 'other'"):
            f.call("test.session", b"", deadline=60.0, on_call=answering(queries={1: [(b"r1", A)]}))

    c = rt.client()
    reply = c.call("test.session", TWO, deadline=60.0, on_call=answering(queries={1: [(R1, A), (R1, B)], 2: [(R2, A)]}))
    assert transcript(reply.payload) == ["call 1 answer 31 queries 2", "call 2 answer 32 queries 1", "outcome built"]


# --------------------------------------------------------------------- 10


def test_publish_overlap_one_destination(rt):
    """Publish.OverlapOneDestination: two builds, sessions or ordinary, finishing to one
    destination with overlapping writes: only complete packages are ever visible there.
    (The ordinary writer's half is the unit test of the same name, publish_test.cpp: both go
    through ir::write_file_atomic.)"""
    dest = rt.dir / "out" / "scene.pldn"
    dest.parent.mkdir()
    size = 24 << 20
    go = rt.dir / "go"
    ready = [rt.dir / f"answered-{i}" for i in (1, 2, 3)]
    bodies = [script(f"call 0{i}", f"answered {ready[i - 1]}", f"after_hold {go}", f"publish {dest} {size}")
              for i in (1, 2, 3)]
    clients = [rt.client() for _ in bodies]
    # Each session answers differently, so each publishes different bytes and a torn file shows.
    runs = [in_thread(c.call, "test.session", b, deadline=120.0, on_call=answering(answers={1: writes(b"s%d" % i)}))
            for i, (c, b) in enumerate(zip(clients, bodies))]
    stop, seen, torn = threading.Event(), [0], []

    def read():
        while not stop.is_set():
            try:
                data = dest.read_bytes()
            except FileNotFoundError:
                continue
            seen[0] += 1
            if not package_is_whole(data, size):
                torn.append(len(data))

    reader = threading.Thread(target=read, daemon=True)
    reader.start()
    wait_for(lambda: all(p.exists() for p in ready), "every session to reach its commit")
    go.write_text("go")  # all three publish at once
    for t, out in runs:
        t.join(WAIT)
        assert not isinstance(out[0], BaseException), out
    assert len({tuple(transcript(out[0].payload)) for _, out in runs}) == 3  # three different packages
    wait_for(lambda: seen[0], "the reader's first package")  # a busy host may not have given it a turn yet
    stop.set()
    reader.join(WAIT)
    assert seen[0] > 0
    assert not torn, f"{len(torn)} reads saw a partial package"
    assert package_is_whole(dest.read_bytes(), size)
    assert [p.name for p in dest.parent.iterdir()] == ["scene.pldn"]  # no temporary left


# --------------------------------------------------------------------- 11


def test_session_parked_beside_the_worker(rt):
    """Session.ParkedBesideTheWorker: a parked session finishes while the worker's Started is partly
    written, and the worker's job is unaffected; idle expiry with only a parked session open
    does not end it; stop with unanswered calls ends the parked job without waiting on its
    builder."""
    rt.started_daemon()
    parked, c1 = session(rt, script("timeout_ms 600000", "call 01"))  # parked: it has called

    # A client that reads nothing: a large answer fills its socket, then its next job's Started
    # sits behind it, partly written, and the worker waits on that gate.
    slow = Raw(rt)
    slow.submit(1, "test.echo", b"e" * (32 << 20))
    slow.until(protocol.Started)
    wait_for(lambda: not slow.silent(0.01), "the large answer to begin")
    marker = rt.dir / "hold"
    slow.submit(2, "test.hold", str(marker).encode())
    time.sleep(0.5)
    assert not Path(str(marker) + ".started").exists()  # its Started is not out: it has not run

    # The parked session finishes meanwhile; its Result sets and releases no gate of the worker's.
    parked.send(answer(1, c1, writes()))
    done = parked.recv()
    assert isinstance(done, protocol.Result) and done.status == 0, done
    assert not Path(str(marker) + ".started").exists()

    # The slow client reads: its answer, then its next job's Queued and Started; the job runs.
    first = slow.until(protocol.Result)
    assert first.request == 1 and first.status == 0, first
    assert isinstance(slow.recv(), protocol.Queued)
    assert isinstance(slow.recv(), protocol.Started)
    wait_for(Path(str(marker) + ".started").exists, "the worker's job to run")
    marker.write_text("go")
    second = slow.until(protocol.Result)
    assert second.request == 2 and second.status == 0, second

    # Idle expiry with only a parked session open does not end it.
    idle = rt.client(idle_exit="1")
    idle.socket = rt.dir / "idle.sock"
    entered, release = threading.Event(), threading.Event()
    run = in_thread(idle.call, "test.session", script("timeout_ms 600000", "call 01"), deadline=60.0,
                    on_call=answering(entered=entered, release=release))
    assert entered.wait(WAIT)
    idle_pid = idle.pid
    time.sleep(3.0)  # three idle limits
    assert alive(idle_pid)
    release.set()
    run[0].join(WAIT)
    assert transcript(run[1][0].payload)[-1] == "outcome built"
    wait_for(lambda: not alive(idle_pid), "the daemon, now idle, to exit on its limit")

    # Stop with an unanswered call ends the parked job without waiting on its builder.
    holder = Raw(rt)
    holder.submit(1, "test.session", script("timeout_ms 600000", "call 01"))
    holder.until(protocol.Call)
    pid = rt.client().connect().pid
    stopper = rt.client()
    t0 = time.monotonic()
    stopper.stop(wait=20.0)
    assert time.monotonic() - t0 < 10
    assert any(e.startswith(f"stopped palladiond pid {pid}") for e in stopper.events), stopper.events
    assert not [e for e in stopper.events if e.startswith("killed")]
    holder.eof()
    wait_for(lambda: not alive(pid), "the stopped daemon to exit")


def test_session_result_outlives_the_idle_limit(rt):
    """Session.ParkedBesideTheWorker, idle expiry as a parked job finishes: the daemon has been
    past its idle limit since the job's Submit, the job ends while the loop is kept busy by
    another connection's traffic, and its Result is delivered: a finished job whose Result is
    not yet sent is work, so the daemon is not idle. Then, idle, it exits on its limit."""
    path = rt.dir / "idle-result.sock"
    starter = rt.client(idle_exit="1")
    starter.socket = path
    pid = starter.connect().pid
    starter.close()
    for round_ in range(3):
        answered, go = rt.dir / f"answered-{round_}", rt.dir / f"go-{round_}"
        holder = Raw(rt, path)
        holder.submit(1, "test.session", script("timeout_ms 600000", "call 01", f"answered {answered}",
                                                f"after_hold {go}"))
        c1 = holder.until(protocol.Call)
        holder.send(answer(1, c1, writes()))
        wait_for(answered.exists, "the answer to be taken")
        time.sleep(1.5)  # past the idle limit: only the working job keeps the daemon
        spammer = Raw(rt, path)
        stop = threading.Event()

        def spam():
            noise = protocol.withdraw(99) * 64  # a request it never had: read, and ignored
            while not stop.is_set():
                try:
                    spammer.send(noise)
                except OSError:
                    return

        noisy = threading.Thread(target=spam, daemon=True)
        quiet = threading.Timer(0.5, stop.set)  # the traffic ends on its own, whatever the Result does
        noisy.start()
        quiet.start()
        try:
            go.write_text("go")  # the job polls for it every 5 ms: it ends inside the traffic
            done = holder.recv()
        finally:
            stop.set()
            quiet.cancel()
            noisy.join(WAIT)
        assert isinstance(done, protocol.Result) and done.status == 0, (round_, done)
        assert alive(pid)
        holder.close()
        spammer.close()
    wait_for(lambda: not alive(pid), "the daemon, now idle, to exit on its limit")


# --------------------------------------------------------------------- 12


def test_client_no_reentrant_call(rt):
    """Client.NoReentrantCall: a handler that attempts a nested job on the session's connection is
    rejected locally and the session continues; a handler that raises before returning its answer
    ends its session by name."""
    c = rt.client()
    tried = []

    def nested(call):
        for attempt in (lambda: c.call("test.echo", b"x"), lambda: c.measure([]), lambda: c.stop()):
            try:
                attempt()
            except ReentrantCall as e:
                tried.append(str(e))
        return writes()

    reply = c.call("test.session", script("call 01", "call 02"), deadline=60.0, on_call=nested)
    assert transcript(reply.payload)[-1] == "outcome built"
    assert len(tried) == 6 and all("in flight" in t for t in tried), tried

    def raising(call):
        raise ValueError("the step failed")

    with pytest.raises(SessionEnded, match=r"the handler of call 1 raised ValueError\('the step failed'\)") as err:
        c.call("test.session", script("call 01"), deadline=60.0, on_call=raising)
    assert isinstance(err.value.__cause__, ValueError)
    assert "The job had started; it is not sent again" in str(err.value)
    wait_for(lambda: "the client closed its connection" in rt.log_text(), "the daemon to end the session")
    # The client is usable again.
    assert transcript(c.call("test.session", script("call 01"), deadline=60.0, on_call=answering()).payload)


def test_client_failed_session_leaves_no_late_turn(rt):
    """Client.NoReentrantCall, the connection after a session that failed: a handler slower than
    the daemon's per-call budget sends its answer after the job has failed by its clock. The
    failure is reported as the job's, and the same client's next job meets nothing of that
    session's."""
    c = rt.client()

    def slow(call):
        time.sleep(0.4)
        return writes()

    with pytest.raises(JobFailed, match="past the per-call timeout"):
        c.call("test.session", script("timeout_ms 100", "call 01"), deadline=60.0, on_call=slow)
    assert c.call("test.echo", b"next", deadline=60.0).payload == b"next"


def test_client_interrupted_query_releases_the_connection(rt, monkeypatch):
    """Client.NoReentrantCall, a query interrupted while the daemon serves it: the interrupt
    reaches the caller, and the same client's next job meets nothing of that session's."""
    c = rt.client()

    class Interrupt(BaseException):
        pass

    def interrupted(*args, **kwargs):
        raise Interrupt()

    def handler(call):
        monkeypatch.setattr(c, "_await_daemon_turn", interrupted)
        call.query(R1, A)
        return writes()

    body = script("timeout_ms 60000", "serve_ms 300", STATES, *serve_lines((R1, A)), "call 01")
    with pytest.raises(Interrupt):
        c.call("test.session", body, deadline=60.0, on_call=handler)
    monkeypatch.undo()
    assert c.call("test.echo", b"next", deadline=60.0).payload == b"next"


# --------------------------------------------------------------------- 13


def test_client_started_is_irreversible(rt):
    """Client.StartedIsIrreversible: each reports "started", never "ran nothing": the stream ends
    before the first value; a turn write fails; a turn write is partial; the connection closes
    after the final answer and before publication, which leaves either nothing or one complete
    package."""
    # The stream ends before the first value (the daemon dies serving the query).
    runs = rt.dir / "runs"
    c = rt.client()

    def query_then_lost(call):
        threading.Timer(0.3, end, (c.pid,)).start()
        return writes(call.query(R1, A))

    with pytest.raises(DaemonDied, match="it had called this client"):
        c.call("test.session", script(f"started {runs}", "serve_ms 5000", STATES, *serve_lines((R1, A)), "call 01"),
               deadline=60.0, on_call=query_then_lost)
    assert runs.read_text() == "1\n"

    # A turn write fails (the daemon is gone when the answer is written).
    runs.unlink()

    def answer_to_the_dead(call):
        pid = c.pid
        end(pid)
        wait_for(lambda: not alive(pid), "the daemon to die")
        return writes(b"z" * (1 << 20))

    with pytest.raises((SessionEnded, DaemonDied), match="started|had called this client") as err:
        c.call("test.session", script(f"started {runs}", "call 01"), deadline=60.0, on_call=answer_to_the_dead)
    assert "ran nothing" not in str(err.value)
    assert runs.read_text() == "1\n"

    # A turn write is partial: the daemon stops reading mid-answer and goes away.
    with FakeDaemon(rt, "deaf") as fake:
        f = rt.client(stall_timeout=60.0)
        f.socket = fake.path

        def big(call):
            threading.Timer(1.0, fake.proc.kill).start()
            return writes(b"p" * (32 << 20))

        with pytest.raises((SessionEnded, DaemonDied)) as err:
            f.call("test.session", b"", deadline=60.0, on_call=big)
        assert "ran nothing" not in str(err.value)
        assert not [e for e in f.events if "sending it again" in e]

    # The connection closes after the final answer and before publication.
    dest = rt.dir / "out" / "scene.pldn"
    dest.parent.mkdir()
    answered, hold = rt.dir / "answered", rt.dir / "hold"
    rt.started_daemon()  # the daemons above were killed
    raw, c1 = session(rt, script("call 01", f"answered {answered}", f"after_hold {hold}", f"publish {dest} 100000"),
                      request=5)
    raw.send(answer(5, c1, writes()))
    wait_for(answered.exists, "the final answer to be taken")
    raw.close()
    time.sleep(0.3)  # the daemon sees the close; if it did not yet, the job may publish whole
    hold.write_text("go")
    wait_for(lambda: "request 5: Failed" in rt.log_text() or dest.exists(), "the job to end")
    assert not dest.exists() or package_is_whole(dest.read_bytes(), 100000)
    assert [p.name for p in dest.parent.iterdir()] in ([], ["scene.pldn"])

    # And with the daemon lost there: the client reports a started job.
    answered.unlink()
    hold.unlink()
    c = rt.client()
    run = in_thread(c.call, "test.session", script("call 01", f"answered {answered}", f"after_hold {hold}",
                                                   f"publish {dest} 100000"), deadline=60.0, on_call=answering())
    wait_for(answered.exists, "the final answer to be taken")
    end(c.pid)
    run[0].join(WAIT)
    assert isinstance(run[1][0], DaemonDied) and "it had called this client" in str(run[1][0]), run[1]
    assert not dest.exists() or package_is_whole(dest.read_bytes(), 100000)
