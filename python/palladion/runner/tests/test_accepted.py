"""Acceptance comments (accepted.py): what one covers, and that none outlives its finding."""

from __future__ import annotations

import importlib.util
import json
import os
import subprocess
import sys
import warnings
from pathlib import Path

import pytest

from palladion.runner.accepted import accept, accepted_of_a_video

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


def test_what_an_encode_finds_is_accepted_there_and_not_missed_by_lint(script):
    script.write_text("flash = Rectangle()  # lint: ok FRAME_ALONE the lightning\nline = Line(a, b)  # lint: ok TEXT_STRUCK meant\n")
    assert [d["code"] for d in accept([], script)] == ["ACCEPTANCE_UNUSED"]  # the line's alone
    out = accepted_of_a_video([found("FRAME_ALONE", 1), found("FRAME_ALONE", 9), found("FRAME_LOOP_REFUSED", 1)], [script])
    assert [(d["line"], d.get("accepted")) for d in out] == [(1, "the lightning"), (9, None)]


def test_a_shots_script_does_not_accept_anothers_of_the_same_name(tmp_path, monkeypatch):
    monkeypatch.chdir(tmp_path)
    (tmp_path / ".git").mkdir()  # files are named from it
    scripts = [tmp_path / d / "scene.py" for d in ("a", "b")]
    for s, text in zip(scripts, ("flash = Rectangle()  # lint: ok FRAME_ALONE the lightning\n", "flash = Rectangle()\n")):
        s.parent.mkdir()
        s.write_text(text)
    from palladion.core.scene import _site_path

    of = [{**found("FRAME_ALONE", 1), "message": "Rectangle (scene.py:1) is there", "file": _site_path(str(s.resolve()))} for s in scripts]
    assert [d.get("accepted") for d in accepted_of_a_video(of, scripts)] == ["the lightning", None]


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


def test_the_line_drawn_through_a_text_may_accept_it_too(script):
    """The finding stands at the text; the author may think of what crosses it, which the message names."""
    script.write_text("label = Text('x')\nneedle = Line(a, b)  # lint: ok TEXT_STRUCK it sweeps\n")
    struck = {**found("TEXT_STRUCK", 1), "message": 'Line "needle" (scene.py:2) runs through 1 letter outline(s) of Text "x"'}
    out = accept([struck], script)
    assert [d.get("accepted") for d in out] == ["it sweeps"]
    elsewhere = accept([{**struck, "message": struck["message"].replace(":2)", ":7)")}], script)
    assert "accepted" not in elsewhere[0] and "reported at scene.py:1:" in elsewhere[1]["message"]


def test_a_finding_that_stands_at_the_statement_comes_before_one_that_names_it(script):
    script.write_text("axes = Axes()  # lint: ok TEXT_STRUCK[*] its own numerals\nlabel = Text('x')\n")
    own = {**found("TEXT_STRUCK", 1), "message": 'Line runs through 1 letter outline(s) of Text "5"'}
    label = {**found("TEXT_STRUCK", 2), "message": 'Axes (scene.py:1) runs through 1 letter outline(s) of Text "x"'}
    assert [d.get("accepted") for d in accept([own, label], script)] == ["its own numerals", None]
    script.write_text(script.read_text().replace("[*]", ""))
    assert [d.get("accepted") for d in accept([own, label], script)] == ["its own numerals", None]


def test_words_that_are_in_no_message_are_what_is_wrong_not_the_place(script):
    script.write_text("needle = Line(a, b)  # lint: ok TEXT_STRUCK[nedle] it sweeps\n")
    out = accept([{**found("TEXT_STRUCK", 1), "message": 'Line "needle" runs through "5"'}], script)
    assert 'has the words "nedle"' in out[1]["message"] and "move" not in out[1]["message"]


@pytest.mark.parametrize("comment, says", [("# lint: ok TEXT_STRUCK", "no reason"), ("# lint: ok TEXT_STRUK typo", "names no"),
                                           ("# lint: ok", "names no code"),
                                           ("# lint: ok TEXT_STRUCK[m it sweeps", "close the bracket"),
                                           ("# lint: ok TEXT_STRUCK[] it sweeps", "names no finding"), ("# lint: ok MANIM_IDIOM why", "is an error")])
def test_a_comment_that_accepts_nothing_is_reported(script, comment, says):
    script.write_text(f"a = 1  {comment}\n")
    out = accept([found("TEXT_STRUCK", 1)], script)
    assert "accepted" not in out[0]
    assert [d["code"] for d in out[1:]] == ["ACCEPTANCE_INVALID"] and says in out[1]["message"]


