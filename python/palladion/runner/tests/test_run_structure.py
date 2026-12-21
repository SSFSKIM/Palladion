"""Typeset handles whose glyphs a script reads through `palladion.run` with no provider set
by hand: the default measure provider (the daemon's) answers their structure, so a part, a
letter and a number declare their glyphs and the scene builds (C3 AD9; C1 K3.g).

The scene's daemon runs under test_runner's `runtime` directory, a short path under /tmp:
under pytest's own `tmp_path` the daemon's socket path passes the platform's limit on a
Unix socket's path (107 bytes on Linux), and the run fails before it measures anything."""

from __future__ import annotations

import json
import os
import subprocess
import sys

import pytest

from palladion import runner
from palladion.client import default_daemon

from .test_runner import needs_daemon, runtime  # noqa: F401 (fixture)

SCRIPT = """\
import palladion
from palladion.timeline import Scene, Sequential

number = palladion.DecimalNumber({value})
part = palladion.MathTex("a", "+", "b^2")[2]
letter = palladion.Text("office hours")[1]
s = Scene(fps=30)
s.timeline = Sequential(palladion.FadeIn(number), palladion.FadeIn(part), palladion.FadeIn(letter))
palladion.run(s)
"""


@needs_daemon
@pytest.mark.parametrize("value", [
    "3.14",
    # A readout remains valid if an edit removes the last animation of its
    # tracker: the hidden range mark now has a constant empty glyph choice.
    "palladion.ValueTracker(1.0).get_value(), num_decimal_places=2, value_range=(0, 4)",
])
def test_a_number_a_part_and_a_letter_build_through_run_with_the_default_provider(tmp_path, runtime, value) -> None:  # noqa: F811
    (tmp_path / "scene.py").write_text(SCRIPT.format(value=value))
    # The daemon as this process resolves it (a relative PALLADION_DAEMON would be read from the
    # script's directory), and a bound on the scene so the fixture's teardown stops the daemon
    # even if a reply never comes.
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_DAEMON": str(default_daemon().resolve())}
    p = subprocess.run([sys.executable, "scene.py"], cwd=tmp_path, capture_output=True, text=True, env=env,
                       stdin=subprocess.DEVNULL, timeout=600)
    assert p.returncode == runner.EXIT_OK, p.stderr
    report = json.loads((tmp_path / "scene.out" / "report.json").read_text())
    # The import-time default provider answered (its client started the daemon), not one set by hand.
    assert any(line.startswith("measure provider: started palladiond") for line in report["client"]), report
