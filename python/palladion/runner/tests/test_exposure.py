"""`--measure-exposure`: what a script calls its things, and the line that a measurement prints. The measure itself is the
daemon's (cpp/daemon/jobs/tests/exposure_test.cpp, jobs_gpu_test.cpp)."""

from __future__ import annotations

import json
from fractions import Fraction
from types import SimpleNamespace

import flatbuffers
import pytest

import palladion as P
from palladion import runner
from palladion.client import JobFailed
from palladion.core import Camera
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


def answered(capsys, thing: str = "", frame: dict | None = None, air: bool = False, **reply) -> tuple[bool | None, str, dict]:
    """What is printed of the daemon's `reply`: about `thing`, or by itself after the drawn `frame`."""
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

    r = SimpleNamespace(report={"jobs": [{"job": "build", "rate": [30, 1], "frames": 90}, {"job": "frame", **(frame or {})}]}, package_hash="ab", _job=job,
                        _settings=lambda *a, **k: runner.Runner._settings(SimpleNamespace(look="", moving_places="", edges="", light="", shutter=(180, 0)), *a, **k),
                        _record=lambda job, dt, oc, extra: asked.update(extra))
    if frame is None:
        ok = exposure.measure(r, "x.pldn", "preview", (0, 0), Fraction(3, 2), thing, [4, 9] if thing else [], air)
    else:
        ok = exposure.suggest(r, "x.pldn", "preview", Fraction(3, 2))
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


def test_a_drawn_frame_far_from_a_middle_grey_says_so_by_itself(capsys) -> None:
    drawn = {"source": "rendered", "size": (1920, 1080)}
    _, said, asked = answered(capsys, frame=drawn, Exposure=2.6)
    assert "measures 2.6 stops darker than a middle grey" in said and "scene.camera.exposure" in said and "(2.6 is" in said
    assert (asked["request"].Settings().Width(), asked["request"].Settings().Height()) == (640, 360), "a small picture of it"
    assert "measures 2.1 stops lighter" in answered(capsys, frame=drawn, Exposure=-2.1)[1]
    for quiet in (dict(Exposure=1.9), dict(Exposure=-1.9), dict(None_=J.Unmetered.Drawn), dict(None_=J.Unmetered.Dark)):
        assert not answered(capsys, frame=drawn, **quiet)[1], quiet
    assert not answered(capsys, frame=drawn | {"source": "cached"}, Exposure=3.)[1], "it was said when it was drawn"


def test_only_a_scene_with_solids_and_no_exposure_of_its_own_is_told(capsys) -> None:
    def scene(*things, **look):
        s = P.Scene()
        s.add(*things)
        if look:
            s.camera.set(**look)
        return s

    assert exposure.unstated(scene(P.Sphere()))
    assert exposure.unstated(scene(P.Group(P.Circle(), P.Group(P.Sphere())), bloom=1))
    glowing = scene(P.Sphere(), bloom=1)
    glowing.to_wire()
    assert exposure.unstated(glowing)
    assert not exposure.unstated(scene(P.Circle()))
    plain, dark = scene(P.Sphere(key="ball"), finish=None), scene(P.Sphere(key="ball"), finish=None, exposure=0)
    assert not exposure.unstated(dark)
    assert b"palladion.finish" not in dark.to_wire() and b"palladion.finish" not in plain.to_wire()  # and costs nothing
    core = Camera()
    core.exposure = -.6
    assert not exposure.unstated(scene(P.Sphere(), P.Mobject(core)))
    faded = scene(P.Sphere())
    faded.play(faded.camera.animate.set(exposure=-12))
    assert not exposure.unstated(faded)


def test_light_in_the_air_isnt_counted_so_the_measure_isnt_told_unasked_and_says_so_when_asked(capsys) -> None:
    def scene(*things):
        s = P.Scene()
        s.add(P.Sphere(), *things)
        return s

    for air in (P.Haze(half_at=20), P.LightCone((0, 0, 4), (0, 0, 0)), P.Group(P.Halo()), P.Cloud("cumulus")):
        misty = scene(air)
        assert exposure.in_the_air(misty) and not exposure.unstated(misty), air
    for clear in (scene(), scene(P.PointSource((0, 0, 3)))):
        assert not exposure.in_the_air(clear) and exposure.unstated(clear)
    assert "in the air aren't counted" not in answered(capsys, "clock", Exposure=2.9)[1]
    assert "in the air aren't counted" in answered(capsys, "clock", air=True, Exposure=2.9)[1]


