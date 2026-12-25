"""The SDK imports from the source tree, beside C6's materializer once it lands."""

import importlib
import importlib.util

import pytest


@pytest.mark.parametrize("name", ["palladion", "palladion.ir", "palladion.expr", "palladion.core", "palladion.client"])
def test_sdk_packages_import(name):
    assert importlib.import_module(name).__doc__


def test_materializer_formats_importable_side_by_side():
    if importlib.util.find_spec("palladion_materializer") is None:
        pytest.skip("C6's palladion_materializer is not on this tree yet")
    importlib.import_module("palladion_materializer.formats")


def test_importing_the_sdk_loads_no_build_time_tooling():
    """`import palladion` defers what only a later step uses: expr's C-library value rules
    (ctypes.util, which brings subprocess and shutil) bind at the first op that needs one, and
    ir.diagnostics' command line (argparse) at its tool's main. In a fresh process, since this
    one has loaded both."""
    import subprocess
    import sys

    code = "import sys, palladion; print(' '.join(m for m in ('ctypes.util', 'argparse') if m in sys.modules))"
    out = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, check=True).stdout.split()
    assert out == []


def test_the_c_library_rules_bind_at_first_use():
    """A constant fold through a C-library op (pow, sin) gives the C library's value at its first
    use, and an op with no rule is still a KeyError."""
    import math

    from palladion import expr

    assert expr._EVAL[expr.Op.Pow](2.0, 10.0) == 1024.0
    assert expr._EVAL[expr.Op.Sin](math.pi / 2) == 1.0
    with pytest.raises(KeyError):
        expr._EVAL[-1]


def test_a_second_thread_waits_for_the_c_library_rules(monkeypatch):
    """Two threads asking for a C-library op at once both get it: the second waits while the
    first binds the rules, and never sees a table marked bound without them. A binding that
    fails is tried again at the next lookup."""
    import threading
    import time

    from palladion import expr

    real, entered, calls = expr._libm, threading.Event(), []

    def slow():
        calls.append(1)
        entered.set()
        time.sleep(0.2)  # the second lookup starts while this one binds
        return real()

    monkeypatch.setattr(expr, "_libm", slow)
    rules = expr._EvalRules()
    out = []
    first = threading.Thread(target=lambda: out.append(rules[expr.Op.Sin](0.0)))
    first.start()
    assert entered.wait(5)
    second = threading.Thread(target=lambda: out.append(rules[expr.Op.Cos](0.0)))
    second.start()
    first.join(5)
    second.join(5)
    assert sorted(out) == [0.0, 1.0] and calls == [1]

    def failing():
        raise OSError("no C library")

    monkeypatch.setattr(expr, "_libm", failing)
    broken = expr._EvalRules()
    with pytest.raises(OSError):
        broken[expr.Op.Sin]
    monkeypatch.setattr(expr, "_libm", real)
    assert broken[expr.Op.Sin](0.0) == 0.0


def test_the_public_surface_is_the_vocabulary_join_bound_to_each_subpackage():
    """In a fresh process: `palladion.__all__` is the join of the vocabulary's subpackages'
    `__all__`, in order, then `run`; and each name, read from the package or taken by
    `from palladion import *`, is the very object its subpackage binds. Deferring an import
    can neither drop a name nor rebind one, and no list of names needs keeping here."""
    import json
    import subprocess
    import sys

    code = r"""
import json, sys
import palladion
from palladion import vocabulary as v
subs = [sys.modules[f"palladion.{k[1:]}"] for k, names in vars(v).items()
        if k.startswith("_") and getattr(sys.modules.get(f"palladion.{k[1:]}"), "__all__", None) is names]
join = [n for m in subs for n in m.__all__]
star = {}
exec("from palladion import *", star)
rebound = [f"{m.__name__}.{n}" for m in subs for n in m.__all__
           if getattr(palladion, n) is not getattr(m, n) or star.get(n) is not getattr(m, n)]
print(json.dumps({"subpackages": len(subs), "names": len(join), "all_is_join": palladion.__all__ == [*join, "run"],
                  "rebound": rebound, "run": star.get("run") is palladion.run}))
"""
    out = json.loads(subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, check=True).stdout)
    assert out["subpackages"] >= 10 and out["names"] > 100, out  # the join found the vocabulary
    assert out["all_is_join"] and out["rebound"] == [] and out["run"], out


def test_the_scenes_time_is_named_by_the_package_and_hides_no_module():
    import palladion
    from palladion import expr

    assert palladion.time is expr.time and "time" not in palladion.__all__
