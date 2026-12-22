"""A number that follows time does not need a copy for scene.play."""

import subprocess
import sys

from .test_runner import needs_daemon, runtime  # noqa: F401


@needs_daemon
def test_a_real_readout_can_be_placed_from_the_play_end_or_followed_live(tmp_path, runtime):
    script = tmp_path / "clock.py"
    script.write_text("""import palladion as P
from palladion.ir.diagnostics import DiagnosticError

s = P.Scene(fps=30)
clock = P.DecimalNumber(P.expr.time(), value_range=(0, 4))
marker = P.Dot()
s.add(clock, marker)
s.play(clock.animate.shift(P.RIGHT))
try:
    clock.get_center()
except DiagnosticError as e:
    assert e.code == "PLAY_READ_UNKNOWN" and ".live" in str(e) and "next_to" in str(e)
else:
    raise AssertionError("no independent end was available")
s.play(marker.animate(run_time=0).next_to(clock, P.UP))
s.play(P.Add(P.Dot(clock.live.get_center() + P.DOWN)))
s.play(clock.animate.shift(P.RIGHT))
P.run(s)
""")
    p = subprocess.run([sys.executable, script, "--build", "--out", tmp_path / "out"],
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    assert (tmp_path / "out/clock.pldn").exists()
