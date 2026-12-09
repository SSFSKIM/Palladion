"""examples/tools/picks.py in a copy of its layout, over a stand-in `palladion` that records how
it was asked: the picks are made under the run's preset, at its size, from any working directory."""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
SCRIPT = ROOT / "examples" / "tools" / "picks.py"

# Records its argv and answers that the background is under every point.
STANDIN = """#!{python}
import json, sys
with open({log!r}, "a") as f:
    f.write(json.dumps(sys.argv[1:]) + "\\n")
print(json.dumps({{"picked": [{{"entity": 0}}]}}))
"""


def test_picks_follow_the_runs_preset_and_resolve_a_relative_run(tmp_path):
    (tmp_path / "examples" / "tools").mkdir(parents=True)
    script = tmp_path / "examples" / "tools" / "picks.py"
    script.write_text(SCRIPT.read_text())
    bin_dir = tmp_path / "build" / "release" / "bin"
    bin_dir.mkdir(parents=True)
    log = tmp_path / "calls.jsonl"
    (bin_dir / "palladion").write_text(STANDIN.format(python=sys.executable, log=str(log)))
    os.chmod(bin_dir / "palladion", 0o755)

    run = tmp_path / "work" / "run"
    run.mkdir(parents=True)
    (run / "scene.pldn").write_bytes(b"package")
    (run / "frames.json").write_text(json.dumps({"width": 640, "height": 360}))
    (run / "report.json").write_text(json.dumps({"preset": "master-1080p"}))
    picks = tmp_path / "picks.json"
    picks.write_text(json.dumps({"picks": [{"frame": 3, "at": [0.5, 0.25], "key": None}]}))

    p = subprocess.run([sys.executable, str(script), "run", str(picks)], cwd=tmp_path / "work",
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stdout + p.stderr
    [argv] = [json.loads(line) for line in log.read_text().splitlines()]
    assert argv[0] == "pick" and argv[1] == str(run / "scene.pldn"), argv
    assert argv[argv.index("--preset") + 1] == "master-1080p", argv
    assert argv[argv.index("--size") + 1] == "640x360" and argv[argv.index("--at") + 1] == "320,90", argv
    assert json.loads((run / "picks.json").read_text())["failures"] == []
