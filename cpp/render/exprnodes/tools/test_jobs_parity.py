"""The calibration's rehearsal job rehearses the real one: n4-expr-calibrate-rehearsal (ci/jobs.d/n4-2d.toml) differs
from n4-expr-calibrate in nothing but `PLD_REHEARSAL=1 ` at the head of its run line."""
import tomllib
from pathlib import Path

JOBS = Path(__file__).resolve().parents[4] / "ci" / "jobs.d" / "n4-2d.toml"
TOKEN = "PLD_REHEARSAL=1 "


def _only(jobs, name):
    found = [j for j in jobs if j["name"] == name]
    assert len(found) == 1, f"{name}: {len(found)} definitions in {JOBS.name}"
    return found[0]


def test_the_rehearsal_differs_from_the_calibration_only_by_its_flag():
    jobs = tomllib.loads(JOBS.read_text())["job"]
    real = _only(jobs, "n4-expr-calibrate")
    rehearsal = dict(_only(jobs, "n4-expr-calibrate-rehearsal"))
    assert rehearsal["run"].startswith(TOKEN), rehearsal["run"]
    assert TOKEN not in real["run"], real["run"]
    rehearsal["run"] = rehearsal["run"][len(TOKEN):]
    rehearsal["name"] = real["name"]
    assert rehearsal == real
