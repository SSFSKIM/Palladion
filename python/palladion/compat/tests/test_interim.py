"""The 3D names another child builds (`owners.INTERIM`): until they land, each raises
MANIM_FORM_UNSUPPORTED where an author writes it, naming the form that builds today, and each form
builds as the message words it: its code is taken from the refusal the author's own call raises
and run in an author's namespace (`from palladion import *`). Where a form claims Manim's frame, the geometry it gives
is checked against the pinned release (Manim CE 0.20.1): the camera against
`ThreeDCamera.generate_rotation_matrix` and `project_points` (manim/camera/three_d_camera.py), and
moved by `move_camera`'s form as Manim moves it, in its run time and its `smooth` (with pld-ir); the
axes' points and ends against `ThreeDAxes.__init__` and `coords_to_point`, ranges that do not hold 0
included; the tube and the cylinder against Manim's `Cylinder`, over the domains the surfaces are
built on; content fixed in the frame on the screen; a fixed orientation's place against Manim's
projection of its centre. Its light is in the wire, and the
solids' normals face out (a `ParametricSurface` is drawn on the side `d/du x d/dv` points to).
Nothing here renders a frame."""

from __future__ import annotations

import json
import os
import re
import subprocess
from pathlib import Path

import numpy as np
import pytest

import palladion
from palladion import BLUE_D, PI, RIGHT, UP, WHITE, InWorld, ParametricSurface, Square, ValueTracker
from palladion.compat import owners as O
from palladion.compat import regen
from palladion.compat.idioms import InterimError
from palladion.compat.table import ROWS
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import srgb_to_linear
from palladion.timeline import Scene


def _raises(op, *needles) -> DiagnosticError:
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    for n in needles:
        assert n in str(e), str(e)
    return e


_THREE_D = [("top", "ThreeDScene"), ("top", "ThreeDAxes"), ("top", "Line3D"), ("top", "Cylinder"),
             ("Scene", "set_camera_orientation"), ("Scene", "move_camera"), ("Scene", "add_fixed_in_frame_mobjects"),
             ("Scene", "add_fixed_orientation_mobjects")]


def test_each_3d_name_is_an_interim_row_where_it_is_written():
    rows = {(r.receiver, r.name): r for r in ROWS}
    for key in _THREE_D:
        r = rows[key]
        assert r.check == "interim" and r.form == O.INTERIM[key] and r.form.startswith("not built yet; "), r
    assert rows[("top", "ThreeDAxes")].child == "V7"  # a C3 row keeps its child
    assert rows[("top", "Line3D")].child == "C5" and rows[("Scene", "move_camera")].child == "C5"


def test_the_names_raise_and_the_scene_methods_are_absent_to_a_probe():
    _raises(lambda: palladion.ThreeDScene(), "scene = Scene()", "cam = Camera()")
    _raises(lambda: palladion.ThreeDAxes(), "c2p = lambda x, y, z: ", "ends = [(c2p(x_min, y0, z0)")
    _raises(lambda: palladion.Line3D((0, 0, 0), (1, 0, 0)), "resolution=(1, 24)")
    _raises(lambda: palladion.Cylinder(), "Group(ParametricSurface(")
    s = Scene()
    _raises(lambda: s.set_camera_orientation(phi=1.0, theta=0.5), "cam.rotation = (")
    _raises(lambda: s.move_camera(phi=1.0), "Parallel(phi.animate(run_time=r).set_value(phi1)")
    _raises(lambda: s.add_fixed_in_frame_mobjects(Square()), "`scene.add(*mobjects)`")
    _raises(lambda: s.add_fixed_orientation_mobjects(Square()), "mob.move_to(np.array([q[0], q[1], 0])")
    assert not hasattr(s, "set_camera_orientation") and not hasattr(s, "move_camera")
    with pytest.raises(InterimError):
        s.add_fixed_in_frame_mobjects


