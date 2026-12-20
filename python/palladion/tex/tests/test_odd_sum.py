"""A checked-in TeX page drives layout on machines without a TeX installation."""

from pathlib import Path
import runpy

import numpy as np
import pytest

from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.tex import tex_lock


@pytest.mark.parametrize("n,size", [(5, 54), (4, 46), (6, 100)])
def test_the_odd_layers_make_squares_and_the_rule_fits_the_locked_ink(n, size, monkeypatch, release, pld_ir, tmp_path):
    script = Path(__file__).resolve().parents[4] / "examples/odd_sum/scene.py"
    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("a warm build asked for TeX"))
    scene = runpy.run_path(str(script))["build"](n=n, size=size)
    ev = _run(scene, tmp_path, pld_ir, script=script)
    previous = set()
    for k in range(1, n+1):
        _, end = ev.spans[f"layer{k}"]
        shown = set()
        for i in range(n):
            for j in range(n):
                key = f"cell{i}_{j}"
                if ev.visible(key, end) and ev.style(key, end)[3] > .99:
                    shown.add((i, j))
        assert len(shown - previous) == 2*k - 1
        assert shown == {(i, j) for i in range(k) for j in range(k)}
        previous = shown

    f = len(ev.frames) - 1
    parent = next(i for i, node in enumerate(ev.nodes) if node.get("key") == "identity")
    paths = []
    for leaf in ev.nodes:
        if leaf["parent"] == parent:
            path = str(leaf["id"])
            ev.ids[path] = path
            assert ev.visible(path, f)
            paths.append(ev.points(path, f))
    ink = np.concatenate(paths)
    rule = ev.points("rule", f)
    np.testing.assert_allclose([rule[:, 0].min(), rule[:, 0].max()],
                               [ink[:, 0].min(), ink[:, 0].max()], atol=.01)
    assert ink[:, 1].min() - rule[:, 1].max() >= .23
