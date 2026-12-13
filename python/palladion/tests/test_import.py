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
