"""PRIVATE PROBE (edit-preview): spans on the clock the daemon's trace uses. Not for main."""
import os, sys, time
_PATH = os.environ.get("PALLADION_EDIT_TRACE")
_CLOCK = time.CLOCK_MONOTONIC_RAW if sys.platform == "darwin" else time.CLOCK_MONOTONIC
ROWS = []

def now():
    return time.clock_gettime_ns(_CLOCK)

def mark(name, a=None, b=None):
    if _PATH:
        t = now()
        ROWS.append((name, t if a is None else a, t if b is None else b))

class span:
    def __init__(self, name): self.name = name
    def __enter__(self): self.a = now()
    def __exit__(self, *e): mark(self.name, self.a, now())

def flush():
    if _PATH and ROWS:
        with open(_PATH, "a") as f:
            f.write("".join('{"s":"%s","a":%d,"b":%d,"n":-1}\n' % r for r in ROWS))
        ROWS.clear()
