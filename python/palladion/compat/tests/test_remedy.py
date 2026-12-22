"""The shared remedy helper (`remedy.py`). It takes a refusal's code out of the refusal's own text
and runs it as an author's script runs it, so a test written with it fails when the message's code
changes. Each of its checks fails where it should. The refusals used are ones the SDK already
raises:
- `ApplyMethod`'s MANIM_IDIOM, naming `mob.animate.shift(UP)`;
- the camera frame's `save_state`, SAVE_STATE_FRAME, a statement and an expression;
- `MaintainPositionRelativeTo`'s, statements;
- `UpdateFromFunc`'s, several spans with one start;
- `config.tex_template`'s, a span that leaves the arguments to the author."""

from __future__ import annotations

import numpy as np
import pytest

import palladion
from palladion.compat.tests.remedy import AUTHOR, BUILT, builds, native, refusal, remedy, rewrite, run, span
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VMobject
from palladion.mobject.animate import AnimationBuilder
from palladion.timeline import Scene, Sequential, Wait


def _framed():
    scene = Scene(fps=10)
    scene.add(palladion.Square())
    return scene, scene.camera.frame


def _kept(text: str, frame) -> dict:
    """A test written against SAVE_STATE_FRAME: its first line run as the message writes it keeps the
    frame's centre and height."""
    ns = run(span(text, "c, h = "), frame=frame)
    assert np.allclose(ns["c"], frame.get_center()) and ns["h"] == frame.height, (ns["c"], ns["h"])
    return ns


# -- the code is the message's ----------------------------------------------------------------

def test_the_code_is_the_messages_and_runs_as_an_author_runs_it() -> None:
    # statements leave their namespace, an expression gives its value, and what it makes builds
    scene, frame = _framed()
    text = refusal(lambda: frame.save_state(), "MANIM_IDIOM")
    ns = _kept(text, frame)
    back = remedy(text, "frame.animate.", frame=frame, c=ns["c"], h=ns["h"])
    scene.timeline = Sequential(frame.animate(run_time=1).set(width=4).move_to((1, 1, 0)), back)

    a = palladion.Square()
    text = refusal(lambda: palladion.ApplyMethod(a.shift, palladion.UP), "MANIM_IDIOM")
    play = remedy(text, "mob.animate.", mob=a)
    assert isinstance(play, AnimationBuilder) and play.mobject is a

    dot, sq = palladion.Dot().shift(palladion.RIGHT), palladion.Square()
    text = refusal(lambda: palladion.MaintainPositionRelativeTo(dot, sq), "MANIM_IDIOM")
    want = dot.get_center() - sq.get_center()  # before the code, which makes the dot follow the square
    ns = remedy(text, "offset = ", dot=dot, sq=sq)
    assert np.allclose(ns["offset"], want) and ns["dot"] is dot

    # the engine's builds last: without a pld-ir they skip, after every check above has run
    assert native(scene.to_wire()) == BUILT
    assert builds(a, timeline=Sequential(play, Wait(0.1))) == BUILT
    assert builds(dot, sq) == BUILT


def test_a_test_written_with_it_fails_when_the_messages_code_changes() -> None:
    _, frame = _framed()
    text = refusal(lambda: frame.save_state(), "MANIM_IDIOM")
    _kept(text, frame)
    with pytest.raises(AssertionError):  # the code reads another value
        _kept(text.replace("frame.height`", "frame.width`"), frame)
    with pytest.raises(AssertionError):  # the code starts otherwise: the span is not found
        _kept(text.replace("`c, h = ", "`centre, height = "), frame)
    with pytest.raises(AttributeError):  # the code no longer runs
        _kept(text.replace("frame.get_center()", "frame.no_such_read()"), frame)


# -- refusal ------------------------------------------------------------------------------------

def test_refusal_fails_where_the_call_does_not_refuse_as_named() -> None:
    a = VMobject()
    with pytest.raises(pytest.fail.Exception, match="DID NOT RAISE"):
        refusal(lambda: palladion.Square())
    with pytest.raises(AssertionError, match="MANIM_IDIOM"):  # another code
        refusal(lambda: palladion.ApplyMethod(a.shift, palladion.UP), "MANIM_FORM_UNSUPPORTED")
    # a refusal that carries no registry code is named by its type, and checks no site
    assert "MANIM_IDIOM" in refusal(lambda: palladion.ApplyMethod(a.shift, palladion.UP), DiagnosticError)
    with pytest.raises(DiagnosticError):  # another type is not caught
        refusal(lambda: palladion.ApplyMethod(a.shift, palladion.UP), KeyError)


