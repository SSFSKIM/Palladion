"""`plain_reads` imports first in a fresh interpreter, alone and while another thread is
importing the package. pytest-xdist's controller rebuilds a worker's `PlainReadWarning` by
importing its module in the thread that receives from that worker, one thread per worker, so two
threads can import at once: one through the package's init, the other into `plain_reads` itself.
Its body must not wait on the package's init, which needs it (`edits`, `placement`)."""

from __future__ import annotations

import subprocess
import sys

# Thread "package" imports the package and is held just before `edits` loads, holding the
# package's import locks, until thread "controller" has begun `plain_reads` and had time to reach
# whatever lock its body waits on. Then both go on. Each prints any error it met.
_RACE = r"""
import importlib, importlib.machinery, sys, threading, time

begun = threading.Event()
errors = []


class HoldLoader:
    # Holds in `exec_module`, not in `find_spec`, which runs under the global import lock.
    def __init__(self, inner):
        self.inner = inner

    def create_module(self, spec):
        return self.inner.create_module(spec)

    def exec_module(self, module):
        begun.set()
        deadline = time.monotonic() + 20
        while "palladion.mobject.plain_reads" not in sys.modules and time.monotonic() < deadline:
            time.sleep(0.001)
        time.sleep(0.5)
        self.inner.exec_module(module)


class Hold:
    def find_spec(self, name, path=None, target=None):
        if name != "palladion.mobject.edits" or threading.current_thread().name != "package":
            return None
        spec = importlib.machinery.PathFinder.find_spec(name, path, target)
        spec.loader = HoldLoader(spec.loader)
        return spec


sys.meta_path.insert(0, Hold())


def package():
    try:
        importlib.import_module("palladion")
    except BaseException as e:
        errors.append(f"package: {e!r}")


def controller():
    begun.wait(60)
    try:
        getattr(importlib.import_module("palladion.mobject.plain_reads"), "PlainReadWarning")
    except BaseException as e:
        errors.append(f"controller: {e!r}")


threads = [threading.Thread(target=package, name="package"), threading.Thread(target=controller, name="controller")]
for t in threads:
    t.start()
for t in threads:
    t.join(120)
if any(t.is_alive() for t in threads):
    errors.append("an import never finished")
import palladion.mobject.edits as edits, palladion.mobject.plain_reads as pr
if edits.SEQ is not pr.SEQ:
    errors.append("edits and plain_reads count with different sequences")
print("\n".join(errors) or "ok")
sys.exit(1 if errors else 0)
"""

_ALONE = r"""
import importlib
mod = importlib.import_module("palladion.mobject.plain_reads")
w = getattr(mod, "PlainReadWarning")(mod.CODE, "a read")
assert isinstance(w, UserWarning) and w.code == mod.CODE, w
import palladion
print("ok")
"""


def _run(script: str) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, "-c", script], capture_output=True, text=True, timeout=300)


def test_plain_reads_imports_first_in_a_fresh_interpreter():
    r = _run(_ALONE)
    assert r.returncode == 0 and r.stdout.strip() == "ok", r.stdout + r.stderr


def test_plain_reads_imports_while_another_thread_imports_the_package():
    r = _run(_RACE)
    assert r.returncode == 0 and r.stdout.strip() == "ok", r.stdout + r.stderr
