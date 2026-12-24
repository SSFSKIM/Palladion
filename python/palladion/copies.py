"""Runs many scene scripts at once, each as `python3 <script> ...` would run it: a film's
(palladion/film/run.py).

Loading the SDK takes longer than most scripts do. So it is loaded once, by a process that holds no
scene, and each script runs in a copy (`fork`) of it: the same as `palladion preview`'s ready
process, whose code it is (runner/spare.py), but it makes a copy for each run instead of becoming
the one. (A film that `palladion preview` runs has this process from there, loaded already:
`begun_by_the_spare`.) Where nothing can be loaded ahead (the SDK is being written to, or its import prints
something that every run must show), the same process starts a Python for each script instead.

That process leads a process group of its own, and kills it when this one goes, however it goes. So
nothing that a script started outlives the film's run, but a daemon, which has a session of its own.

`import palladion` begins the load where Python was started on a film's script, so that it goes on
beside that import, which takes as long. This module uses the standard library alone.
"""

from __future__ import annotations

import contextlib
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time
from collections import deque
from dataclasses import dataclass, field
from pathlib import Path

SPARE = Path(__file__).resolve().parent / "runner" / "spare.py"


@dataclass
class Run:
    """One script with its arguments; then, once it is over, how it ended."""

    script: str
    arguments: list[str]
    environment: dict[str, str] = field(default_factory=dict)  # over the others'
    status: int = 1  # the exit code; -N for a run that signal N ended
    seconds: float = 0.0
    said: dict[int, bytes] = field(default_factory=dict)  # by descriptor, 1 and 2


def processors() -> int:
    try:
        return len(os.sched_getaffinity(0))
    except AttributeError:  # macOS
        return os.cpu_count() or 1


_begun: Builder | None = None


def begin() -> None:
    """Starts the load of the film that this process is expected to run."""
    global _begun
    _begun = Builder()


class _Forked:
    """A child that this process has from before its script, with what `Builder` asks of a Popen."""

    def __init__(self, pid: int):
        self.pid = pid

    def wait(self, timeout: float | None = None) -> None:
        end = None if timeout is None else time.monotonic() + timeout
        with contextlib.suppress(ChildProcessError):
            while os.waitpid(self.pid, 0 if end is None else os.WNOHANG)[0] == 0:
                if time.monotonic() > end:
                    raise subprocess.TimeoutExpired("the film's builder", timeout)
                time.sleep(.01)


def begun_by_the_spare(pid: int, channel: socket.socket, printed) -> None:
    """The ready process has made its copy for the scenes of the script it is about to run."""
    global _begun
    _begun = Builder.__new__(Builder)
    _begun.process, _begun.channel, _begun.printed = _Forked(pid), channel, printed
    _begun.each, _begun._text, _begun.origin = "copied", b"", _origin()


def builder() -> Builder:
    """The one begun, unless the film's script has since changed what a load may read; else a new one."""
    global _begun
    found, _begun = _begun, None
    if found is not None and found.origin == _origin():
        return found
    if found is not None:
        found.close()
    return Builder()


def _origin() -> tuple:
    return dict(os.environ), os.getcwd()


