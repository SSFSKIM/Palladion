"""`--at`'s picture before the scene is built whole: the frame's own wire (`Scene.to_wire(at=...)`),
built and drawn by a copy of this process (`fork`), beside this one's whole build.

A copy, because an author's functions run while a scene is written: a random draw, a counter or
a print of the first would change the second. This process does what it would do without `--at`,
so the package, the errors and the warnings are the same, and each process still builds once.
The copy is made at the script's end, or as soon as its plays reach the frame (`early.py`).

The whole build then says whether the copy's picture was the frame (`Runner.frame_again`). A
failure in the copy, whatever it is, only leaves the picture to that build: `none` in the
report's `first_frame` says why."""

from __future__ import annotations

import atexit
import contextlib
import gc
import json
import os
import select
import signal
import sys
import threading
import time
import warnings

DRAWN_WITHIN = 60.  # seconds, once this process has nothing else to do: a copy that takes longer hangs


def _quiet():
    """Without the warning of a fork with threads: they are the libraries', which provide for it. Nothing where it is
    ignored anyway, as it is by default: a change of the filters has every warning shown once said once more."""
    first = next((f[0] for f in warnings.filters if f[1] is None and f[3] is None and not f[4]
                  and issubclass(DeprecationWarning, f[2])), "default")
    return contextlib.nullcontext() if first == "ignore" else warnings.catch_warnings(action="ignore")


class FirstFrame:
    def __init__(self, runner, to_wire, at, clients, draw, said):
        """Starts the copy, for the frame at `at` seconds, whose wire `to_wire(at=at)` gives. `clients`
        are the runners whose connections it may not share, and `draw(package)` draws the frame of a
        package the copy has built. `said` goes in the report."""
        self.report, self._pid, self._got = {"jobs": [], **said}, 0, b""
        if threading.active_count() > 1:  # a copy has none of them, and the locks they held
            self.report["none"] = "the script has threads"
            return
        sys.stdout.flush()
        sys.stderr.flush()
        self._since, fds = time.monotonic(), []
        try:
            fds += os.pipe()  # the copy's report
            fds += os.pipe()  # held open by this process alone, for the copy to see it go
            with _quiet():
                self._pid = os.fork()
        except OSError as e:
            for fd in fds:
                os.close(fd)
            self.report["none"] = str(e)
            return
        self._read, write, alive, self._alive = fds
        if self._pid:
            os.close(write)
            os.close(alive)
            self._package = self._path(runner, self._pid)
            return
        try:
            os.close(self._read)
            os.close(self._alive)
            self._copy(runner, to_wire, at, clients, draw, alive, write)
            with os.fdopen(write, "w") as f:
                json.dump(self.report, f)
        finally:
            os._exit(0)  # none of the script's exit handlers, nor what it had yet to print

    @staticmethod
    def _path(runner, pid: int):
        # The daemon reads the scene's own name in it (cpp/daemon/jobs/src/frame_keys.h, scene_name).
        return runner.out / f".{runner.stem}.{pid}.frame.pldn"

    def _copy(self, runner, to_wire, at, clients, draw, alive: int, write: int) -> None:
        package = self._path(runner, os.getpid())

        def leave_with_the_other() -> None:
            os.read(alive, 1)  # nothing is written: it returns when the other process is gone
            package.unlink(missing_ok=True)
            os._exit(1)

        for s in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            signal.signal(s, signal.SIG_DFL)
        gc.disable()  # it ends soon, and a collection would write to every page it shares
        said, null = os.dup(2), os.open(os.devnull, os.O_WRONLY)
        os.dup2(null, 1)
        os.dup2(null, 2)  # the whole build says all there is to say but where the picture is
        sys.stdout = sys.stderr = open(os.devnull, "w")
        threading.Thread(target=leave_with_the_other, daemon=True).start()
        self._shared = [r.client for r in clients]  # kept, not closed: they are the other process's
        for r in clients:
            r.client = None
        runner.report = self.report
        self.report["client"] = []
        warnings.simplefilter("ignore")
        t0 = time.perf_counter()
        try:
            wire = to_wire(at=at)
            self.report["builder_seconds"] = round(time.perf_counter() - t0, 4)
            os.write(write, b" ")  # it asks the daemon for its picture from here on (`result`)
            if runner.build(wire, package, show=False, watched=False, drawn_here=True):
                sys.stderr = os.fdopen(said, "w", buffering=1)
                draw(package)
            else:
                self.report["none"] = "the build refused its package"
        except Exception as e:  # noqa: BLE001 - the whole build meets it too, or it is this one's alone
            self.report["none"] = f"{type(e).__name__}: {e}"
        finally:  # here: a script that ends before its run never asks for the result
            package.unlink(missing_ok=True)

    def failed(self) -> bool:
        """Whether it is known by now that the copy gives no picture."""
        if self._pid:
            poll = select.poll()
            poll.register(self._read, select.POLLIN | select.POLLHUP)
            if poll.poll(0):
                part = os.read(self._read, 1 << 16)
                self._got += part
                if not part or self._got.strip():
                    self.result()
        return not self._pid and "none" in self.report

    def stop(self) -> None:
        """Ends the copy, whose picture is another scene's than the one that is run."""
        if self._pid:
            self._kill()
            self.result()

    def _kill(self) -> None:
        with contextlib.suppress(ProcessLookupError):
            os.kill(self._pid, signal.SIGKILL)
        atexit.register(self._package.unlink, missing_ok=True)  # the daemon may be writing what it had asked for

    def result(self) -> dict:
        """The copy's report, once it is over. It has less to do than this process, so one that takes as long
        again to write its scene as this one took is stopped. One that waits for the daemon has `DRAWN_WITHIN`:
        this process would only ask for the same picture again, and wait as long."""
        if not self._pid:
            return self.report
        end, drawing = time.monotonic() + max(1., time.monotonic() - self._since), False
        stopped, status = False, None
        poll = select.poll()
        poll.register(self._read, select.POLLIN | select.POLLHUP)
        while True:
            if self._got and not drawing:
                drawing, end = True, time.monotonic() + DRAWN_WITHIN
            if not poll.poll(max(0., 1e3 * (end - time.monotonic()))):
                stopped = True
                self._kill()
                break
            part = os.read(self._read, 1 << 16)
            if not part:
                break
            self._got += part
        with contextlib.suppress(ChildProcessError):  # where the script ignores SIGCHLD, the system takes it
            _, status = os.waitpid(self._pid, 0)
        self._pid = 0
        os.close(self._read)
        os.close(self._alive)
        self._package.unlink(missing_ok=True)
        try:
            self.report = json.loads(self._got)
        except ValueError:
            self.report["none"] = "it was stopped, having taken too long" if stopped else \
                f"its process ended with wait status {status}"
        return self.report
