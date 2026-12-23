"""A number that follows time does not need a copy for scene.play."""

import subprocess
import sys

from .test_runner import needs_daemon, runtime  # noqa: F401


@needs_daemon
def test_a_real_readout_can_be_placed_from_the_play_end_or_followed_live(tmp_path, runtime):
    script = tmp_path / "clock.py"
    script.write_text("""import palladion as P

s = P.Scene(fps=30)
clock = P.DecimalNumber(P.expr.time(), value_range=(0, 4))
marker = P.Dot()
s.add(clock, marker)
left = clock.get_left()[0]
s.play(clock.animate.shift(P.RIGHT))
assert abs(clock.get_left()[0] - left - 1) < 1e-5 and abs(clock.width - P.DecimalNumber(1.).width) < 1e-5
s.play(marker.animate(run_time=0).next_to(clock, P.UP))
s.play(P.Add(P.Dot(clock.live.get_center() + P.DOWN)))
s.play(clock.animate.shift(P.RIGHT))
P.run(s)
""")
    p = subprocess.run([sys.executable, script, "--build", "--out", tmp_path / "out"],
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    assert (tmp_path / "out/clock.pldn").exists()