class Builder:
    """The process that runs the scripts, from its start to `close`. It starts to load at once."""

    def __init__(self):
        self.process, self.origin = None, _origin()
        # Under it a Python goes on after its script, which only one started on the script does rightly.
        self._start("started" if os.environ.get("PYTHONINSPECT") else "copied")

    def __enter__(self) -> Builder:
        return self

    def __exit__(self, *_) -> None:
        self.close()

    def _start(self, each: str) -> None:
        self.each = each
        self.printed = tempfile.TemporaryFile()  # by the load: then a run must print it too, and none is copied
        self.channel, its = socket.socketpair()
        self._text = b""
        line = (f"import sys; FRESH = set(sys.modules); CHANNEL = {its.fileno()}; EACH = {each!r}; p = {str(SPARE)!r}; "
                "f = open(p, 'rb'); text = f.read(); f.close(); exec(compile(text, p, 'exec'))")
        with its:
            self.process = subprocess.Popen(
                [sys.executable, *subprocess._args_from_interpreter_flags(), "-c", line], stdin=subprocess.DEVNULL,
                stdout=self.printed, stderr=self.printed, pass_fds=[its.fileno()], process_group=0)

    def close(self) -> None:
        if self.process is None:
            return
        # Not reaped yet, so the number is still its group's. (EPERM: macOS, for a group with none alive.)
        with contextlib.suppress(ProcessLookupError, PermissionError):
            os.killpg(self.process.pid, signal.SIGKILL)
        self.process.wait()
        self.process = None
        self.channel.close()
        self.printed.close()

    def _line(self) -> list[str]:
        """The process's next line, in words; empty when it is gone."""
        while b"\n" not in self._text:
            try:
                part = self.channel.recv(1 << 16)
            except ConnectionResetError:
                part = b""
            if not part:
                return []
            self._text += part
        line, _, self._text = self._text.partition(b"\n")
        return line.decode(errors="surrogateescape").split()

    def _ready(self) -> None:
        """Waits for the load."""
        while line := self._line():
            if line == ["ready"]:
                # Of what one that loads nothing prints, every script's own Python prints the same.
                if self.each == "started" or os.fstat(self.printed.fileno()).st_size == 0:
                    return
                break
        said = os.pread(self.printed.fileno(), 4096, 0).decode(errors="replace").strip()
        each = self.each
        self.close()
        if each == "started":
            raise RuntimeError(f"no process to build the film's shots in: {said or sys.executable + ' ended'}")
        self._start("started")
        self._ready()

    def run(self, runs: list[Run], ended, *, environment: dict[str, str], most: int = 0) -> None:
        """Runs all of them, at most `most` at once (the processors), and calls `ended(run)` as each is over."""
        self._ready()
        ignored = " ".join(str(int(n)) for n in signal.valid_signals() if signal.getsignal(n) is signal.SIG_IGN
                           and n not in (signal.SIGPIPE, signal.SIGXFSZ))  # Python ignores these two itself
        blocked = " ".join(str(int(n)) for n in signal.pthread_sigmask(signal.SIG_BLOCK, []))
        head = [os.getcwd(), "0 1 2", f"{ignored};{blocked}"]
        waiting, running, starting = deque(runs), {}, None
        most = most or processors()
        with open(os.devnull, "rb") as nothing:
            while waiting or running or starting:
                if waiting and not starting and len(running) < most:
                    run = waiting.popleft()
                    files = {n: tempfile.TemporaryFile() for n in (1, 2)}
                    starting = run, files, time.perf_counter()
                    entries = [f"{k}={v}" for k, v in {**environment, **run.environment}.items()]
                    self._send([*head, run.script, str(len(run.arguments)), *run.arguments, *entries],
                               [nothing.fileno(), *(f.fileno() for f in files.values())])
                line = self._line()
                if not line:  # it was killed: what it ran is lost with it
                    with contextlib.suppress(subprocess.TimeoutExpired):
                        self.process.wait(5)
                    sys.stderr.write(os.pread(self.printed.fileno(), 1 << 16, 0).decode(errors="replace"))
                    for run, files, since in [*running.values(), *([starting] if starting else [])]:
                        ended(self._over(run, files, since, -signal.SIGKILL))
                    for run in waiting:
                        run.status = -signal.SIGKILL
                        ended(run)
                    return
                if line[0] == "started":
                    running[line[1]], starting = starting, None
                else:
                    run, files, since = running.pop(line[1])
                    ended(self._over(run, files, since, os.waitstatus_to_exitcode(int(line[2]))))

    @staticmethod
    def _over(run: Run, files: dict, since: float, status: int) -> Run:
        run.status, run.seconds = status, time.perf_counter() - since
        for n, f in files.items():  # files, not pipes: one that the script's own child still holds has no end
            f.seek(0)
            run.said[n] = f.read()
            f.close()
        return run

    def _send(self, strings: list[str], descriptors: list[int]) -> None:
        """spare.py's message."""
        body = b"".join(os.fsencode(s) + b"\0" for s in strings)
        message = len(body).to_bytes(8, "little") + body
        with contextlib.suppress(BrokenPipeError, ConnectionResetError):  # the next line says that it is gone
            sent = socket.send_fds(self.channel, [message], descriptors)
            self.channel.sendall(message[sent:])
