"""encode-check's reading of pld-compare (examples/tools/encode_check.py `judge`): a verdict is
exit 0 or 1 with a report that agrees and judges every decode-scene check exactly once; anything
else is an error of the gate, never a control that "bit". And its conversion of a frame to the
video's samples (`yuv420`), against values worked out by hand."""

from __future__ import annotations

import importlib.util
import json
import subprocess
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[4]
spec = importlib.util.spec_from_file_location("encode_check", ROOT / "examples" / "tools" / "encode_check.py")
EC = importlib.util.module_from_spec(spec)
spec.loader.exec_module(EC)


def _judge(monkeypatch, tmp_path, status: int, checks: list[dict], overall: bool | None = None):
    report = tmp_path / "r.json"

    def run(cmd, env=None):
        report.write_text(json.dumps({"pass": status == 0 if overall is None else overall, "checks": checks}))
        return subprocess.CompletedProcess(cmd, status, "", "")

    monkeypatch.setattr(EC, "run", run)
    p = tmp_path / "x"
    return EC.judge(p, p, 64, 36, p, p, report)


ALL = [{"check": n, "pass": True} for n in EC.DECODE_SCENE_CHECKS]


def test_a_full_report_is_a_verdict(monkeypatch, tmp_path):
    assert _judge(monkeypatch, tmp_path, 0, ALL) == (True, set())
    failing = [dict(c, **({"pass": False} if c["check"] == "timestamps exact" else {})) for c in ALL]
    assert _judge(monkeypatch, tmp_path, 1, failing) == (False, {"timestamps exact"})


@pytest.mark.parametrize("checks", [ALL[1:], ALL + ALL[:1], [dict(ALL[0], **{"pass": 1})] + ALL[1:]])
def test_a_report_that_skips_repeats_or_blurs_a_check_is_an_error(monkeypatch, tmp_path, checks):
    with pytest.raises(EC.CompareError):
        _judge(monkeypatch, tmp_path, 0, checks)


def test_a_comparator_crash_is_an_error_not_a_failed_comparison(monkeypatch, tmp_path):
    with pytest.raises(EC.CompareError):
        _judge(monkeypatch, tmp_path, 2, ALL)
    with pytest.raises(EC.CompareError):
        _judge(monkeypatch, tmp_path, -9, ALL)


WHITE, BLACK, RED, GREEN, BLUE = (255, 255, 255), (0, 0, 0), (255, 0, 0), (0, 255, 0), (0, 0, 255)


def _frame(*rows) -> np.ndarray:
    """RGBA8 of these colours. The alpha differs from pixel to pixel: no sample is made of it."""
    rgb = np.array(rows, np.uint8)
    alpha = np.arange(rgb.shape[0] * rgb.shape[1], dtype=np.uint8).reshape(*rgb.shape[:2], 1)
    return np.concatenate([rgb, alpha], -1)


# BT.709 in limited range: Y = 16 + 219 (.2126 R + .7152 G + .0722 B), Cb = 128 + 224 (B - Y) / 1.8556 and
# Cr = 128 + 224 (R - Y) / 1.5748, with R, G, B and the Y inside the brackets from 0 to 1.
@pytest.mark.parametrize("rgb, codes", [(WHITE, (235, 128, 128)), (BLACK, (16, 128, 128)), (RED, (63, 102, 240)),
                                        (GREEN, (173, 42, 26)), (BLUE, (32, 240, 118))])
def test_a_flat_colour_has_bt709s_limited_range_codes(rgb, codes):
    y, cb, cr = codes
    assert EC.yuv420(_frame([rgb] * 4, [rgb] * 4)) == bytes([y] * 8 + [cb, cr] * 2)


def test_chroma_is_the_mean_of_its_own_2x2_block():
    # Two blocks side by side: half red and half blue, then white. Luma stays each pixel's own.
    got = EC.yuv420(_frame([RED, BLUE, WHITE, WHITE], [BLUE, RED, WHITE, WHITE]))
    assert got == bytes([63, 32, 235, 235, 32, 63, 235, 235, 171, 179, 128, 128])


def test_ten_bits_are_four_times_the_scale_at_the_top_of_sixteen():
    got = np.frombuffer(EC.yuv420(_frame([RED, RED], [RED, RED]), 10), "<u2")
    assert (got == np.array([250, 250, 250, 250, 409, 960]) << 6).all() and len(got) == 6


def test_the_loops_chroma_of_ten_bits_is_sharpened_by_what_its_neighbours_have_more():
    line = _frame([RED, RED, WHITE, WHITE, RED, RED], [RED, RED, WHITE, WHITE, RED, RED])
    chroma = lambda by: (np.frombuffer(EC.yuv420(line, 10, by), "<u2")[12:] >> 6).tolist()  # noqa: E731
    assert chroma("present") == [409, 960, 512, 512, 409, 960]
    assert chroma("loop") == [397, 1016, 538, 400, 397, 1016]


def test_an_even_gradient_keeps_its_chroma_over_the_edge_of_a_square():
    ramp = _frame(*[[(4 * x, 0, 0) for x in range(40)]] * 2)
    loop, plain = (np.frombuffer(EC.yuv420(ramp, 10, by), "<u2")[80:].reshape(-1, 2) for by in ("loop", "present"))
    assert (loop[1:-1] == plain[1:-1]).all() and (loop[[0, -1]] != plain[[0, -1]]).any()
