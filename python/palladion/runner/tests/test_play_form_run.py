"""The runner's part of the play form (C3 V3): a measurement inside Manim's body answers
through a provider of the run, and a diagnostic's notes reach the author."""

from __future__ import annotations

from palladion import runner
from palladion.animation import FadeIn
from palladion.geometry import Square
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.timeline import Scene

from .test_speech import recorder, report  # noqa: F401 (fixture)


def test_a_bodys_measurement_answers_through_the_runs_provider_which_leaves_with_the_run(tmp_path, recorder):
    """While the body runs, the run has a measure provider in the slot (the default one's
    factory needs a scene script, which a run from a program does not have); one the body
    did not use is taken out before the build, and none is left after the run."""
    from palladion.mobject.typeset import current_measure_provider

    (tmp_path / ".git").mkdir()
    seen = []

    class Measuring(Scene):
        def construct(self):
            seen.append(current_measure_provider())
            self.play(FadeIn(Square(side_length=1.0, key="sq")))

    out = tmp_path / "out"
    assert runner.run(Measuring(fps=30), ["--out", str(out)], script=tmp_path / "scene.py") == runner.EXIT_OK
    assert isinstance(seen[0], runner.DaemonMeasure) and recorder
    assert current_measure_provider() is None


def test_a_compile_diagnostic_reaches_the_runner_once_with_its_notes(tmp_path, recorder, monkeypatch):
    from palladion.timeline.compile import Compiler

    attempts = []

    def refusing(self, *args, **kwargs):
        attempts.append(self.s.frame_clock)
        e = DiagnosticError("PLAY_COWRITE", "conflicting writes", "<scene>", 1)
        e.add_note("both clips start here")
        raise e

    monkeypatch.setattr(Compiler, "compile", refusing)
    (tmp_path / ".git").mkdir()
    s = Scene(fps=30)
    s.play(FadeIn(Square(side_length=1.0, key="sq")))
    out = tmp_path / "out"
    assert runner.run(s, ["--out", str(out)], script=tmp_path / "scene.py") == runner.EXIT_ERROR
    said = report(out)["diagnostic"]["message"]
    assert attempts == ["exact"]
    assert "conflicting writes" in said and said.count("both clips start here") == 1, said
    assert said.count(" Fix: ") == 1, said
    assert plain_reads.HOOK[0] is None and not recorder