def test_deleting_an_entry_restores_the_classifications_row(monkeypatch):
    monkeypatch.setattr(O, "INTERIM", {k: v for k, v in O.INTERIM.items() if k not in _THREE_D})
    rows = {(r.receiver, r.name): r for r in regen.generate()}
    assert rows[("top", "ThreeDAxes")].check == "construct" and rows[("top", "ThreeDAxes")].child == "V7"
    assert ("top", "ThreeDScene") not in rows and ("top", "Line3D") not in rows
    assert ("Scene", "move_camera") not in rows


def test_an_interim_name_the_classification_does_not_place_is_refused(monkeypatch):
    monkeypatch.setattr(O, "INTERIM", {("top", "NoSuchManimName"): "not built yet; x"})
    with pytest.raises(regen.Unplaced, match="NoSuchManimName"):
        regen.generate()


# -- the forms, as worded ---------------------------------------------------------------------
# Each form is read from the refusal an author's call raises, not from `owners.INTERIM`.

_CALLS = {
    ("top", "ThreeDScene"): lambda: palladion.ThreeDScene(),
    ("top", "ThreeDAxes"): lambda: palladion.ThreeDAxes(x_range=(-1, 5, 1), y_range=(1, 5, 1)),
    ("top", "Line3D"): lambda: palladion.Line3D((-1, 0.5, 0), (2, 1, 1)),
    ("top", "Cylinder"): lambda: palladion.Cylinder(radius=0.8, height=2.0),
    ("Scene", "set_camera_orientation"): lambda: Scene().set_camera_orientation(phi=1.2, theta=-1.0),
    ("Scene", "move_camera"): lambda: Scene().move_camera(phi=1.4, theta=0.5, run_time=2.5),
    ("Scene", "add_fixed_in_frame_mobjects"): lambda: Scene().add_fixed_in_frame_mobjects(Square()),
    ("Scene", "add_fixed_orientation_mobjects"): lambda: Scene().add_fixed_orientation_mobjects(Square()),
}


def _message(receiver: str, name: str) -> str:
    """The refusal the author's call raises, as the author reads it."""
    with pytest.raises(DiagnosticError) as info:
        _CALLS[(receiver, name)]()
    assert info.value.code == "MANIM_FORM_UNSUPPORTED", str(info.value)
    return str(info.value)


def _spans(form: str) -> list[str]:
    """The message's code, each `...` span as written."""
    return re.findall(r"`([^`]+)`", form)


def _span(form: str, start: str) -> str:
    """The one span of `form` that begins with `start`, whole."""
    (span,) = [x for x in _spans(form) if x.startswith(start)]
    return span


def _author(**names) -> dict:
    """An author's namespace: the package's vocabulary, and the names the message leaves to them."""
    ns: dict = {}
    exec("from palladion import *", ns)
    ns.update(names)
    return ns


_CAMERA_STEPS = ("from palladion.core import ", "p, t = ", "a, b = ", "cam = Camera()", "s = normalize(")


def _camera_spans(form: str) -> list[str]:
    """The camera and light's code in `form`, in the order the message gives it."""
    spans = [x for x in _spans(form) if x.startswith(_CAMERA_STEPS)]
    assert [next(k for k in _CAMERA_STEPS if x.startswith(k)) for x in spans] == list(_CAMERA_STEPS), spans
    return spans


def _three_d_scene(phi, theta, name: str = "ThreeDScene") -> dict:
    """ThreeDScene's refusal run as worded (its scene), with the camera and light of `name`'s (one
    of the three that carry them), `phi` and `theta` the trackers it names: the namespace holds
    `scene`, `cam`, `sun` and `sky`."""
    ns = _author(phi=phi, theta=theta)
    exec(_span(_message("top", "ThreeDScene"), "scene = "), ns)
    for code in _camera_spans(_message("top" if name == "ThreeDScene" else "Scene", name)):
        exec(code, ns)
    return ns


class _Held:
    """A tracker holding a number (`get_value()` a float), so the form's camera is numbers."""

    def __init__(self, value: float):
        self.value = value

    def get_value(self) -> float:
        return self.value


def _wire_nodes(scene) -> list:
    pkg = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0)
    comp = pkg.Composition()
    return [comp.Nodes(j) for j in range(comp.NodesLength())]


