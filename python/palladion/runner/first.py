"""`--at`'s picture before the scene is built whole: the frame's own wire (`Scene.to_wire(at=...)`),
built and drawn by a copy of this process (`fork`), beside this one's whole build.

A copy, because an author's functions run while a scene is written: a random draw, a counter or
a print of the first would change the second. This process does what it would do without `--at`,
so the package, the errors and the warnings are the same, and each process still builds once.

The whole build then says whether the copy's picture was the frame (`Runner.frame_again`). A
failure in the copy, whatever it is, only leaves the picture to that build: `none` in the
report's `first_frame` says why."""

from __future__ import annotations

import gc
import json
import os
import select
import signal
import sys
import threading
import time
import warnings


class FirstFrame:
    def __init__(self, runner, scene, at, clients, draw):
        """Starts the copy, for the frame at `at` seconds. `clients` are the runners whose connections it may not share, and
        `draw(package)` draws the frame of a package the copy has built."""
        self.report, self._pid = {"jobs": []}, 0
        if threading.active_count() > 1:  # a copy has none of them, and the locks they held
            self.report["none"] = "the script has threads"
            return
        sys.stdout.flush()
        sys.stderr.flush()
        self._read, write = os.pipe()
        self._since = time.monotonic()
        try:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore")  # of a fork with threads: the libraries', which provide for it
                self._pid = os.fork()
        except OSError as e:
            os.close(self._read)
            os.close(write)
            self.report["none"] = str(e)
            return
        if self._pid:
            os.close(write)
            return
        try:
            self._copy(runner, scene, at, clients, draw)
            with os.fdopen(write, "w") as f:
                json.dump(self.report, f)
        finally:
            os._exit(0)  # none of the script's exit handlers, nor what it had yet to print

    def _copy(self, runner, scene, at, clients, draw) -> None:
        for s in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            signal.signal(s, signal.SIG_DFL)
        gc.disable()  # it ends soon, and a collection would write to every page it shares
        said, null = os.dup(2), os.open(os.devnull, os.O_WRONLY)
        os.dup2(null, 1)
        os.dup2(null, 2)  # the whole build says all there is to say but where the picture is
        sys.stdout = sys.stderr = open(os.devnull, "w")
        self._shared = [r.client for r in clients]  # kept, not closed: they are the other process's
        for r in clients:
            r.client = None
        runner.report = self.report
        self.report["client"] = []
        package = runner.out / f".{runner.stem}.{os.getpid()}.frame.pldn"
        warnings.simplefilter("ignore")
        t0 = time.perf_counter()
        try:
            wire = scene.to_wire(for_build=True, at=at)
            self.report["builder_seconds"] = round(time.perf_counter() - t0, 4)
            if runner.build(wire, package, show=False):
                sys.stderr = os.fdopen(said, "w", buffering=1)
                draw(package)
            else:
                self.report["none"] = "the build refused its package"
        except Exception as e:  # noqa: BLE001 - the whole build meets it too, or it is this one's alone
            self.report["none"] = f"{type(e).__name__}: {e}"
        finally:
            package.unlink(missing_ok=True)

    def result(self) -> dict:
        """The copy's report, once it is over. It has less to do than this process, so one that
        takes as long again as this one took is stopped."""
        if not self._pid:
            return self.report
        got, end = b"", time.monotonic() + max(1., time.monotonic() - self._since)
        while (left := end - time.monotonic()) > 0 and select.select([self._read], [], [], left)[0]:
            part = os.read(self._read, 1 << 16)
            if not part:
                break
            got += part
        else:
            os.kill(self._pid, signal.SIGKILL)
        os.close(self._read)
        _, status = os.waitpid(self._pid, 0)
        self._pid = 0
        try:
            self.report = json.loads(got)
        except ValueError:
            self.report["none"] = "it was stopped, having taken too long" if status == signal.SIGKILL else \
                f"its process ended with wait status {status}"
        return self.report
