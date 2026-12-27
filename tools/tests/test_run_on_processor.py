"""cpp/gpu/testkit/run_on_processor.py: every case is a process of its own, and one that fails, dies or takes too long is
named and doesn't end the others. A stand-in build: its ctest and its suite are scripts."""
import json
import os
import subprocess
import sys
from pathlib import Path

TOOL = Path(__file__).resolve().parents[2] / "cpp/gpu/testkit/run_on_processor.py"

SUITE = '''#!{python}
import os, sys, time
if "--gtest_list_tests" in sys.argv:
    print("Running main() from x.cc\\nRays.\\n  Meet\\n  Miss\\n  Hang\\n  Fault\\n  DISABLED_Slow\\nForms/Of.\\n  Each/0  # GetParam() = 1\\nFormulaPlaceGpu.\\n  BothEvaluatorsAnswerWithTheFormulasPlaceAndSlopes")
    sys.exit(0)
case = sys.argv[-1].removeprefix("--gtest_filter=")
assert os.environ["PALLADION_GPU_EXECUTOR"] == "lavapipe" and os.environ["PALLADION_GPU_SHARE_MEMORY"] == "1" and os.environ["OWN"] == "a=b"
if case == "Rays.Miss" or case.startswith("Formula"): sys.exit(1)
if case == "Rays.Meet" and os.environ.get("PALLADION_GPU_FILL_LIVES") not in (None, "0xDEADBEEF"): sys.exit(1)
if case == "Rays.Hang": time.sleep(60)
if case == "Rays.Fault": os.abort()
if case == "Forms/Of.Each/0": print("[  SKIPPED ] 1 test, listed below:")
'''


def run(tmp_path, *more):
    build = tmp_path / "bin"
    build.mkdir(parents=True)
    suite, ctest, icd = build / "suite", build / "ctest", build / "icd.json"
    suite.write_text(SUITE.format(python=sys.executable))
    tests = [{"name": "pld_rays_gpu_test", "command": [str(suite)], "properties": [{"name": "ENVIRONMENT", "value": ["OWN=a=b", "PALLADION_GPU_EXECUTOR=vulkan"]}]}, {"name": "not built"}]
    ctest.write_text(f"#!{sys.executable}\nprint({json.dumps(json.dumps({'tests': tests}))})\n")
    icd.write_text("{}")
    for x in (suite, ctest):
        x.chmod(0o755)
    (tmp_path / "deps/linux-x86_64/pkgs/vulkan-sdk-1").mkdir(parents=True)
    env = {**os.environ, "PATH": f"{build}:{os.environ['PATH']}", "PALLADION_LAVAPIPE_ICD": str(icd), "PALLADION_DEPS": str(tmp_path / "deps")}
    return subprocess.run([sys.executable, TOOL, "--out", tmp_path / "logs", "--jobs", "4", "--each", "3", *more], env=env, capture_output=True, text=True)


def test_each_case_is_judged_by_itself(tmp_path):
    r = run(tmp_path)
    assert r.returncode == 1, r.stderr
    assert "6 cases" in r.stdout and "3 of 6 well" in r.stdout
    assert "failed: pld_rays_gpu_test Rays.Miss" in r.stdout
    assert "too long: pld_rays_gpu_test Rays.Hang" in r.stdout
    assert "died of signal 6: pld_rays_gpu_test Rays.Fault" in r.stdout
    assert "1 died of signal 6, 1 failed, 1 known to fail, 1 ok, 1 skipped, 1 too long" in r.stdout


def test_the_cases_asked_for_alone(tmp_path):
    r = run(tmp_path, "-T", "Meet|Of")
    assert r.returncode == 0, r.stdout + r.stderr
    assert "2 of 2 well" in r.stdout


def test_a_fill_reaches_the_cases(tmp_path):
    assert run(tmp_path, "-T", "Meet", "--fill").returncode == 0
    assert "failed: pld_rays_gpu_test Rays.Meet" in run(tmp_path / "other", "-T", "Meet", "--fill", "7").stdout


def test_a_case_nobody_has_is_no_success(tmp_path):
    assert run(tmp_path, "-T", "Nothing").returncode != 0
