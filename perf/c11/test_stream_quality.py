"""Stream both sides through K4 without losing the incoming edge at a window boundary."""
from fractions import Fraction
import hashlib
from io import BytesIO
import json
import subprocess
import sys

import pytest

from perf.c11 import paired_clip, suite


@pytest.fixture(autouse=True)
def needs_comparator():
    if not (suite.BIN/"pld-compare").exists():
        pytest.skip("needs release pld-compare with --quality-detail")


class Fragmented:
    """A forward-only reader; pipe writes need not end on a picture boundary."""
    def __init__(self, raw):
        self.data = BytesIO(raw)

    def read(self, size):
        assert 0 < size <= 12
        return self.data.read(min(size, 5))


def compare(a, b, out, *, source_pts=range(7), decoded_pts=range(7), extent=(4, 2), budget=36):
    def seconds(positions):
        return (Fraction(i, 30) for i in positions)
    return paired_clip.compare_streams(Fragmented(a), Fragmented(b), extent, [30, 1], 7,
                                       seconds(source_pts), seconds(decoded_pts), None, out, budget=budget)


def test_forward_only_windows_preserve_the_full_difference_and_read_each_byte_once(tmp_path):
    a = bytes(7*12)
    # First new position in the middle window, then a recovery. The third
    # window must run even after the second fails its K4 profile.
    b = a[:36] + b"\xff" + a[37:]
    source, decoded = tmp_path/"a", tmp_path/"b"
    source.write_bytes(a)
    decoded.write_bytes(b)
    full = paired_clip.compare(source, decoded, [4, 2], [30, 1], [Fraction(i, 30) for i in range(7)],
                               None, tmp_path/"whole", budget=84)
    out = tmp_path/"parts"
    streamed = compare(a, b, out)
    assert streamed["metrics"] == full["metrics"]
    assert streamed["metrics"]["temporal"]["held_drift_positions"] == [3, 4]
    assert streamed["metrics"]["planes"]["Y"]["peak_position"] == 3
    assert streamed["metrics"]["k4_pass"] is None
    assert not streamed["all_windows_pass"]
    assert streamed["source_sha256"] == hashlib.sha256(a).hexdigest()
    assert streamed["decoded_nv12_sha256"] == hashlib.sha256(b).hexdigest()
    assert streamed["pictures"] == full["pictures"] == [
        [hashlib.sha256(raw[i:i+12]).hexdigest() for raw in (a, b)] for i in range(0, 84, 12)]
    assert [(w["start"], w["end"], w["passed"]) for w in streamed["windows"]] == [
        (0, 3, True), (2, 5, False), (4, 7, True)]
    for w in streamed["windows"]:
        data = (out/f"{w['start']}.json").read_bytes()
        assert hashlib.sha256(data).hexdigest() == w["sha256"]
        assert json.loads(data)["pass"] == w["passed"]


@pytest.mark.parametrize("side", ["source", "decoded"])
def test_reject_missing_and_trailing_bytes_or_stamps_even_after_a_valid_prefix(tmp_path, side):
    raw = bytes(84)
    for i, broken in enumerate((raw[:-1], raw+b"!", raw+bytes(12))):
        pair = [raw, raw]
        pair[side == "decoded"] = broken
        with pytest.raises(ValueError):
            compare(*pair, tmp_path/f"bytes{i}")
    for i, stamps in enumerate((range(6), range(8), [0, 1, 2, 3, 4, 4, 6], range(1, 8))):
        with pytest.raises(ValueError):
            compare(raw, raw, tmp_path/f"pts{i}", **{side+"_pts": stamps})


def test_matching_wrong_clocks_or_ambiguous_frame_sizes_are_not_evidence(tmp_path):
    raw = bytes(84)
    with pytest.raises(ValueError):
        compare(raw, raw, tmp_path/"clock", source_pts=range(1, 8), decoded_pts=range(1, 8))
    for i, extent in enumerate(((1, 8), (0, 2), (-4, -2))):
        with pytest.raises(ValueError):
            compare(raw, raw, tmp_path/f"extent{i}", extent=extent)
    with pytest.raises(ValueError):
        compare(raw, raw, tmp_path/"budget", budget=23)