def _lights(scene) -> list:
    """The kinds of the Light nodes of the scene's wire, as the schema reads them."""
    out = []
    for n in _wire_nodes(scene):
        if n.KindType() == fb.NodeKind.Light:
            t, light = n.Kind(), fb.Light()
            light.Init(t.Bytes, t.Pos)
            out.append(light.Kind())
    return sorted(out)


def test_the_camera_and_its_light_are_one_form_shared_by_the_three_names():
    for receiver, name in (("top", "ThreeDScene"), ("Scene", "set_camera_orientation"), ("Scene", "move_camera")):
        message = _message(receiver, name)
        assert O._CAMERA in message, name
        assert len(_camera_spans(message)) == len(_CAMERA_STEPS)
    assert "adds 0.5 (n.l)^3 to a face's sRGB colour" in O._CAMERA  # the shading difference, named


def test_the_three_d_scene_form_as_worded_builds_and_carries_manims_light():
    ns = _three_d_scene(ValueTracker(68 * PI / 180), ValueTracker(-56 * PI / 180))
    scene = ns["scene"]
    assert isinstance(scene, Scene)
    scene.add(ParametricSurface(lambda u, v: (u, v, 0.0), resolution=(2, 2)))
    assert _lights(scene) == [fb.LightKind.Directional, fb.LightKind.Environment]  # the light is in the wire
    # the sun shines from Manim's light source: its local +Z (towards the light) is that direction
    to_light = _quaternion_matrix(tuple(float(x) for x in ns["sun"].rotation)) @ (0, 0, 1)
    np.testing.assert_allclose(to_light, np.array([-7.0, -9.0, 10.0]) / np.sqrt(230.0), atol=1e-12)
    # the camera follows the trackers through the timeline
    assert all(getattr(x, "has_time", False) for x in (*ns["cam"].rotation, *ns["cam"].translation))


def test_the_move_camera_form_as_worded_builds():
    ns = _three_d_scene(ValueTracker(68 * PI / 180), ValueTracker(-56 * PI / 180), "move_camera")
    ns.update(phi1=90 * PI / 180, theta1=0.0, r=2.5)
    ns["scene"].timeline = eval(_span(_message("Scene", "move_camera"), "Parallel("), ns)
    assert ns["scene"].to_wire()


def _quaternion_matrix(q) -> np.ndarray:
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _manim_rotation(phi, theta, gamma=0.0) -> np.ndarray:
    """`ThreeDCamera.generate_rotation_matrix`: rotation_about_z(gamma) . Rx(-phi) . rotation_about_z(-theta - 90°)."""
    def rz(a):
        return np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]])
    c, s = np.cos(-phi), np.sin(-phi)
    rx = np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    return rz(gamma) @ rx @ rz(-theta - PI / 2)


def _check_manims_camera(q, eye, phi, theta, atol: float = 1e-11) -> None:
    """A camera at `eye` turned by quaternion `q` (looking down its local -Z, 4 units to the top
    of the frame at focal distance 20) puts each point where Manim's `project_points` does."""
    M, R = _quaternion_matrix(q), _manim_rotation(phi, theta)
    np.testing.assert_allclose(M, R.T, atol=atol)
    np.testing.assert_allclose(eye, R.T @ (0, 0, 20), atol=atol * 20)
    rng = np.random.default_rng(7)
    for x in rng.uniform(-3, 3, (16, 3)):
        v = M.T @ (x - eye)
        screen = v[:2] / -v[2] * 4 / np.tan(np.arctan(4 / 20))
        rx = R @ x
        np.testing.assert_allclose(screen, rx[:2] * 20 / (20 - rx[2]), atol=atol * 20)


@pytest.mark.parametrize("name", ["ThreeDScene", "set_camera_orientation", "move_camera"])
@pytest.mark.parametrize("phi, theta", [(68, -56), (88, -90), (90, -16), (90, 0), (30, 120)])
def test_the_camera_form_as_worded_projects_as_manims_three_d_camera(phi, theta, name):
    phi, theta = phi * PI / 180, theta * PI / 180
    cam = _three_d_scene(_Held(phi), _Held(theta), name)["cam"]  # the trackers' values before the timeline
    assert float(cam.vertical_fov) == pytest.approx(2 * np.arctan(4 / 20))
    _check_manims_camera(tuple(float(x) for x in cam.rotation), np.array([float(x) for x in cam.translation]),
                         phi, theta)