# -- P.measured_exposure: measured while the scene is built, and held ---------------------------------------
class Meter:
    """The daemon, as far as a measurement asks it: `light` gives what a frame of 90 measures, or why it doesn't."""

    def __init__(self, light):
        self.gives, self.asked, self.built, self.client, self.package_hash = light, [], [], None, ""
        self.look = self.moving_places = self.edges = self.light = ""  # a Runner's flags
        self.shutter = (180, 0)

    def _settings(self, *a, **k):
        return runner.Runner._settings(self, *a, **k)

    def _record(self, job, dt, oc, extra):
        pass

    def _job(self, name, payload, resources=(), reply_root=""):
        q = J.MeterRequest.GetRootAs(payload, 0)
        self.asked.append((q.Frame(), [q.Nodes(i) for i in range(q.NodesLength())]))
        v = self.gives(*self.asked[-1])
        if isinstance(v, Exception):
            raise v
        b = flatbuffers.Builder(0)
        J.OutcomeStart(b)
        J.OutcomeAddOk(b, True)
        oc = J.OutcomeEnd(b)
        J.MeterReplyStart(b)
        J.MeterReplyAddOutcome(b, oc)
        J.MeterReplyAddOf(b, J.Metered.Named if self.asked[-1][1] else J.Metered.Focus)
        if isinstance(v, float):
            J.MeterReplyAddExposure(b, v)
        else:
            J.MeterReplyAddNone_(b, v)
        b.Finish(J.MeterReplyEnd(b))
        return bytes(b.Output()), .01

    def run(self, make, tmp_path, flags=SimpleNamespace(theme=None, rehearse=False)) -> tuple[P.Scene, bool | None, bytes]:
        """One run of the script that `make` is."""
        from palladion.three_d import metered

        metered.ASKED.clear()
        exposure._kept = None
        self.asked, self.built, self.report = [], [], {"jobs": []}
        scene = make()

        def build() -> bool:
            self.built.append(scene.to_wire())
            self.package_hash = str(hash(self.built[-1]))
            self.report["jobs"].append({"job": "build", "ok": True, "rate": [30, 1], "frames": 90, "package_hash": self.package_hash})
            return True

        with metered.placing(scene) as places:
            build()
            ok = exposure.hold(self, scene, exposure.kept(tmp_path / "scene.py", flags), tmp_path / "scene.pldn", places, build) if metered.wanted(places) else True
        assert [j["package_hash"] for j in self.report["jobs"] if j["job"] == "build"] == [self.package_hash], "one build is the package's"
        return scene, ok, self.built[-1]


@pytest.fixture
def script(tmp_path, monkeypatch):
    monkeypatch.setattr("palladion.core.invocation.scene_script", lambda: tmp_path / "scene.py")
    yield tmp_path
    exposure._kept = None


def numbers(wire: bytes) -> list[float]:
    """The constants of a wire's trackers that are the only one's."""
    nodes, out = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0).Composition(), []
    for i in range(nodes.NodesLength()):
        n = nodes.Nodes(i)
        for k in range(n.PropertiesLength()) if n.TypeName() == b"ValueTracker" or n.KindType() == fb.NodeKind.Tracker else ():
            v = n.Properties(k)
            if v.Id() == fb.PropertyId.Value and v.ValueType() == fb.Value.Constant:
                c = fb.Constant()
                c.Init(v.Value().Bytes, v.Value().Pos)
                out.append(c.Values(0))
    return out


def lit(of=lambda ball: P.measured_exposure(ball)):
    def make() -> P.Scene:
        s = P.Scene()
        ball = P.Sphere()
        s.add(ball)
        s.camera.exposure = of(ball)
        s.wait(3)
        return s

    return make


def test_a_measured_exposure_is_the_middle_one_of_the_shot_and_the_next_run_begins_with_it(script, capsys) -> None:
    dimming = Meter(lambda frame, nodes: round(1 + frame / 30, 1))
    _, ok, wire = dimming.run(lit(), script)
    assert ok and [f for f, _ in dimming.asked] == [9, 27, 45, 63, 81] and all(len(n) == 1 for _, n in dimming.asked)
    assert 2.5 in numbers(wire) and len(dimming.built) == 2
    said = capsys.readouterr().err
    assert "is 2.5" in said and "1.3 to 3.7" in said and "Sphere at test_exposure.py:" in said
    _, ok, again = dimming.run(lit(), script)
    assert ok and again == wire and len(dimming.built) == 1, "it begins with what was measured, and is built once"
    assert "is 2.5" in capsys.readouterr().err
    dimming.light = lambda frame, nodes: 4.0
    changed = lit(lambda ball: P.measured_exposure(ball.set_color("#222222")))
    assert dimming.run(changed, script)[1] and 4.0 in numbers(dimming.built[-1]), "the light changed, and so does the number"


def test_what_is_the_same_to_the_byte_is_not_measured_again(script, capsys) -> None:
    meter = Meter(lambda *_: 1.5)
    meter.run(lit(), script)
    meter.run(lit(), script)
    capsys.readouterr()
    meter.run(lit(), script)
    assert not meter.asked and "is 1.5" in capsys.readouterr().err


def test_a_machine_that_cannot_draw_takes_the_number_from_beside_the_script(script, capsys) -> None:
    """The same scene is the same package there; a changed one is built with the last number, and says so."""
    blind = Meter(lambda *_: JobFailed("meter", 0, "no device on this host"))
    assert blind.run(lit(), script)[1] is False
    said = capsys.readouterr().err
    assert "needs a machine that can draw" in said and "no device on this host" in said and "scene.exposure.json" in said
    _, _, wire = Meter(lambda *_: 2.5).run(lit(), script)
    file = (script / "scene.exposure.json").read_bytes()
    _, ok, there = blind.run(lit(), script)
    assert ok and there == wire and not blind.asked
    capsys.readouterr()
    _, ok, changed = blind.run(lit(lambda ball: (ball.set_color("#222222"), P.measured_exposure(ball))[1]), script)
    assert ok and 2.5 in numbers(changed) and "as it was before" in capsys.readouterr().err
    assert (script / "scene.exposure.json").read_bytes() == file, "what is measured is what is kept"