def test_a_block_is_accepted_by_its_header_only(script):
    script.write_text("for k in range(3):  # lint: ok TEXT_STRUCK why\n    mark = Line(a, b)\n")
    out = accept([found("TEXT_STRUCK", 2)], script)
    assert "accepted" not in out[0] and out[1]["code"] == "ACCEPTANCE_UNUSED"


def test_a_finding_is_in_its_file_from_whatever_directory_the_script_runs(tmp_path, monkeypatch):
    """The package names a file from its repository's root, the builder from the working directory or whole."""
    (tmp_path / ".git").mkdir()
    scene = tmp_path / "films" / "one" / "scene.py"
    scene.parent.mkdir(parents=True)
    (tmp_path / "elsewhere").mkdir()
    scene.write_text("a = 1  # lint: ok TEXT_STRUCK why\nb = 2  # lint: ok PLAIN_READ_IS_BASE why\n"
                     "c = 3  # lint: ok BASE_EDIT_AFTER_ITEM why\n")
    for cwd in (tmp_path / "elsewhere", tmp_path, scene.parent):
        monkeypatch.chdir(cwd)
        out = accept([{**found("PLAIN_READ_IS_BASE", 2), "file": str(scene), "source": "builder"},
                      {**found("BASE_EDIT_AFTER_ITEM", 3), "file": os.path.relpath(scene), "source": "builder"},
                      {**found("TEXT_STRUCK", 1), "file": "films/one/scene.py"}], scene)
        assert [d.get("accepted") for d in out] == ["why"] * 3, cwd


def test_a_file_of_the_same_name_is_another_file(tmp_path, monkeypatch):
    (tmp_path / ".git").mkdir()
    for d in ("one", "two"):
        (tmp_path / d).mkdir()
        (tmp_path / d / "scene.py").write_text("a = 1  # lint: ok TEXT_STRUCK why\n")
    monkeypatch.chdir(tmp_path / "one")
    out = accept([{**found("TEXT_STRUCK", 1), "file": "two/scene.py"}], tmp_path / "one" / "scene.py")
    assert "accepted" not in out[0] and [d["code"] for d in out[1:]] == ["ACCEPTANCE_UNUSED"]


def test_the_corpus_takes_each_entry_for_one_finding(tmp_path):
    path = Path(__file__).resolve().parents[4] / "cpp" / "daemon" / "lint" / "tests" / "corpus.py"
    spec = importlib.util.spec_from_file_location("lint_corpus", path)
    corpus = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(corpus)
    entry = {"scene": "a", "code": "TEXT_STRUCK", "says": "m"}
    row = {"scene": "a", "findings": [found("TEXT_STRUCK", 1)]}
    assert corpus.judge([row], [entry]) == []
    assert len(corpus.judge([{**row, "findings": row["findings"] * 2}], [entry])) == 1
    assert len(corpus.judge([row], [entry, {**entry, "scene": "gone"}])) == 1


def test_a_builders_warning_under_a_registered_code_is_recorded_and_shown_as_it_was(tmp_path, monkeypatch, capsys):
    from palladion import runner
    from palladion.mobject.edits import BaseEditWarning
    from palladion.timeline import Scene, Wait

    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    monkeypatch.setattr(warnings, "showwarning", lambda m, *a: print(f"shown: {m}", file=sys.stderr))
    (tmp_path / ".git").mkdir()
    s = Scene(fps=30)
    s.timeline = Wait(1)
    monkeypatch.setattr(type(s), "_check_requests", lambda self: warnings.warn(BaseEditWarning("moved late")))
    assert runner.run(s, ["--out", str(tmp_path / "out")], script=tmp_path / "scene.py") == 0
    [d] = json.loads((tmp_path / "out" / "report.json").read_text())["builder_diagnostics"]
    assert (d["code"], d["severity"], d["message"]) == ("BASE_EDIT_AFTER_ITEM", "warning", "moved late") and d["fix"]
    assert capsys.readouterr().err.count("moved late") == 1