_ROOT = Path(__file__).resolve().parents[4]


@pytest.fixture
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(_ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return exe


def _hex(values) -> np.ndarray:
    return np.array([float.fromhex(v) for v in values])


def _manim_smooth(t: float, inflection: float = 10.0) -> float:
    """`manim.utils.rate_functions.smooth` of the pinned release, the default `rate_func`."""
    def sigmoid(x):
        return 1.0 / (1 + np.exp(-x))
    error = sigmoid(-inflection / 2)
    return min(max((sigmoid(inflection * (t - 0.5)) - error) / (1 - 2 * error), 0), 1)


def test_the_move_camera_form_moves_the_camera_as_manim_does(pld_ir, tmp_path):
    """Manim's `move_camera(phi=phi1, theta=theta1, run_time=r)` plays its trackers'
    `animate.set_value` for `r` seconds at the default `smooth` (`ThreeDScene.move_camera`)."""
    phi0, theta0, phi1, theta1, r = 68 * PI / 180, -56 * PI / 180, 80 * PI / 180, 30 * PI / 180, 2.5
    ns = _three_d_scene(ValueTracker(phi0), ValueTracker(theta0), "move_camera")
    ns.update(phi1=phi1, theta1=theta1, r=r)
    scene = ns["scene"]
    scene.timeline = eval(_span(_message("Scene", "move_camera"), "Parallel("), ns)
    fps = scene.frame_rate
    wire, pkg = tmp_path / "s.wire", tmp_path / "s.pldn"
    wire.write_bytes(scene.to_wire())
    built = subprocess.run([pld_ir, "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    dump = json.loads(subprocess.run([pld_ir, "dump", str(pkg)], capture_output=True, text=True, check=True).stdout)
    (camera,) = [str(n["id"]) for n in dump["composition"]["nodes"] if n["type_name"] == "Camera"]
    out = subprocess.run([pld_ir, "evaluate", str(pkg)], capture_output=True, text=True)
    assert out.returncode == 0, out.stderr
    frames = {line["frame"]: line["nodes"] for line in map(json.loads, out.stdout.splitlines())}
    last = max(frames)
    assert last == r * fps  # the play lasts r seconds
    early = round(0.3 * r * fps)  # away from the middle, where linear and smooth part most
    for f in (0, early, last):
        alpha = _manim_smooth(f / (r * fps))
        cam = frames[f][camera]["properties"]
        _check_manims_camera(_hex(cam["rotation"]), _hex(cam["translation"]), phi0 + (phi1 - phi0) * alpha,
                             theta0 + (theta1 - theta0) * alpha, atol=1e-9)


def _normal(fn, u, v, h=1e-6) -> np.ndarray:
    """d/du x d/dv of `fn` at (u, v), the side a one-sided ParametricSurface is drawn on."""
    du = (np.asarray(fn(u + h, v), float) - np.asarray(fn(u - h, v), float)) / (2 * h)
    dv = (np.asarray(fn(u, v + h), float) - np.asarray(fn(u, v - h), float)) / (2 * h)
    return np.cross(du, dv)


def _built(*mobjects) -> bytes:
    scene = _three_d_scene(ValueTracker(1.2), ValueTracker(-1.0))["scene"]
    scene.add(*mobjects)
    return scene.to_wire()


def _colour(s):
    return tuple(s.node.base("base_color"))


def _domain(surface, n: int = 24):
    """The grid of parameters the built surface spans (its node's `u_range` and `v_range`), ends
    included: the u values, the v values."""
    (u0, u1), (v0, v1) = surface.node.u_range, surface.node.v_range
    return np.linspace(u0, u1, n + 1), np.linspace(v0, v1, n + 1)


def _ring(points, centre, axis, radius) -> None:
    """`points`, in order, go once round a circle of `radius` about `axis` through `centre`, each
    the same step on from the last and the last back on the first (a whole turn, closed)."""
    pts = [np.asarray(p, float) - centre for p in points]
    for p in pts:
        assert abs(np.dot(p, axis)) < 1e-12 and np.linalg.norm(p) == pytest.approx(radius, abs=1e-12), p
    np.testing.assert_allclose(pts[0], pts[-1], atol=1e-12)  # closed
    step = 2 * np.pi / (len(pts) - 1)
    for p, q in zip(pts, pts[1:]):
        turn = np.arctan2(np.dot(np.cross(p, q), axis), np.dot(p, q))
        assert turn == pytest.approx(step, abs=1e-9) or turn == pytest.approx(-step, abs=1e-9), turn


def _tube(form: str, ns: dict):
    """The tube's code in `form`, run as worded in `ns` (which holds `start`, `end`, `r` and `c`):
    the surface and its function."""
    exec(_span(form, "a = normalize("), ns)
    exec(_span(form, "b = normalize("), ns)
    code = _span(form, "ParametricSurface(lambda u, v: ")
    fn = eval(re.match(r"ParametricSurface\((lambda u, v: .*), u_range=", code).group(1), ns)
    return eval(code, ns), fn


def _check_manims_tube(surface, fn, start, end, r) -> None:
    """Manim's Line3D is a cylinder of radius `r` from `start` to `end`: over the built surface's
    whole domain, each point lies `r` from the segment, as far along it as its u is through the
    domain; its first u is the ring about `start`, its last the ring about `end`, each v goes
    once round, and its normals face out."""
    axis, length = (end - start) / np.linalg.norm(end - start), np.linalg.norm(end - start)
    us, vs = _domain(surface)
    for u, centre in ((us[0], start), (us[-1], end)):
        _ring([fn(u, v) for v in vs], centre, axis, r)
    for u in us:
        for v in vs:
            q = np.asarray(fn(u, v), float) - start
            along = np.dot(q, axis)
            assert along == pytest.approx((u - us[0]) / (us[-1] - us[0]) * length, abs=1e-12), (u, v)
            radial = q - along * axis
            assert np.linalg.norm(radial) == pytest.approx(r, abs=1e-12), (u, v)
            assert np.dot(_normal(fn, u, v), radial) > 0, (u, v)


def test_the_line3d_form_as_worded_builds_as_manims_tube():
    form = _message("top", "Line3D")
    assert "leaves out Manim's end discs" in form
    start, end = np.array([-1.0, 0.5, 0.0]), np.array([2.0, 1.0, 1.0])
    ns = _author(start=start, end=end, r=0.02, c=BLUE_D)  # Manim's thickness; its colour when none is given
    tube, fn = _tube(form, ns)
    _check_manims_tube(tube, fn, start, end, 0.02)
    assert _built(tube) and _colour(tube) == srgb_to_linear(BLUE_D)
    ns = _author(start=np.array([0.0, 0.0, -1.0]), end=np.array([0.0, 0.0, 2.0]), r=0.02, c=BLUE_D)  # along OUT
    assert np.allclose(np.cross(ns["end"] - ns["start"], [0, 0, 1]), 0)  # the remedy's own choice of RIGHT
    tube, fn = _tube(form, ns)
    _check_manims_tube(tube, fn, ns["start"], ns["end"], 0.02)
    assert _built(tube)


def _origin_shift(lo, hi) -> float:
    """Manim's `Axes._origin_shift`: 0, or the end of the range nearest it."""
    return lo if lo > 0 else hi if hi < 0 else 0.0


def _manim_three_d_axes(x_range, y_range, z_range):
    """The pinned release's ThreeDAxes at its default lengths, built as its `__init__` builds it:
    each NumberLine shifted so its `_origin_shift` number is at ORIGIN (`Axes._create_axis`), the
    y axis turned to UP; the pair shifted so their ranges' middle is at ORIGIN (`Axes.__init__`);
    the z axis turned to OUT and shifted so its origin is the x axis's (`ThreeDAxes.__init__`).
    Returns `coords_to_point` and each axis's two ends."""
    (x_min, x_max), (y_min, y_max), (z_min, z_max) = x_range[:2], y_range[:2], z_range[:2]
    xo, yo, zo = _origin_shift(x_min, x_max), _origin_shift(y_min, y_max), _origin_shift(z_min, z_max)

    def line(o, unit, direction, shift):
        return lambda n: (n - o) * unit * np.asarray(direction, float) + shift

    nx = line(xo, 10.5 / (x_max - x_min), RIGHT, np.zeros(3))
    ny = line(yo, 10.5 / (y_max - y_min), UP, np.zeros(3))
    middle = -(nx((x_min + x_max) / 2) + ny((y_min + y_max) / 2) - nx(xo))  # `self.shift(-self.coords_to_point(...))`
    nx = line(xo, 10.5 / (x_max - x_min), RIGHT, middle)
    ny = line(yo, 10.5 / (y_max - y_min), UP, middle)
    nz = line(zo, 6.5 / (z_max - z_min), (0, 0, 1), nx(xo))

    def c2p(x, y, z):
        origin = nx(xo)
        return nx(x) + (ny(y) - origin) + (nz(z) - origin)

    return c2p, [(nx(x_min), nx(x_max)), (ny(y_min), ny(y_max)), (nz(z_min), nz(z_max))]


@pytest.mark.parametrize("x_range, y_range, z_range", [((-6, 6, 1), (-5, 5, 1), (-4, 4, 1)),
                                                       ((-1, 5, 1), (1, 5, 1), (-6, -2, 1)),
                                                       ((2, 8, 1), (-5, -1, 1), (0, 3, 1))])
def test_the_three_d_axes_form_as_worded_builds_at_manims_points_and_axes(x_range, y_range, z_range):
    form = _message("top", "ThreeDAxes")
    assert "narrow with distance" in form and "draw no ticks or tips" in form
    ns = _author(x_range=x_range, y_range=y_range, z_range=z_range)
    exec(_span(form, "(x_min, x_max), (y_min, y_max), (z_min, z_max) = "), ns)
    c2p, ends = _manim_three_d_axes(x_range, y_range, z_range)
    for x, y, z in [(0, 0, 0), (x_range[0], y_range[1], z_range[1]), (3, 2, z_range[0]), (4.5, -0.5, 2.5)]:
        np.testing.assert_allclose(ns["c2p"](x, y, z), c2p(x, y, z), atol=1e-12)
    for (start, end), (want_start, want_end) in zip(ns["ends"], ends, strict=True):  # each axis where Manim's runs
        np.testing.assert_allclose(start, want_start, atol=1e-12)
        np.testing.assert_allclose(end, want_end, atol=1e-12)
    exec(_span(form, "r = "), ns)
    exec(_span(form, "c = "), ns)
    assert (ns["r"], ns["c"]) == (0.01, WHITE)
    tubes = []
    for i in range(3):
        ns["i"] = i
        exec(_span(form, "start, end = ends[i]"), ns)
        tube, fn = _tube(form, ns)  # the third along OUT: the remedy crosses it with RIGHT
        _check_manims_tube(tube, fn, np.asarray(ns["start"], float), np.asarray(ns["end"], float), 0.01)
        tubes.append(tube)
    assert _built(*tubes) and all(_colour(t) == srgb_to_linear(WHITE) for t in tubes)


def test_the_cylinder_form_as_worded_builds_as_manims_cylinder():
    form = _message("top", "Cylinder")
    r, h = 0.8, 2.0
    code = _span(form, "Group(ParametricSurface(")
    ns = _author(r=r, h=h, c=BLUE_D)
    cylinder = eval(code, ns)
    wall, top, bottom = (eval(m, ns) for m in re.findall(r"(lambda \w, v: \(.*?\)), [uv]_range=", code))
    surfaces = cylinder.submobjects
    assert len(surfaces) == 3
    # Manim's Cylinder(radius=r, height=h): its wall r from OUT between -h/2 and h/2, its ends discs
    # of radius r at h/2 and -h/2; over each built surface's whole domain, every normal faces out
    axis = np.array([0.0, 0.0, 1.0])
    us, vs = _domain(surfaces[0])
    for v, z in ((vs[0], -h / 2), (vs[-1], h / 2)):  # the wall's two rims, a whole turn each
        _ring([wall(u, v) for u in us], np.array([0.0, 0.0, z]), axis, r)
    for u in us:  # each point of the wall r from OUT, as high as its v is through the domain
        for v in vs:
            p = np.asarray(wall(u, v), float)
            assert np.hypot(p[0], p[1]) == pytest.approx(r, abs=1e-12), (u, v)
            assert p[2] == pytest.approx(-h / 2 + (v - vs[0]) / (vs[-1] - vs[0]) * h, abs=1e-12), (u, v)
            assert np.dot(_normal(wall, u, v), p - np.dot(p, axis) * axis) > 0, (u, v)
    for end, surface, z in ((top, surfaces[1], h / 2), (bottom, surfaces[2], -h / 2)):
        ss, vs = _domain(surface)
        assert all(np.allclose(end(ss[0], v), (0.0, 0.0, z), atol=1e-12) for v in vs)  # its centre
        _ring([end(ss[-1], v) for v in vs], np.array([0.0, 0.0, z]), axis, r)  # its rim, the wall's
        for s_ in ss:  # each point of the disc at its height, as far out as its s is through the domain
            for v in vs:
                p = np.asarray(end(s_, v), float)
                assert p[2] == z and np.hypot(p[0], p[1]) == pytest.approx(
                    (s_ - ss[0]) / (ss[-1] - ss[0]) * r, abs=1e-12), (z, s_, v)
                if s_ > ss[0]:
                    assert _normal(end, s_, v)[2] * np.sign(z) > 0, (z, s_, v)
    assert _built(cylinder) and all(_colour(m) == srgb_to_linear(BLUE_D) for m in surfaces)


def test_the_fixed_orientation_form_as_worded_puts_the_mobject_at_manims_projection():
    form = _message("Scene", "add_fixed_orientation_mobjects")
    phi, theta = 68 * PI / 180, -56 * PI / 180
    mob = Square(0.3).move_to((2.0, -1.0, 1.5))
    centre = mob.get_center()
    ns = _author(phi=phi, theta=theta, mob=mob, scene=Scene())
    for start in ("R = ", "q = ", "mob.move_to(", "scene.add("):
        exec(_span(form, start), ns)
    rq = _manim_rotation(phi, theta) @ centre  # Manim's projection of its centre
    np.testing.assert_allclose(mob.get_center()[:2], rq[:2] * 20 / (20 - rq[2]), atol=1e-12)
    assert _embedding(ns["scene"], b"Square") == fb.Embedding.Screen  # drawn on the screen, as the form says


def _embedding(scene, type_name: bytes) -> int:
    """The embedding the one node of `type_name` resolves to in the scene's wire: its own, else
    its nearest ancestor's that is not Inherit, else Screen (a root that inherits)."""
    nodes = _wire_nodes(scene)
    (j,) = [k for k, n in enumerate(nodes) if n.TypeName() == type_name]
    while nodes[j].Embedding() == fb.Embedding.Inherit and nodes[j].Parent() >= 0:
        j = nodes[j].Parent()
    e = nodes[j].Embedding()
    return fb.Embedding.Screen if e == fb.Embedding.Inherit else e


def test_the_fixed_in_frame_form_as_worded_draws_on_the_screen_in_a_3d_scene():
    code = _span(_message("Scene", "add_fixed_in_frame_mobjects"), "scene.add(")
    ns = _three_d_scene(ValueTracker(1.2), ValueTracker(-1.0))
    ns["mobjects"] = [Square(key="fixed")]
    exec(code, ns)
    assert _embedding(ns["scene"], b"Square") == fb.Embedding.Screen  # on the screen, whatever the camera does
    held = _three_d_scene(ValueTracker(1.2), ValueTracker(-1.0))
    held["scene"].add(InWorld(Square()))  # what it is not: content placed in the world
    assert _embedding(held["scene"], b"Square") == fb.Embedding.PlanarInWorld