def test_refusals_site_is_the_calls_own_line_and_is_checked() -> None:
    a = VMobject()
    inner = lambda: palladion.ApplyMethod(a.shift, palladion.UP)  # noqa: E731 - the line the refusal is sited at

    def outer():
        return inner()

    assert "MANIM_IDIOM" in refusal(inner, "MANIM_IDIOM")  # the default: the line `call` is written on
    with pytest.raises(AssertionError, match=f"test_remedy.py:{inner.__code__.co_firstlineno}"):
        refusal(outer, "MANIM_IDIOM")  # written on another line than the refusal's site
    assert refusal(outer, "MANIM_IDIOM", site=(__file__, inner.__code__.co_firstlineno))
    with pytest.raises(AssertionError):
        refusal(inner, "MANIM_IDIOM", site=(__file__, inner.__code__.co_firstlineno + 1))
    with pytest.raises(AssertionError):
        refusal(inner, "MANIM_IDIOM", site=(AUTHOR, inner.__code__.co_firstlineno))
    assert refusal(outer, "MANIM_IDIOM", site=None)  # no check
    # code `run` runs is sited at AUTHOR's line
    assert refusal(lambda: run("ApplyMethod(a.shift, UP)", a=a), "MANIM_IDIOM", site=(AUTHOR, 1))


# -- span, rewrite, remedy's arguments ----------------------------------------------------------

def test_span_fails_on_a_missing_or_an_ambiguous_start() -> None:
    a = VMobject()
    text = refusal(lambda: palladion.ApplyMethod(a.shift, palladion.UP), "MANIM_IDIOM")
    assert span(text, "mob.animate.") == "mob.animate.shift(UP)"
    assert span(text + " " + text, "mob.animate.") == span(text, "mob.animate.")  # one, repeated
    with pytest.raises(AssertionError):
        span(text, "NoSuchForm(")
    many = refusal(lambda: palladion.UpdateFromFunc(VMobject(), lambda m: m), "MANIM_IDIOM")
    assert "`dot.always.move_to(sq)`" in many and "`dot.move_to(sq.live.get_center())`" in many, many
    with pytest.raises(AssertionError):  # two different spans begin with it
        span(many, "dot.")
    assert span(many, "dot.always.") == "dot.always.move_to(sq)"


def test_rewrite_makes_the_replacements_a_message_words_and_fails_where_it_words_none() -> None:
    a = VMobject()
    text = refusal(lambda: palladion.ApplyMethod(a.shift, palladion.UP), "MANIM_IDIOM")
    with pytest.raises(AssertionError):
        rewrite(text, "ApplyMethod(mob.shift, UP)")
    named = "For its number now, write `tracker.base` in place of each `tracker.get_value()` in the scale."
    assert rewrite(named, "Square().scale(2 * tracker.get_value())") == "Square().scale(2 * tracker.base)"
    with pytest.raises(AssertionError):  # the code it replaces is not in the source
        rewrite(named, "Square().scale(2)")


def test_remedy_fills_the_arguments_a_span_leaves_to_the_author() -> None:
    text = refusal(lambda: palladion.config.tex_template, "MANIM_IDIOM")
    assert '`MathTex(..., engine="tex")`' in text, text
    made = lambda *args, **kwargs: (args, kwargs)  # noqa: E731 - stands for MathTex: what it is given
    assert remedy(text, "MathTex(", args="'x^2'", MathTex=made) == (("x^2",), {"engine": "tex"})
    assert remedy(text, "MathTex(", args="", MathTex=made) == ((), {"engine": "tex"})  # none, and its comma
    a = VMobject()
    with pytest.raises(AssertionError):  # a span that leaves nothing to the author takes no arguments
        remedy(refusal(lambda: palladion.ApplyMethod(a.shift, palladion.UP), "MANIM_IDIOM"), "mob.animate.",
               args="UP", mob=a)


# -- run ------------------------------------------------------------------------------------------

def test_runs_namespace_is_its_own_at_each_call() -> None:
    assert run("x = 1")["x"] == 1
    with pytest.raises(NameError):
        run("x")
    assert run("y + 1", y=2) == 3
    with pytest.raises(NameError):
        run("y")
    assert run("Square = None")["Square"] is None  # a name of `from palladion import *`, rebound
    assert run("Square") is palladion.Square  # and the next call has the package's again
    assert run("RIGHT") is palladion.RIGHT


# -- builds ---------------------------------------------------------------------------------------

