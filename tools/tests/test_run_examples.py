"""The `examples` gate job (tools/lib/run_examples.py), run in a copy of its layout over stand-in
scenes: the gate fetches its --out from every host, so raw frames stay in a scratch directory."""

import re
import subprocess
import sys
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "lib" / "run_examples.py"

# A stand-in scene.py: writes what a run writes (a report, a manifest, raw frames, a package of
# PLD_PLDN_BYTES bytes) to --out, records its arguments, and exits PLD_EXIT.
SCENE = r'''
import json, os, sys
from pathlib import Path
out = Path(sys.argv[sys.argv.index("--out") + 1])
(out / "frames").mkdir(parents=True)
(out / "frames" / "000000.rgba").write_bytes(b"\0" * 4096)
(out / "frames.json").write_text("{}")
(out / "report.json").write_text(json.dumps({"argv": sys.argv[1:]}))
(out / "scene.pldn").write_bytes(b"\0" * int(os.environ.get("PLD_PLDN_BYTES", "16")))
sys.exit(int(os.environ.get("PLD_EXIT", "0")))
'''


def layout(tmp_path: Path, supported: str) -> Path:
    (tmp_path / "tools" / "lib").mkdir(parents=True)
    script = tmp_path / "tools" / "lib" / SCRIPT.name
    script.write_text(SCRIPT.read_text())
    (tmp_path / "examples" / "one").mkdir(parents=True)
    (tmp_path / "examples" / "one" / "scene.py").write_text(SCENE)
    (tmp_path / "examples" / "SUPPORTED").write_text(supported)
    return script


def run(script: Path, out: Path, tmp_path: Path, **env: str) -> subprocess.CompletedProcess:
    scratch = tmp_path / "scratch"
    scratch.mkdir(exist_ok=True)
    return subprocess.run([sys.executable, str(script), "--preset", "preview", "--out", str(out)], capture_output=True,
                          text=True, env={"PATH": "/usr/bin:/bin", "TMPDIR": str(scratch), **env})


def test_a_pass_keeps_the_reports_and_no_raw_frame(tmp_path):
    script = layout(tmp_path, "# a comment\none --size 64x36  # its flags\n")
    out = tmp_path / "out"
    p = run(script, out, tmp_path)
    assert p.returncode == 0, p.stdout + p.stderr
    assert sorted(f.name for f in (out / "one").iterdir()) == ["frames.json", "report.json", "scene.pldn"]
    argv = (out / "one" / "report.json").read_text()
    assert '"--size", "64x36"' in argv and '"--all", "--preset", "preview"' in argv, argv
    assert not list((tmp_path / "scratch").iterdir()), "a passing job left its scratch directory"


def test_a_failure_keeps_the_scratch_directory_and_names_it_first(tmp_path):
    script = layout(tmp_path, "one\n")
    p = run(script, tmp_path / "out", tmp_path, PLD_EXIT="1")
    assert p.returncode == 1 and "FAILED one" in p.stdout, p.stdout
    named = re.search(r"examples: one: output in (\S+),", p.stdout)
    assert named and p.stdout.index(named.group(0)) < p.stdout.index("$ "), p.stdout
    assert (Path(named.group(1)) / "one" / "frames" / "000000.rgba").is_file()


def test_artifacts_over_the_cap_fail_the_job(tmp_path):
    script = layout(tmp_path, "one\n")
    p = run(script, tmp_path / "out", tmp_path, PLD_PLDN_BYTES=str(65 * 2**20))
    assert p.returncode == 1 and "exceed the cap" in p.stdout, p.stdout
    assert list((tmp_path / "scratch").iterdir()), "a failed job removed its scratch directory"


def test_a_scene_with_picks_has_them_checked_and_their_outcome_kept(tmp_path):
    # A stand-in for examples/tools/picks.py: writes the outcome into the run and exits PLD_PICKS_EXIT.
    script = layout(tmp_path, "one\n")
    (tmp_path / "examples" / "one" / "picks.json").write_text('{"picks": []}')
    (tmp_path / "examples" / "tools").mkdir()
    (tmp_path / "examples" / "tools" / "picks.py").write_text(
        "import os, sys\nfrom pathlib import Path\n"
        "(Path(sys.argv[1]) / 'picks.json').write_text('{\"checked\": true}')\n"
        "sys.exit(int(os.environ.get('PLD_PICKS_EXIT', '0')))\n")
    out = tmp_path / "out"
    assert run(script, out, tmp_path).returncode == 0
    assert (out / "one" / "picks.json").read_text() == '{"checked": true}'
    p = run(script, tmp_path / "out2", tmp_path, PLD_PICKS_EXIT="1")
    assert p.returncode == 1 and "FAILED one" in p.stdout, p.stdout
