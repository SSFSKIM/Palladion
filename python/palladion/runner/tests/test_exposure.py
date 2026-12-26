"""`--measure-exposure`: what a script calls its things, and the line that a measurement prints. The measure itself is the
daemon's (cpp/daemon/jobs/tests/exposure_test.cpp, jobs_gpu_test.cpp)."""

from __future__ import annotations

from fractions import Fraction
from types import SimpleNamespace

import flatbuffers
import pytest

import palladion as P
from palladion import runner
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.runner import exposure
from palladion.runner import jobs_fb as J

shared = None


class Room(P.Scene):
    def construct(self):
        global shared
        lamp = P.Dot()
        hands = [P.Line(), P.Line(P.LEFT, P.UP)]
        clock = P.VGroup(P.Circle(), *hands)
        self.table, shared, pair = P.Square(), P.Triangle(), (lamp, hands[1])
        away, hour = P.Star(), 3  # noqa: F841 - named below
        self.add(clock, lamp, self.table, shared)
        self.wait(1)
        assert pair


def named(scene) -> tuple[exposure.Things, bytes]:
    things = exposure.Things(scene)
    with things.watching():
        return things, scene.to_wire()


def kinds(wire: bytes, places: list[int]) -> list[str]:
    nodes = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0).Composition()
    return [nodes.Nodes(i).TypeName().decode() for i in places]


def test_a_thing_is_what_the_script_calls_it() -> None:
    things, wire = named(Room())
    for text, drawn in {"lamp": ["Dot"], "self.table": ["Square"], "table": ["Square"], "shared": ["Triangle"], "hands": ["Line", "Line"],
                        "hands[0]": ["Line"], "clock[0]": ["Circle"], "pair": ["Line", "Dot"], "[lamp, table]": ["Dot", "Square"]}.items():
        assert kinds(wire, things.nodes(text)) == drawn, text
    assert len(kinds(wire, things.nodes("clock"))) in (1, 3)  # itself, or what it holds
    assert things.nodes("hands[0]") != things.nodes("hands[1]")


def night() -> P.Scene:
    scene = P.Scene()
    moon = P.Circle()
    scene.add(moon)
    scene.wait(1)
    return scene


@pytest.mark.parametrize("given", [["--measure-exposure=moon"], ["--measure-exposure", "moon"]])
def test_a_variable_of_the_function_that_made_the_scene_is_named_too(monkeypatch, given) -> None:
    monkeypatch.setattr("sys.argv", ["scene.py", "--at", "1", *given])
    things, wire = named(night())
    assert kinds(wire, things.nodes("moon")) == ["Circle"]
    monkeypatch.setattr("sys.argv", ["scene.py", "--at", "1"])
    assert night().made_in == (), "a script's variables are let go of where nothing asks for them"


@pytest.mark.parametrize("text, why", [("clok", "no 'clok': is it clock"), ("nothing_like_it", "a variable of construct"),
                                       ("hour", "it is an int, and nothing is drawn"), ("away", "it is not in the scene"),
                                       ("hands[7]", "IndexError"), ("lamp +", "SyntaxError")])
def test_what_names_nothing_drawn_is_refused_with_what_is_wrong(text, why) -> None:
    things, _ = named(Room())
    with pytest.raises(LookupError) as e:
        things.nodes(text)
    assert why in str(e.value)


def test_watching_leaves_the_wire_as_it_is_and_nothing_behind() -> None:
    from palladion.core import scene as core

    before = list(core.WRITTEN_CHECKS)
    assert named(Room())[1] == Room().to_wire()
    assert core.WRITTEN_CHECKS == before


def answered(capsys, thing: str = "", **reply) -> tuple[bool, str, dict]:
    asked = {}

    def job(name, payload, resources=(), reply_root=""):
        asked["request"] = J.MeterRequest.GetRootAs(payload, 0)
        b = flatbuffers.Builder(0)
        J.OutcomeStart(b)
        J.OutcomeAddOk(b, True)
        oc = J.OutcomeEnd(b)
        J.MeterReplyStart(b)
        J.MeterReplyAddOutcome(b, oc)
        for k, v in reply.items():
            getattr(J, f"MeterReplyAdd{k}")(b, v)
        b.Finish(J.MeterReplyEnd(b))
        return bytes(b.Output()), .01

    r = SimpleNamespace(report={"jobs": [{"job": "build", "rate": [30, 1], "frames": 90}]}, package_hash="ab", _job=job,
                        _settings=lambda *a, **k: runner.Runner._settings(SimpleNamespace(look="", moving_places="", edges="", blur_views="", shutter=(180, 0)), *a, **k),
                        _record=lambda job, dt, oc, extra: asked.update(extra))
    ok = exposure.measure(r, "x.pldn", "preview", (0, 0), Fraction(3, 2), thing, [4, 9] if thing else [])
    return ok, capsys.readouterr().err, asked


def test_the_line_to_paste_and_what_it_was_measured_on(capsys) -> None:
    ok, said, asked = answered(capsys, "clock", Exposure=2.9, Stated=-1.0, Share=.14, Nearest=1.2, Farthest=1.52, AboveWhite=.004,
                               BelowBlack=.31, White=7.54, Black=.0044, Of=J.Metered.Named)
    assert ok
    first, rest = said.split("\n", 1)
    assert first == "palladion: scene.camera.exposure = 2.9"
    assert rest == ("    measured on clock at 1.5 s (14% of the frame, 1.2 to 1.52 m away); the scene has -1.0 there, and it stands 3.9 stops "
                    "under a middle grey as it is. Under 2.9, 0.4% of the frame is above white (light over 7.54) and 31% below black (under 0.0044)\n")
    q = asked["request"]
    assert (q.Frame(), [q.Nodes(i) for i in range(q.NodesLength())]) == (45, [4, 9])
    assert q.Settings().ShutterAngle() == 0, "whatever blur the picture has"


def test_a_measurement_of_no_name_says_what_it_took(capsys) -> None:
    focus, middle = (answered(capsys, Of=of, Share=.2)[1] for of in (J.Metered.Focus, J.Metered.Middle))
    assert "measured on what is in focus at" in focus and "=NAME" not in focus
    assert "measured on the middle of the frame at" in middle and "--measure-exposure=NAME measures one thing" in middle


@pytest.mark.parametrize("none, why", [(J.Unmetered.Hidden, "too little of clock is seen"), (J.Unmetered.Flat, "drawn flat over the 3D"),
                                       (J.Unmetered.Dark, "put a light on it"), (J.Unmetered.Drawn, "its exposure is 0")])
def test_without_a_number_it_says_why_and_prints_none(capsys, none, why) -> None:
    ok, said, _ = answered(capsys, "clock", None_=none)
    assert not ok and why in said and "exposure =" not in said


def test_the_flag_goes_with_at_and_with_one_scene(tmp_path, capsys) -> None:
    assert runner.main_flags(["--at", "1", "--measure-exposure"]).measure_exposure == ""
    assert runner.main_flags(["--at", "1", "--measure-exposure=clock"]).measure_exposure == "clock"
    with pytest.raises(SystemExit):
        runner.main_flags(["--measure-exposure"])
    assert "the frame of --at: give both" in capsys.readouterr().err

    def shot():
        return P.Scene()

    with pytest.raises(SystemExit) as e:
        P.run(P.Film(shot), ["--at", "1", "--measure-exposure", "--out", str(tmp_path / "o")], script=tmp_path / "film.py")
    assert e.value.code == runner.EXIT_USAGE
    assert "--scene NAME --at SECONDS --measure-exposure" in capsys.readouterr().err