def test_a_wire_the_writer_takes_and_the_engine_refuses_does_not_build() -> None:
    # a flex gap that reads another node (its layout is solved before any read is evaluated): the writer
    # writes it, and only the engine's validator refuses it, so `native` is what tells the two apart
    from palladion.core import Flex, Tracker
    from palladion.core import Scene as CoreScene

    s = CoreScene(fps=30)
    k = Tracker()
    k.value = (0.5, 0.0)
    s.add(k, Flex(gap=k.read("value") * 0.5))
    s.timeline = s.beat(1)
    wire = s.to_wire()
    assert wire
    with pytest.raises(AssertionError, match="does not build"):
        native(wire)
    with pytest.raises(AssertionError, match="does not build"):  # asking takes no other refusal
        native(wire, untypeset=True)
    t = CoreScene(fps=30)
    t.add(Flex(gap=0.25))
    t.timeline = t.beat(1)
    assert native(t.to_wire()) == BUILT


def test_builds_is_the_engines_build_of_the_wire(monkeypatch) -> None:
    from palladion.compat.tests import remedy as R

    seen: list = []
    monkeypatch.setattr(R, "native", lambda wire, untypeset=False: seen.append((wire, untypeset)) or "outcome")
    assert R.builds(palladion.Square()) == "outcome" and len(seen) == 1 and seen[0][0] and not seen[0][1]


def test_text_the_bake_meets_untypeset_is_validated_only_where_asked_and_nothing_else_is() -> None:
    # `pld-ir build` does not typeset (the daemon's build does), so a morph of equations is
    # refused at the bake as built without typesetting, after its validation passed
    from palladion.animation.tests import signed
    from palladion.compat.tests.remedy import VALIDATED, _untypeset
    from palladion.mobject import using_measure_provider

    def morph(**ask):
        a, b = palladion.MathTex("x^2 + y"), palladion.MathTex("y + x^2")
        return builds(a, timeline=Sequential(palladion.TransformMatchingShapes(a, b), Wait(1 / 30)), **ask)

    with using_measure_provider(signed.signed()):
        with pytest.raises(AssertionError, match="untypeset=True"):
            morph()
        assert morph(untypeset=True) == VALIDATED
    assert builds(palladion.Square(), untypeset=True) == BUILT  # asking takes nothing from a whole build

    assert _untypeset('{"code":"PACKAGE_INVALID","message":"MathTex[eq] (node 1): no typeset result; the '
                      'package was built without typesetting its text"}')
    assert _untypeset('{"code":"PACKAGE_INVALID","message":"Glyph (node 2): no typeset item; the package was '
                      'built without typesetting its parent by items"}')
    assert not _untypeset('{"code":"PACKAGE_INVALID","message":"Flex (node 1): a gap; the package was built '
                          'without typesetting its text, and more"}')
    assert not _untypeset('{"code":"PACKAGE_INVALID","message":"built without typesetting"}')
    assert not _untypeset('{"code":"PACKAGE_INVALID","message":"narration \'a (node 1): no typeset result; the '
                          'package was built without typesetting its text\' lies outside the timeline"}')
    assert not _untypeset('{"code":"GRID_INFEASIBLE","message":"MathTex (node 1): no typeset '
                          'result; the package was built without typesetting its text"}')
    assert not _untypeset("pld-ir: cannot read")
    assert _untypeset('{"code":"PACKAGE_INVALID","message":"MathTex[term[0]] (node 3): no typeset result; the '
                      'package was built without typesetting its text"}')  # a key is free text


def test_one_other_refusal_beside_the_untypeset_one_fails_the_build(monkeypatch, tmp_path) -> None:
    import subprocess as sp

    from palladion.compat.tests import remedy as R

    untypeset = ('{"code":"PACKAGE_INVALID","message":"MathTex (node 1): no typeset result; the package was built '
                 'without typesetting its text"}')
    other = '{"code":"MORPH_ENDPOINT","message":"Morph (node 4): its endpoints lie on different planes"}'
    exe = tmp_path / "pld-ir"
    exe.write_text("")
    monkeypatch.setenv("PALLADION_PLD_IR", str(exe))
    multiline = ('{"code":"PACKAGE_INVALID","message":"MathTex[line1\\nline2] (node 1): no typeset result; the '
                 'package was built without typesetting its text"}')  # a key with a newline, escaped in JSON
    for stderr, want in ((untypeset, R.VALIDATED), (multiline, R.VALIDATED), (untypeset + "\n" + other, None),
                         (other, None)):
        monkeypatch.setattr(R.subprocess, "run", lambda *a, err=stderr, **k: sp.CompletedProcess(a, 1, "", err))
        if want is None:
            with pytest.raises(AssertionError, match="does not build"):
                R.native(b"wire", untypeset=True)
        else:
            assert R.native(b"wire", untypeset=True) == want
