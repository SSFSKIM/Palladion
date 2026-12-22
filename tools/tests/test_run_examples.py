"""The `examples` gate job (tools/lib/run_examples.py), run in a copy of its layout over stand-in
scenes: the gate fetches its --out from every host, so raw frames stay in a scratch directory."""

import re
import subprocess
import sys
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[1] / "lib" / "run_examples.py"
MARKER = ".palladion-examples"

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
if os.environ.get("PLD_SHEET"):  # a sheet as the daemon writes one: one IDAT of stored deflate blocks
    import struct, zlib
    w, h = map(int, os.environ["PLD_SHEET"].split("x"))
    raw = b"".join(b"\0" + bytes((x * 7 + y) % 256 for x in range(w)) * 3 for y in range(h))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 0)) + chunk(b"IEND", b""))
    (out / "scene.sheet.png").write_bytes(png)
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
    assert sorted(f.name for f in (out / "one").iterdir()) == [MARKER, "frames.json", "report.json", "scene.pldn"]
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


def size(d: Path) -> int:
    return sum(f.stat().st_size for f in d.rglob("*") if f.is_file())


def test_artifacts_over_the_cap_fail_the_job_and_are_not_published(tmp_path):
    script = layout(tmp_path, "one\n")
    out = tmp_path / "out"
    p = run(script, out, tmp_path, PLD_PLDN_BYTES=str(65 * 2**20))
    assert p.returncode == 1 and "exceed the cap" in p.stdout, p.stdout
    assert size(out) < 2**20, "an over-cap selection reached --out, which the gate transfers"
    assert sorted(f.name for f in (out / "one").iterdir()) == [MARKER, "unpublished.json"]
    assert "scene.pldn" in (out / "one" / "unpublished.json").read_text()
    [kept] = list((tmp_path / "scratch").iterdir())
    assert (kept / "one" / "scene.pldn").stat().st_size == 65 * 2**20, "a failed job removed its scratch directory"


def test_what_out_already_holds_counts_against_the_cap(tmp_path):
    script = layout(tmp_path, "one\n")
    out = tmp_path / "out"
    (out / "other").mkdir(parents=True)
    (out / "other" / "big").write_bytes(b"\0" * (64 * 2**20 - 1024))
    p = run(script, out, tmp_path, PLD_PLDN_BYTES=str(4096))
    assert p.returncode == 1 and "exceed the cap" in p.stdout, p.stdout
    assert not (out / "one" / "scene.pldn").exists()


@pytest.mark.parametrize("where", ["examples", "examples/one", "."])
def test_an_out_overlapping_examples_is_refused_before_anything_runs(tmp_path, where):
    script = layout(tmp_path, "one\n")
    (tmp_path / "examples" / "one" / "picks.json").write_text('{"picks": []}')
    before = {f: f.read_bytes() for f in (tmp_path / "examples").rglob("*") if f.is_file()}
    p = run(script, tmp_path / where, tmp_path)
    assert p.returncode == 2 and "overlaps" in p.stdout, p.stdout
    assert {f: f.read_bytes() for f in (tmp_path / "examples").rglob("*") if f.is_file()} == before
    assert not list((tmp_path / "scratch").iterdir()), "a scene ran"


def test_a_scenes_directory_is_replaced_whole_and_only_when_the_job_made_it(tmp_path):
    script = layout(tmp_path, "one\n")
    out = tmp_path / "out"
    assert run(script, out, tmp_path).returncode == 0
    (out / "one" / "picks.json").write_text("{}")  # left by an earlier run
    p = run(script, out, tmp_path, PLD_EXIT="1")
    assert p.returncode == 1
    assert not (out / "one" / "picks.json").exists(), "an earlier run's file sat beside a new failure's report"

    foreign = tmp_path / "out2"
    (foreign / "one").mkdir(parents=True)
    (foreign / "one" / "notes.txt").write_text("mine")
    scratch_before = set((tmp_path / "scratch").iterdir())
    p = run(script, foreign, tmp_path)
    assert p.returncode == 2 and MARKER in p.stdout, p.stdout
    assert (foreign / "one" / "notes.txt").read_text() == "mine" and len(list((foreign / "one").iterdir())) == 1
    assert set((tmp_path / "scratch").iterdir()) == scratch_before, "a scene ran"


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


