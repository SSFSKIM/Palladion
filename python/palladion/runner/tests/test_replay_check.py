"""The replay gate job's script (examples/tools/replay_check.py) takes only scenes of examples/:
the artifact directory it empties first is named from the scene, never from the argument."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
SCRIPT = ROOT / "examples" / "tools" / "replay_check.py"


def _run(tmp_path: Path, *scenes: str, cwd: Path = ROOT) -> subprocess.CompletedProcess:
    return subprocess.run([sys.executable, str(SCRIPT), "--out", str(tmp_path / "out"), *scenes], cwd=cwd,
                          capture_output=True, text=True)


def test_a_scene_outside_examples_is_refused_and_left_alone(tmp_path):
    decoy = tmp_path / "decoy"
    decoy.mkdir()
    (decoy / "scene.py").write_text("")
    for arg in (str(decoy), "../" + decoy.name, "examples/tools", "examples/../examples"):
        p = _run(tmp_path, arg, cwd=decoy if arg.startswith("..") else ROOT)
        assert p.returncode == 2, (arg, p.stderr)
        assert "examples/" in p.stderr, p.stderr
        assert (decoy / "scene.py").is_file(), f"{arg}: the scene's own directory was removed"
        assert not (tmp_path / "out").exists(), f"{arg}: a refused run wrote its output directory"


def test_a_scene_is_named_by_name_or_relative_path(monkeypatch):
    monkeypatch.chdir(ROOT)
    sys.path.insert(0, str(SCRIPT.parent))
    try:
        import replay_check
    finally:
        sys.path.remove(str(SCRIPT.parent))
    assert replay_check.scene_name("walking_skeleton") == "walking_skeleton"
    assert replay_check.scene_name("examples/walking_skeleton") == "walking_skeleton"
    assert replay_check.scene_name("examples/walking_skeleton/") == "walking_skeleton"


def test_an_output_inside_examples_is_refused_before_anything_is_emptied(tmp_path):
    # In a copy of the script's layout, so a regression empties a decoy and not the tree's scene.
    tools = tmp_path / "examples" / "tools"
    tools.mkdir(parents=True)
    (tools / SCRIPT.name).write_text(SCRIPT.read_text())
    (tools / "picks.py").write_text((SCRIPT.parent / "picks.py").read_text())  # which the script imports
    scene = tmp_path / "examples" / "walking_skeleton"
    scene.mkdir()
    (scene / "scene.py").write_text("")
    for out in ("examples", "examples/tools"):
        p = subprocess.run([sys.executable, str(tools / SCRIPT.name), "--out", out, "walking_skeleton"],
                           cwd=tmp_path, capture_output=True, text=True)
        assert p.returncode == 2 and "inside examples/" in p.stderr, (out, p.stderr)
        assert (scene / "scene.py").is_file(), f"--out {out}: the scene's own directory was emptied"


def test_only_a_directory_the_check_made_is_emptied(tmp_path):
    # An artifact directory with content and no marker (another checkout's examples/, say) is
    # refused and left intact; one holding the marker of an earlier run is the check's own.
    out = tmp_path / "out"
    theirs = out / "walking_skeleton"
    theirs.mkdir(parents=True)
    (theirs / "scene.py").write_text("keep me")
    p = _run(tmp_path, "walking_skeleton")
    assert p.returncode == 2 and "nothing was deleted" in p.stderr, p.stderr
    assert (theirs / "scene.py").read_text() == "keep me"
    sys.path.insert(0, str(SCRIPT.parent))
    try:
        import replay_check
    finally:
        sys.path.remove(str(SCRIPT.parent))
    (theirs / replay_check.MARKER).write_text("")
    replay_check.claim(theirs)
    assert sorted(x.name for x in theirs.iterdir()) == [replay_check.MARKER]


def _module():
    sys.path.insert(0, str(SCRIPT.parent))
    try:
        import replay_check
    finally:
        sys.path.remove(str(SCRIPT.parent))
    return replay_check


def _pass(root: Path, frame_bytes: bytes) -> None:
    (root / "frames").mkdir(parents=True)
    (root / "frames" / "0.rgba").write_bytes(frame_bytes)
    (root / "frames" / "1.rgba.tmp.4242").write_bytes(frame_bytes)  # a write a dying daemon left
    (root / "daemon.core").write_bytes(frame_bytes)
    (root / "frames.json").write_text('{"frames": [{"frame": 0, "file": "frames/0.rgba"}]}')
    (root / "scene.pldn").write_bytes(b"package")
    (root / "scene.sheet.png").write_bytes(b"png")


def test_the_artifacts_keep_manifests_and_not_raw_frames(tmp_path):
    # The gate fetches the artifacts from every host: raw frames stay in the scratch directory.
    rc = _module()
    scratch, dest = tmp_path / "scratch", tmp_path / "out" / "walking_skeleton"
    _pass(scratch / "run", b"\0" * 4096)
    _pass(scratch / "replay", b"\0" * 4096)
    rc.keep(scratch, dest, {"scene": "walking_skeleton", "failures": []})
    kept = sorted(str(p.relative_to(dest)) for p in dest.rglob("*") if p.is_file())
    assert kept == [f"{part}/{name}" for part in ("replay", "run")
                    for name in ("frames.json", "scene.pldn", "scene.sheet.png")], kept
    assert rc.artifact_bytes(tmp_path / "out") < 4096  # the two passes' frames are 8192


def test_a_failure_keeps_the_first_differing_frame_pair(tmp_path):
    rc = _module()
    scratch, dest = tmp_path / "scratch", tmp_path / "out" / "walking_skeleton"
    _pass(scratch / "run", b"\0" * 16)
    _pass(scratch / "replay", b"\1" * 16)
    rc.keep(scratch, dest, {"scene": "walking_skeleton", "failures": ["frame 0's bytes differ"],
                            "first_differing": {"frame": 0, "run": "frames/0.rgba", "replay": "frames/0.rgba"}})
    assert (dest / "differing" / "run-0.rgba").read_bytes() == b"\0" * 16
    assert (dest / "differing" / "replay-0.rgba").read_bytes() == b"\1" * 16
    assert not list(dest.glob("r*/frames/*.rgba"))


def test_keep_compresses_the_contact_sheet_without_changing_its_pixels(tmp_path):
    import struct
    import zlib

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    # The daemon stores unfiltered RGB scanlines in a single uncompressed IDAT.
    header = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 256, 128, 8, 2, 0, 0, 0))
    rows = b"".join(b"\0" + bytes((y, 127, 255 - y)) * 256 for y in range(128))
    end = chunk(b"IEND", b"")
    original = header + chunk(b"IDAT", zlib.compress(rows, 0)) + end
    source = tmp_path / "run" / "scene.sheet.png"
    source.parent.mkdir()
    source.write_bytes(original)
    rc = _module()
    dest = tmp_path / "kept"
    rc.keep(tmp_path, dest, {})
    kept = dest / "run" / source.name
    png = kept.read_bytes()
    assert source.read_bytes() == original
    assert len(png) < len(rows) // 2
    packed = png[len(header) + 8:-4 - len(end)]
    assert png == header + chunk(b"IDAT", packed) + end
    assert zlib.decompress(packed) == rows

    # A failed run may leave a partial sheet. Keep the evidence as is.
    source.write_bytes(original[:-20])
    rc.keep(tmp_path, dest, {"failures": ["sheet interrupted"]})
    assert kept.read_bytes() == source.read_bytes()
