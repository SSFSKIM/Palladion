"""Whole runs with the SDK's compiled parts (the wire writer, `palladion.ir.builder`, and the expression nodes,
`palladion.expr._nodes`) and with their Python twins: every example of examples/SUPPORTED, scripts with updaters, and scripts that fail, each
run as an author runs it. The package, the exit status and what is printed are the same."""

import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

from palladion.ir import builder as W

ROOT = Path(__file__).resolve().parents[4]
HEAD = "import palladion\nfrom palladion import *\n"
SCRIPTS = {
    "updater": """
s = Scene(fps=30)
a, b = Dot(key="a"), Dot(key="b")
b.add_updater(lambda m: m.next_to(a, UP))
s.add(a, b)
s.timeline = Sequential(a.animate(run_time=1.).shift(RIGHT * 2), Wait(.5))
palladion.run(s)
""",
    "updater_dt": """
s = Scene(fps=30)
a = Square(key="a")
a.add_updater(lambda m, dt: m.rotate(dt))
s.add(a)
s.timeline = Wait(1.)
palladion.run(s)
""",
    "name_error": "s = Scen(fps=30)\n",
    "exit_early": "import sys\nprint('hello')\nsys.exit(3)\n",
    "tex_error": """
s = Scene(fps=30)
s.add(MathTex(r"\\frac{a", key="t"))
s.timeline = Wait(1.)
palladion.run(s)
""",
    "diagnostic": """
s = Scene(fps=30)
x = ValueTracker(0.)
s.add(x)
s.timeline = x.animate(run_time=1.).set_value(2.)
float(x.value + palladion.expr.time())
palladion.run(s)
""",
}
EXAMPLES = [line.split("#")[0].split()[0] for listing in ("SUPPORTED", "SUPPORTED_VULKAN")
            for line in (ROOT / "examples" / listing).read_text().splitlines()
            if line.split("#")[0].strip()]


def run(script: Path, writer: str):
    out = script.parent / "out"
    env = {**os.environ, "PALLADION_WIRE_WRITER": writer, "PALLADION_EXPR_NODES": writer}
    p = subprocess.run([sys.executable, str(script), "--build", "--out", str(out)], cwd=script.parent, env=env,
                       capture_output=True, text=True, timeout=120)
    report = json.loads((out / "report.json").read_text()) if (out / "report.json").exists() else {"jobs": []}
    package = next((j.get("package_hash") for j in report["jobs"] if j["job"] == "build"), None)
    shutil.rmtree(out, ignore_errors=True)
    if package:
        assert report["wire_writer"]["writer"] == report["expression_nodes"]["nodes"] == writer
    told = re.sub(r"palladion: .*started palladiond.*\n", "", p.stderr)
    return package, p.returncode, p.stdout, re.sub(r"palladion: the script took .*\n(?: .*\n)*", "", told)  # said of a slow run only


@pytest.mark.parametrize("name", [*EXAMPLES, *SCRIPTS])
def test_a_run_is_the_same_with_either_writer(name, tmp_path):
    module, why = W._compiled(W.DIRECTORY)
    if module is None or not (ROOT / "build/release/bin/palladiond").exists():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(why or "no palladiond: build the release preset")
        pytest.skip(why or "no palladiond: build the release preset")
    if name in SCRIPTS:
        script = tmp_path / "scene.py"
        script.write_text(HEAD + SCRIPTS[name])
    else:  # a copy, its project file beside it: a run writes next to the script's output only
        shutil.copytree(ROOT / "examples" / name, tmp_path / name, ignore=shutil.ignore_patterns("__pycache__", "*.out"))
        if not (tmp_path / name / "palladion.json").exists():
            shutil.copyfile(ROOT / "examples" / "palladion.json", tmp_path / name / "palladion.json")
        script = tmp_path / name / "scene.py"
    python, compiled = run(script, "python"), run(script, "compiled")
    assert compiled == python
    if name not in ("name_error", "exit_early", "tex_error", "diagnostic"):
        assert python[0] or python[1] == 4, python  # 4: narration whose audio this machine does not hold