@pytest.mark.parametrize("entry", ["../old", "one/../../old", "/abs", "one/sub", ".."])
def test_a_malformed_listing_is_refused_before_any_artifact_is_touched(tmp_path, entry):
    script = layout(tmp_path, "one\n")
    out = tmp_path / "out"
    assert run(script, out, tmp_path).returncode == 0
    before = sorted(f.name for f in (out / "one").iterdir())
    old = tmp_path / "old"  # what `--out/../old` names, made to look like the job's own
    old.mkdir()
    (old / MARKER).write_text("")
    (old / "keep").write_text("mine")
    (tmp_path / "examples" / "SUPPORTED").write_text(f"one\n{entry}\n")
    p = run(script, out, tmp_path)
    assert p.returncode == 2 and "directly under examples/" in p.stdout, p.stdout
    assert sorted(f.name for f in (out / "one").iterdir()) == before
    assert (old / "keep").read_text() == "mine"


def test_two_entries_naming_one_directory_are_refused(tmp_path):
    script = layout(tmp_path, "one\nONE --size 64x36\n")
    p = run(script, tmp_path / "out", tmp_path)
    assert p.returncode == 2 and "listed twice" in p.stdout, p.stdout
    assert not (tmp_path / "out").exists()


def test_an_out_inside_examples_by_another_case_is_refused(tmp_path):
    script = layout(tmp_path, "one\n")
    if not (tmp_path / "EXAMPLES").exists():
        pytest.skip("a case-sensitive filesystem: EXAMPLES is another directory")
    p = run(script, tmp_path / "EXAMPLES" / "new", tmp_path)
    assert p.returncode == 2 and "overlaps" in p.stdout, p.stdout
    assert not (tmp_path / "examples" / "new").exists()
    assert not list((tmp_path / "scratch").iterdir()), "a scene ran"


def test_a_summary_that_would_not_fit_goes_to_the_log(tmp_path):
    script = layout(tmp_path, "one\n")
    out = tmp_path / "out"
    (out / "other").mkdir(parents=True)
    (out / "other" / "big").write_bytes(b"\0" * (64 * 2**20 - 200))
    p = run(script, out, tmp_path, PLD_PLDN_BYTES=str(4096))
    assert p.returncode == 1 and "exceed the cap" in p.stdout, p.stdout
    assert not (out / "one" / "unpublished.json").exists()
    assert "one: unpublished" in p.stdout and '"scene.pldn": 4096' in p.stdout, p.stdout
    assert size(out) <= 64 * 2**20


def test_a_daemon_sheet_is_packed_before_the_cap_and_keeps_its_pixels(tmp_path):
    """A daemon sheet is stored, not compressed (about 4.8 MB at the examples' size), and the 17
    scenes of the thirty-eighth landing kept 85 MiB, over the cap: the job packs each sheet in
    scratch, so what --out holds is measured packed, with the same scanlines."""
    import zlib
    script = layout(tmp_path, "one\n")
    out = tmp_path / "out"
    p = run(script, out, tmp_path, PLD_SHEET="2400x1200", PLD_PLDN_BYTES=str(60 * 2**20))
    assert p.returncode == 0, p.stdout + p.stderr  # 60 MiB + an 8.6 MB stored sheet is over 64 MiB
    sheet = (out / "one" / "scene.sheet.png").read_bytes()
    assert len(sheet) < 2**20, len(sheet)
    head = 8 + 12 + 13
    n = int.from_bytes(sheet[head:head + 4], "big")
    pixels = zlib.decompress(sheet[head + 8:head + 8 + n])
    assert len(pixels) == 1200 * (1 + 2400 * 3) and pixels[1 + 15] == 15 * 7 % 256  # row 0's 16th byte, as the stand-in wrote it
