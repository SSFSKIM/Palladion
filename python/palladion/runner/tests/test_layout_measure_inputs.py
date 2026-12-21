"""Static layout reads through the production daemon when what a read was measured from
changes (a text's em, the provider), and a number that follows a value given to a layout."""

import subprocess
import sys

from .test_runner import needs_daemon, runtime  # noqa: F401


def _build(tmp_path, source: str) -> subprocess.CompletedProcess:
    script = tmp_path / "scene.py"
    script.write_text(source)
    return subprocess.run([sys.executable, script, "--build", "--out", tmp_path / "result"],
                          capture_output=True, text=True)


@needs_daemon
def test_a_text_unwrapped_after_its_em_changed_reads_its_new_size_and_provider(tmp_path, runtime):
    p = _build(tmp_path, """import dataclasses
import palladion as P
from palladion.mobject import RecordedBoxes, using_measure_provider
t = P.Text("One two three four five six seven eight nine", key="words", font_size=24)
full = t.width
row = P.Flex(t, direction="column", width=2., align="stretch", key="row")
assert t.width < 2
t.node.style = dataclasses.replace(t.node.style, font_size=2 * t.node.style.font_size)
row.layout(width=None)
assert abs(t.width - 2 * full) < 1e-4, (t.width, full)
assert abs(row.width - t.width) < .2, (row.width, t.width)
u = P.Text("recorded first", key="u", font_size=24)
with using_measure_provider(RecordedBoxes(default=(0, 0, 100, 1))):
    assert u.width > 30
assert 1 < u.width < 5, u.width  # the daemon's provider answers again
scene = P.Scene(fps=30)
scene.add(row, u.next_to(row, P.DOWN))
scene.wait(.5)
P.run(scene)
""")
    assert p.returncode == 0, p.stderr


@needs_daemon
def test_a_following_number_in_a_flex_is_refused_at_the_build_and_its_remedy_builds(tmp_path, runtime):
    refused = _build(tmp_path, """import palladion as P
row = P.Flex(P.DecimalNumber(P.expr.time()), P.Square(side_length=1), key="row")
scene = P.Scene(fps=30)
scene.add(row)
scene.wait(.5)
P.run(scene)
""")
    assert refused.returncode != 0
    assert "follows a value" in refused.stderr and "Flex 'row'" in refused.stderr, refused.stderr
    assert "next_to" in refused.stderr and "in_flow=False" in refused.stderr
    assert not (tmp_path / "result" / "scene.pldn").exists()
    remedy = _build(tmp_path, """import palladion as P
number = P.DecimalNumber(P.expr.time())
row = P.Flex(P.Square(side_length=1), P.Square(side_length=.5), key="row")
number.next_to(row, P.RIGHT)
assert row.width == 1.5
scene = P.Scene(fps=30)
scene.add(row, number)
scene.wait(.5)
P.run(scene)
""")
    assert remedy.returncode == 0, remedy.stderr
    assert (tmp_path / "result" / "scene.pldn").is_file()
