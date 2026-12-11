"""encode-check's reading of pld-compare (examples/tools/encode_check.py `judge`): a verdict is
exit 0 or 1 with a report that agrees and judges every decode-scene check exactly once; anything
else is an error of the gate, never a control that "bit"."""

from __future__ import annotations

import importlib.util
import json
import subprocess
from pathlib import Path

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
