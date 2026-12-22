"""Acceptance comments (accepted.py): what one covers, and that none outlives its finding."""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import pytest

from palladion.runner.accepted import accept

from .test_runner import needs_daemon, runtime  # noqa: F401 (fixture)

SCRIPT = '''\
needle = Line(hub, tip)  # lint: ok TEXT_STRUCK the needle sweeps over the scale
# lint: ok TEXT_OVERLAP the two readings are meant to merge
# (they are one number by then)
label = Text(
    "x",
)
text = "# lint: ok TEXT_STRUCK in a string is no comment"
for k in range(3):
    mark = Line(a, b)
'''


@pytest.fixture
def script(tmp_path, monkeypatch) -> Path:
    monkeypatch.chdir(tmp_path)
    path = tmp_path / "scene.py"
    path.write_text(SCRIPT)
    return path


def found(code: str, line: int, severity: str = "warning") -> dict:
    return {"code": code, "severity": severity, "message": "m", "file": "scene.py", "line": line}


def test_a_comment_accepts_its_code_anywhere_in_its_statement(script):
    out = accept([found("TEXT_STRUCK", 1), found("TEXT_OVERLAP", 5)], script)
    assert [d.get("accepted") for d in out] == ["the needle sweeps over the scale",
                                                "the two readings are meant to merge"]


def test_one_comment_accepts_one_finding_unless_it_says_which(script):
    """Every label of a scene may come from one helper line: accepting one is not accepting the next."""
    pair = [{**found("TEXT_STRUCK", 1), "message": m} for m in ('Line "needle" runs through "5"',
                                                               'Line "axis" runs through "speed"')]
    script.write_text("def tex(s): return MathTex(s)  # lint: ok TEXT_STRUCK the needle sweeps\n")
    out = accept(pair, script)
    assert not any("accepted" in d for d in out)
    assert [d["code"] for d in out[2:]] == ["ACCEPTANCE_INVALID"] and "2 findings" in out[2]["message"]
    script.write_text("def tex(s): return MathTex(s)  # lint: ok TEXT_STRUCK[needle] it sweeps\n")
    assert [d.get("accepted") for d in accept(pair, script)] == ["it sweeps", None]
    script.write_text("def tex(s): return MathTex(s)  # lint: ok TEXT_STRUCK[*] a crossword\n")
    assert [d.get("accepted") for d in accept(pair, script)] == ["a crossword"] * 2


def test_another_code_or_another_statement_is_not_accepted(script):
    out = accept([found("TEXT_OVERLAP", 1), found("TEXT_STRUCK", 9), found("TEXT_STRUCK", 7)], script)
    assert not any("accepted" in d for d in out)
    assert [(d["code"], d["line"]) for d in out[3:]] == [("ACCEPTANCE_UNUSED", 1), ("ACCEPTANCE_UNUSED", 2)]


@pytest.mark.parametrize("comment, says", [("# lint: ok TEXT_STRUCK", "no reason"), ("# lint: ok TEXT_STRUK typo", "names no"),
                                           ("# lint: ok", "names no code"), ("# lint: ok MANIM_IDIOM why", "is an error")])
def test_a_comment_that_accepts_nothing_is_reported(script, comment, says):
    script.write_text(f"a = 1  {comment}\n")
    out = accept([found("TEXT_STRUCK", 1)], script)
    assert "accepted" not in out[0]
    assert [d["code"] for d in out[1:]] == ["ACCEPTANCE_INVALID"] and says in out[1]["message"]


def test_a_block_is_accepted_by_its_header_only(script):
    script.write_text("for k in range(3):  # lint: ok TEXT_STRUCK why\n    mark = Line(a, b)\n")
    out = accept([found("TEXT_STRUCK", 2)], script)
    assert "accepted" not in out[0] and out[1]["code"] == "ACCEPTANCE_UNUSED"


@needs_daemon
def test_strict_fails_until_the_warning_is_accepted_or_gone(tmp_path, runtime):  # noqa: F811
    scene = tmp_path / "scene.py"

    def lint(comment: str) -> tuple[int, dict]:
        scene.write_text(f"""import palladion as P
s = P.Scene(fps=30)
s.add(P.Text("a caption").move_to((0, 0, 0)))
s.add(P.Line((-5, 0, 0), (5, 0, 0), key="rule"))
s.add(P.Text("cut").move_to((7, 2, 0))){comment}
s.wait(2)
P.run(s)
""")
        p = subprocess.run([sys.executable, str(scene), "--strict", "--out", str(tmp_path / "out")], cwd=tmp_path,
                           capture_output=True, text=True)
        assert p.returncode in (0, 1), p.stderr
        return p.returncode, json.loads((tmp_path / "out" / "scene.lint.json").read_text())

    status, report = lint("")
    assert status == 1 and report["errors"] == 0
    assert {(d["code"], d["line"]) for d in report["diagnostics"]} == {("TEXT_PAST_FRAME", 5), ("TEXT_STRUCK", 3)}
    status, report = lint("  # lint: ok TEXT_PAST_FRAME it slides out in the next shot")
    assert (status, report["warnings"], report["accepted"]) == (1, 1, 1)
    scene.write_text(scene.read_text().replace("s.add(P.Line", "# s.add(P.Line"))
    p = subprocess.run([sys.executable, str(scene), "--strict", "--out", str(tmp_path / "out")], cwd=tmp_path,
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