def test_an_exposure_that_no_scene_reads_leaves_the_others_their_numbers(script) -> None:
    def make():
        P.measured_exposure(at=1)
        return lit()()

    meter = Meter(lambda *_: 2.5)
    meter.run(make, script)
    _, ok, wire = meter.run(make, script)
    assert ok and len(meter.built) == 1 and not meter.asked and 2.5 in numbers(wire)


def test_a_measured_exposure_is_a_value_to_reckon_with_and_to_go_to(script) -> None:
    def make():
        s = P.Scene()
        near, far = P.Sphere(), P.Sphere().shift(3 * P.RIGHT)
        s.add(near, far)
        s.camera.exposure = P.measured_exposure(near) - 1
        s.play(s.camera.animate.set(exposure=P.measured_exposure(far, at=2.5)), run_time=1)
        s.wait(2)
        return s

    meter = Meter(lambda frame, nodes: 3.0 if frame == 75 else 1.0)
    _, ok, wire = meter.run(make, script)
    assert ok and {1.0, 3.0} <= set(numbers(wire))
    assert [f for f, _ in meter.asked] == [9, 27, 45, 63, 81, 75]


def test_a_thing_seen_for_a_moment_is_looked_for_and_one_never_seen_ends_the_run(script, capsys) -> None:
    meter = Meter(lambda frame, nodes: 2.0 if 34 <= frame < 40 else J.Unmetered.Hidden)
    assert meter.run(lit(), script)[1] and 2.0 in numbers(meter.built[-1])
    meter = Meter(lambda *_: J.Unmetered.Hidden)
    capsys.readouterr()
    assert meter.run(lit(lambda ball: P.measured_exposure(ball, at=1)), script)[1] is False
    said = capsys.readouterr().err
    assert "too little of it is seen at 1 s" in said and "test_exposure.py:" in said
    assert meter.run(lit(lambda _: P.measured_exposure(P.Sphere())), script)[1] is False and "it is not in the scene" in capsys.readouterr().err


@pytest.mark.parametrize("given, at", [(3, None), ("ball", None), ([], None), (None, -1), (None, "2 s"), (None, float("nan"))])
def test_a_measured_exposure_of_what_is_no_thing_or_no_moment_is_refused(script, given, at) -> None:
    with pytest.raises((TypeError, ValueError), match="P.measured_exposure"):
        P.measured_exposure(given, at=at)


def test_a_number_is_known_again_by_the_words_that_ask_for_it(script, capsys) -> None:
    """Not by its place in the script: with two asks changed about, or one of another thing, each has its own or none."""
    def two(turned: bool, other=False):
        def make():
            s = P.Scene()
            near, far = P.Sphere(), P.Sphere().shift(3 * P.RIGHT)
            s.add(near, far)
            first = None if turned or other else P.measured_exposure(near)
            goes = P.measured_exposure(far)
            first = P.measured_exposure(near, at=2) if other else P.measured_exposure(near) if turned else first
            s.camera.exposure = first
            s.play(s.camera.animate.set(exposure=goes - 1), run_time=1)
            return s
        return make

    first = []
    Meter(lambda frame, nodes: 1.0 if nodes == (first or first.append(nodes) or [nodes])[0] else 3.0).run(two(False), script)
    kept = json.loads((script / "scene.exposure.json").read_text())["scene"]["exposures"]
    assert {k: v["exposure"] for k, v in kept.items()} == {"measured_exposure(near) of a Sphere": 1.0, "measured_exposure(far) of a Sphere": 3.0}
    blind = Meter(lambda *_: JobFailed("meter", 0, "no device on this host"))
    assert blind.run(two(True), script)[1]
    from palladion.three_d import metered

    assert {a.words: a.number for a in metered.ASKED} == {"measured_exposure(far) of a Sphere": 3.0, "measured_exposure(near) of a Sphere": 1.0}
    assert blind.run(two(True, other=True), script)[1] is False and "needs a machine that can draw" in capsys.readouterr().err


def test_a_theme_and_a_rehearsal_have_numbers_of_their_own(script) -> None:
    night, plain = SimpleNamespace(theme="NIGHT", rehearse=False), SimpleNamespace(theme=None, rehearse=False)
    Meter(lambda *_: 3.0).run(lit(), script, night)
    Meter(lambda *_: 1.0).run(lit(), script, plain)
    blind = Meter(lambda *_: JobFailed("meter", 0, "no device on this host"))
    assert 3.0 in numbers(blind.run(lit(), script, night)[2])
    assert 1.0 in numbers(blind.run(lit(), script, plain)[2])
    assert blind.run(lit(), script, SimpleNamespace(theme=None, rehearse=True))[1] is False