@pytest.mark.parametrize("sheet", ["drawn", "failed", "lost", "both lost", "stopped"])
def test_the_checks_go_on_beside_the_pictures_and_are_told_whatever_becomes_of_those(tmp_path, monkeypatch, sheet):
    import threading

    import flatbuffers

    from palladion import runner
    from palladion.client import DaemonError
    from palladion.runner import jobs_fb as J
    from palladion.timeline import Scene, Wait

    drawing, hold = threading.Event(), threading.Event()

    def job(self, name, payload, resources=(), reply_root="", deadline=None):
        assert name == "lint" and self.label == "lint" and self.package_hash == ""
        assert drawing.wait(20), "the sheet waited for the checks"
        if sheet == "both lost":
            raise DaemonError("the checks were lost too")
        if sheet == "stopped":
            hold.wait(20)
        b = flatbuffers.Builder(64)
        said = b.CreateString(json.dumps(found("TEXT_STRUCK", 1)))
        J.OutcomeStartDiagnosticsVector(b, 1)
        b.PrependUOffsetTRelative(said)
        said = b.EndVector()
        J.OutcomeStart(b)
        J.OutcomeAddOk(b, True)
        J.OutcomeAddDiagnostics(b, said)
        outcome = J.OutcomeEnd(b)
        J.LintReplyStart(b)
        J.LintReplyAddOutcome(b, outcome)
        J.LintReplyAddWarnings(b, 1)
        b.Finish(J.LintReplyEnd(b))
        return bytes(b.Output()), .01

    def draw(self, *args, **kwargs):
        drawing.set()
        if "lost" in sheet:
            raise DaemonError("the device was lost")
        if sheet == "stopped":
            raise KeyboardInterrupt
        return sheet == "drawn"

    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    monkeypatch.setattr(runner.Runner, "_job", job)
    monkeypatch.setattr(runner, "make_strip", draw)
    (tmp_path / ".git").mkdir()
    (tmp_path / "scene.py").write_text("x = 1\n")
    s = Scene(fps=30)
    s.timeline = Wait(1)
    args = ["--strip", "0-3", "--lint", "--out", str(tmp_path / "out")]
    if sheet == "stopped":  # at once, whatever the checks still do
        with pytest.raises(KeyboardInterrupt):
            runner.run(s, args, script=tmp_path / "scene.py")
        return hold.set()
    status = runner.run(s, args, script=tmp_path / "scene.py")
    assert status == {"drawn": 0, "failed": runner.EXIT_ERROR}.get(sheet, runner.EXIT_DAEMON)
    if sheet == "both lost":
        report = json.loads((tmp_path / "out" / "report.json").read_text())
        assert (report["daemon_error"], report["lint_error"]) == ("the device was lost", "the checks were lost too")
        return
    assert [d["code"] for d in json.loads((tmp_path / "out" / "scene.lint.json").read_text())["diagnostics"]] == ["TEXT_STRUCK"]


@needs_daemon
def test_strict_fails_on_what_the_builder_warned_of(tmp_path, runtime):  # noqa: F811
    """One warning as the scene is declared, before `run`, and one as it is handed over; run from
    another directory of the repository."""
    (tmp_path / ".git").mkdir()
    (tmp_path / "films").mkdir()
    (tmp_path / "elsewhere").mkdir()
    scene = tmp_path / "films" / "scene.py"

    def strict(why: str = "") -> tuple[int, list]:
        ok = f"  # lint: ok {{}} {why}" if why else ""
        scene.write_text(f"""import palladion as P
from palladion.core import Surface
Surface(lambda u, v: (u, v, 0.0), resolution=4){ok.format('SURFACE_RESOLUTION_KEYWORD')}
s = P.Scene(fps=30)
dot = P.Circle(radius=1)
s.add(dot)
come = P.FadeIn(dot, run_time=1)
dot.shift((1, 0, 0)){ok.format('BASE_EDIT_AFTER_ITEM')}
s.timeline = P.Sequential(come, P.Wait(1))
P.run(s)
""")
        p = subprocess.run([sys.executable, str(scene), "--strict", "--out", str(tmp_path / "out")],
                           cwd=tmp_path / "elsewhere", capture_output=True, text=True)
        assert p.returncode in (0, 1) and p.stderr.count("SURFACE_RESOLUTION_KEYWORD:") == 1, p.stderr
        report = json.loads((tmp_path / "out" / "scene.lint.json").read_text())
        return p.returncode, [(d["code"], d["line"], "accepted" in d) for d in report["diagnostics"]]

    both = [("BASE_EDIT_AFTER_ITEM", 8), ("SURFACE_RESOLUTION_KEYWORD", 3)]
    status, said = strict()
    assert (status, sorted(said)) == (1, [(*b, False) for b in both])
    status, said = strict("meant")
    assert (status, sorted(said)) == (0, [(*b, True) for b in both])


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


def test_of_several_scenes_only_this_ones_unused_comments_count(script, tmp_path):
    """Its function may be in another file than the script that lists it."""
    shots = tmp_path / "shots.py"
    text = "def a():\n    f()  # lint: ok TEXT_STRUCK one\ndef b():\n    f()  # lint: ok TEXT_STRUCK two\n"
    shots.write_text(text)
    script.write_text(text)
    for file, name in ((script, "scene.py"), (shots, "shots.py")):
        for own, line in ((range(1, 3), 2), (range(3, 5), 4)):
            other = {**found("TEXT_OVERLAP", 1), "file": "shots.py"}  # so that both files are read
            out = accept([other], script, (file.resolve(), own))[1:]
            assert [(d["code"], Path(d["file"]).name, d["line"]) for d in out] == [("ACCEPTANCE_UNUSED", name, line)]
