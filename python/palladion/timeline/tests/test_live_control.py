"""Writing a control replaces its initial binding; presentation is a separate channel."""

import json
import subprocess

import pytest

from palladion import Scene, Sequential, ValueTracker, Wait
from palladion.rate import linear


@pytest.mark.parametrize("duration", [0., .5])
@pytest.mark.parametrize("shift", [0, .3])
def test_directed_tracker_assignment_persists_at_the_solved_cut(pld_ir, duration, shift):
    s = Scene(fps=10)
    source = ValueTracker(0., key="source")
    saved = ValueTracker(source.value, key="saved")
    s.add(source, saved)
    s.timeline = Sequential(
        *([Wait(shift)] if shift else []),
        source.animate(run_time=1, rate_func=linear).set_value(4.),
        saved.animate(run_time=duration, rate_func=linear).set_value(source.value + duration * 2),
        source.animate(run_time=1, rate_func=linear).set_value(-2.),
        saved.animate(run_time=1, rate_func=linear).increment_value(2.),
        Wait(.2))
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    package = built.args[-1]
    dump = json.loads(subprocess.check_output([pld_ir.exe, "dump", package]))
    ident = next(str(n["id"]) for n in dump["composition"]["nodes"] if n.get("key") == "saved")

    def at(frame):
        f = frame + round(10 * shift)
        data = subprocess.check_output([pld_ir.exe, "evaluate", package, "--frames", f"{f}:{f+1}"])
        return float.fromhex(json.loads(data)["nodes"][ident]["properties"]["value"][0])

    # Cold seek into a later relative edit must use the snapshot, not the
    # current source value. Before the cut the original live link still holds.
    end = 10 + round(10 * duration)
    target = 4. + duration * 2
    assert at(end + 15) == pytest.approx(target + 1.)
    assert at(5) == pytest.approx(2.)
    assert at(end) == pytest.approx(target)
    assert at(end + 9) == pytest.approx(target)
    assert at(end + 20) == pytest.approx(target + 2.)