def test_chapter_cli_streams_ffv1_and_a_muxed_movie_across_a_cut(tmp_path):
    from perf.c11 import chapter, evidence
    from perf.c11.test_chapter import chapter_input

    manifest = chapter_input()
    for clip in [manifest["final"], *(s["render"] for s in manifest["scenes"])]:
        clip["size"] = [16, 16]
    plan = chapter.schedule(manifest)
    stride = 16*16*3//2
    original = bytes([16]*256 + [128]*128)*7
    damaged = bytearray(original)
    # Position 3 starts a new scene and is the first new picture in window 2.
    damaged[stride*3] = 235

    def encode(path, samples, rate=30):
        subprocess.run(["ffmpeg", "-v", "error", "-f", "rawvideo", "-pix_fmt", "nv12",
                        "-video_size", "16x16", "-framerate", str(rate), "-i", "pipe:0",
                        "-f", "lavfi", "-i", "anullsrc=r=24000:cl=mono:d=0.233333",
                        "-c:v", "ffv1", "-threads", "1", "-pix_fmt", "yuv420p", "-c:a", "pcm_s16le", path],
                       check=True, input=samples)

    source, movie, report = tmp_path/"source.nut", tmp_path/"movie.nut", tmp_path/"chapter.json"
    encode(source, original)
    encode(movie, damaged)
    checked = chapter.inspect_movie(plan, movie)
    receipt = dict(plan=plan, plan_sha256=evidence.digest(plan), movie=checked)
    report.write_text(json.dumps(receipt))

    def run(ref, clip, name):
        out = tmp_path/name
        proc = subprocess.run([sys.executable, "-B", "-m", "perf.c11.stream_quality", report, ref, clip,
                               out, "--window-bytes", str(3*stride)], cwd=suite.ROOT, capture_output=True)
        return proc, out/"summary.json"

    proc, summary = run(source, movie, "comparison")
    assert proc.returncode == 1 and summary.exists(), proc.stderr
    record = json.loads(summary.read_text())
    assert record["plan_sha256"] == receipt["plan_sha256"]
    assert record["movie_sha256"] == checked["movie_sha256"]
    assert record["source_sha256"] == hashlib.sha256(original).hexdigest()
    assert record["decoded_nv12_sha256"] == hashlib.sha256(damaged).hexdigest()
    assert record["metrics"]["temporal"]["held_drift_positions"] == [3, 4]
    assert record["metrics"]["planes"]["Y"]["peak_code"] == 219
    assert [window["passed"] for window in record["windows"]] == [True, False, True]

    lossless = tmp_path/"lossless.nut"
    encode(lossless, original)
    clean = chapter.inspect_movie(plan, lossless)
    report.write_text(json.dumps(dict(receipt, movie=clean)))
    proc, summary = run(source, lossless, "clean")
    assert proc.returncode == 0, proc.stderr
    assert json.loads(summary.read_bytes())["metrics"]["temporal"]["held_drift_positions"] == []

    # Same samples, but hashing a playlist does not cover its pictures.
    playlist = tmp_path/"indirect.nut"
    playlist.write_text("ffconcat version 1.0\nfile lossless.nut\n")
    proc, summary = run(playlist, lossless, "indirect")
    assert proc.returncode == 2 and not summary.exists()

    report.write_text(json.dumps(receipt))
    slower = tmp_path/"slower.nut"
    encode(slower, original, rate=25)
    for ref, clip, name in [(slower, movie, "bad-clock"), (movie, source, "wrong-movie")]:
        proc, summary = run(ref, clip, name)
        assert proc.returncode == 2 and not summary.exists()
    receipt["plan"]["target_positions"] -= 1
    report.write_text(json.dumps(receipt))
    proc, summary = run(source, movie, "wrong-plan")
    assert proc.returncode == 2 and not summary.exists()
