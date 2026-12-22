"""Signals the daemon when a scene script's job starts, with the script itself run as an author
runs it (`python3 scene.py`): portability.py puts this directory on PYTHONPATH.

PLD_HOOK is `<job>:<signal>:<times>:<delay>`: at each of the first <times> starts of <job>,
after <delay> seconds, the daemon that runs it gets the signal. SIGSTOP at a start looks to the
client like a job that never returns; SIGKILL is a crash.
"""

import os
import signal
import time

if hook := os.environ.get("PLD_HOOK"):
    from palladion.client import Client

    wanted, name, times, delay = hook.split(":")
    left, call = [int(times)], Client.call

    def hooked(self, job, *args, **kwargs):
        def progress(what, ahead):
            if what == "started" and left[0]:
                left[0] -= 1
                time.sleep(float(delay))
                os.kill(self.pid, getattr(signal, name))

        self.progress = progress if job == wanted else None
        return call(self, job, *args, **kwargs)

    Client.call = hooked
