"""The 3D names another child builds (`owners.INTERIM`): until they land, each raises
MANIM_FORM_UNSUPPORTED where an author writes it, naming the form that builds today, and each form
builds as the message words it: its code is taken from the message and run in an author's
namespace (`from palladion import *`). Where a form claims Manim's frame, the geometry it gives
is checked against the pinned release (Manim CE 0.20.1): the camera against
`ThreeDCamera.generate_rotation_matrix` and `project_points` (manim/camera/three_d_camera.py), and
moved by `move_camera`'s form as Manim moves it (with pld-ir); the axes' points against
`ThreeDAxes.coords_to_point`; the tube and the cylinder against Manim's `Cylinder`; a fixed
orientation's place against Manim's projection of its centre. Its light is in the wire, and the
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
from palladion import BLUE_D, PI, RIGHT, TAU, WHITE, ParametricSurface, Square, ValueTracker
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


def _form(receiver: str, name: str) -> str:
    return O.INTERIM[(receiver, name)]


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
    _raises(lambda: palladion.ThreeDAxes(), "Axes(x_range, y_range, x_length=10.5, y_length=10.5).c2p(x, y)")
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
    """`_CAMERA`'s code in `form`, in the order the message gives it."""
    spans = [x for x in _spans(form) if x.startswith(_CAMERA_STEPS)]
    assert [next(k for k in _CAMERA_STEPS if x.startswith(k)) for x in spans] == list(_CAMERA_STEPS), spans
    return spans


def _three_d_scene(phi, theta, form: str | None = None) -> dict:
    """ThreeDScene's form run as worded (its scene), with the camera and light of `form` (one of
    the three that carry them), `phi` and `theta` the trackers it names: the namespace holds
    `scene`, `cam`, `sun` and `sky`."""
    form = form or _form("top", "ThreeDScene")
    ns = _author(phi=phi, theta=theta)
    exec(_span(_form("top", "ThreeDScene"), "scene = "), ns)
    for code in _camera_spans(form):
        exec(code, ns)
    return ns


class _Held:
    """A tracker holding a number (`get_value()` a float), so the form's camera is numbers."""

    def __init__(self, value: float):
        self.value = value

    def get_value(self) -> float:
        return self.value


def _lights(scene) -> list:
    """The kinds of the Light nodes of the scene's wire, as the schema reads them."""
    pkg = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0)
    comp, out = pkg.Composition(), []
    for j in range(comp.NodesLength()):
        n = comp.Nodes(j)
        if n.KindType() == fb.NodeKind.Light:
            t, light = n.Kind(), fb.Light()
            light.Init(t.Bytes, t.Pos)
            out.append(light.Kind())
    return sorted(out)


def test_the_camera_and_its_light_are_one_form_shared_by_the_three_names():
    for key in (("top", "ThreeDScene"), ("Scene", "set_camera_orientation"), ("Scene", "move_camera")):
        assert O._CAMERA in _form(*key), key
        assert len(_camera_spans(_form(*key))) == len(_CAMERA_STEPS)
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
    form = _form("Scene", "move_camera")
    ns = _three_d_scene(ValueTracker(68 * PI / 180), ValueTracker(-56 * PI / 180), form)
    ns.update(phi1=90 * PI / 180, theta1=0.0, r=1.5)
    ns["scene"].timeline = eval(_span(form, "Parallel("), ns)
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


def _check_manims_camera(q, eye, phi, theta) -> None:
    """A camera at `eye` turned by quaternion `q` (looking down its local -Z, 4 units to the top
    of the frame at focal distance 20) puts each point where Manim's `project_points` does."""
    M, R = _quaternion_matrix(q), _manim_rotation(phi, theta)
    np.testing.assert_allclose(M, R.T, atol=1e-12)
    np.testing.assert_allclose(eye, R.T @ (0, 0, 20), atol=1e-11)
    rng = np.random.default_rng(7)
    for x in rng.uniform(-3, 3, (16, 3)):
        v = M.T @ (x - eye)
        screen = v[:2] / -v[2] * 4 / np.tan(np.arctan(4 / 20))
        rx = R @ x
        np.testing.assert_allclose(screen, rx[:2] * 20 / (20 - rx[2]), atol=1e-11)


@pytest.mark.parametrize("phi, theta", [(68, -56), (88, -90), (90, -16), (90, 0), (30, 120)])
def test_the_camera_form_as_worded_projects_as_manims_three_d_camera(phi, theta):
    phi, theta = phi * PI / 180, theta * PI / 180
    cam = _three_d_scene(_Held(phi), _Held(theta))["cam"]  # the trackers' values before the timeline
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


def test_the_move_camera_form_moves_the_camera_as_manim_does_and_the_fixed_content_stays(pld_ir, tmp_path):
    form = _form("Scene", "move_camera")
    phi0, theta0, phi1, theta1 = 68 * PI / 180, -56 * PI / 180, 80 * PI / 180, 30 * PI / 180
    ns = _three_d_scene(ValueTracker(phi0), ValueTracker(theta0), form)
    ns.update(phi1=phi1, theta1=theta1, r=1.0, mobjects=[Square().shift(2 * RIGHT)])
    exec(_span(_form("Scene", "add_fixed_in_frame_mobjects"), "scene.add("), ns)
    ns["scene"].timeline = eval(_span(form, "Parallel("), ns)
    wire, pkg = tmp_path / "s.wire", tmp_path / "s.pldn"
    wire.write_bytes(ns["scene"].to_wire())
    built = subprocess.run([pld_ir, "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    dump = json.loads(subprocess.run([pld_ir, "dump", str(pkg)], capture_output=True, text=True, check=True).stdout)
    ids = {n["type_name"]: str(n["id"]) for n in dump["composition"]["nodes"] if n["type_name"] in ("Camera", "Square")}
    out = subprocess.run([pld_ir, "evaluate", str(pkg)], capture_output=True, text=True)
    assert out.returncode == 0, out.stderr
    frames = [json.loads(line)["nodes"] for line in out.stdout.splitlines()]
    for frame, (phi, theta) in ((frames[0], (phi0, theta0)), (frames[-1], (phi1, theta1))):
        cam = frame[ids["Camera"]]["properties"]
        _check_manims_camera(_hex(cam["rotation"]), _hex(cam["translation"]), phi, theta)
    # the content fixed in the frame keeps its place while the camera moves
    np.testing.assert_array_equal(_hex(frames[0][ids["Square"]]["world"]), _hex(frames[-1][ids["Square"]]["world"]))


def _normal(fn, u, v, h=1e-6) -> np.ndarray:
    """d/du x d/dv of `fn` at (u, v), the side a one-sided ParametricSurface is drawn on."""
    du = (np.asarray(fn(u + h, v), float) - np.asarray(fn(u - h, v), float)) / (2 * h)
    dv = (np.asarray(fn(u, v + h), float) - np.asarray(fn(u, v - h), float)) / (2 * h)
    return np.cross(du, dv)


def _outward(fn, axis_point, axis, samples) -> None:
    """Each sampled normal points away from the axis (the near wall faces a viewer outside)."""
    for u, v in samples:
        p = np.asarray(fn(u, v), float)
        radial = (p - axis_point) - np.dot(p - axis_point, axis) * axis
        assert np.dot(_normal(fn, u, v), radial) > 0, (u, v)


_GRID = [(u, v) for u in (0.1, 0.5, 0.9) for v in np.linspace(0.05, TAU - 0.05, 9)]


def _built(*mobjects) -> bytes:
    scene = _three_d_scene(ValueTracker(1.2), ValueTracker(-1.0))["scene"]
    scene.add(*mobjects)
    return scene.to_wire()


def _colour(s):
    return tuple(s.node.base("base_color"))


def _tube(form: str, ns: dict, along_out: bool = False):
    """`_TUBE`'s code in `form`, run as worded in `ns` (which holds `start`, `end`, `r` and `c`):
    the surface and its function. A line along OUT crosses with RIGHT, as the message says."""
    a = _span(form, "a = normalize(")
    exec(a.replace("OUT", "RIGHT") if along_out else a, ns)
    exec(_span(form, "b = normalize("), ns)
    code = _span(form, "ParametricSurface(lambda u, v: ")
    fn = eval(re.match(r"ParametricSurface\((lambda u, v: .*), u_range=", code).group(1), ns)
    return eval(code, ns), fn


def _check_manims_tube(fn, start, end, r) -> None:
    """Manim's Line3D is a cylinder of radius `r` from `start` to `end`: each point of the form's
    function lies `r` from that segment, `u` along it, and its normals face out."""
    axis = (end - start) / np.linalg.norm(end - start)
    for u, v in _GRID:
        p = np.asarray(fn(u, v), float) - start
        along = np.dot(p, axis)
        assert along == pytest.approx(u * np.linalg.norm(end - start), abs=1e-12)
        assert np.linalg.norm(p - along * axis) == pytest.approx(r, abs=1e-12)
    _outward(fn, start, axis, _GRID)


def test_the_line3d_form_as_worded_builds_as_manims_tube():
    form = _form("top", "Line3D")
    assert "leaves out Manim's end discs" in form
    start, end = np.array([-1.0, 0.5, 0.0]), np.array([2.0, 1.0, 1.0])
    ns = _author(start=start, end=end, r=0.02, c=BLUE_D)  # Manim's thickness; its colour when none is given
    tube, fn = _tube(form, ns)
    _check_manims_tube(fn, start, end, 0.02)
    assert _built(tube) and _colour(tube) == srgb_to_linear(BLUE_D)
    ns = _author(start=np.array([0.0, 0.0, -1.0]), end=np.array([0.0, 0.0, 2.0]), r=0.02, c=BLUE_D)  # along OUT
    tube, fn = _tube(form, ns, along_out=True)
    _check_manims_tube(fn, ns["start"], ns["end"], 0.02)
    assert _built(tube)


def _origin_shift(lo, hi) -> float:
    """Manim's `Axes._origin_shift`: 0, or the end of the range nearest it."""
    return lo if lo > 0 else hi if hi < 0 else 0.0


def _manim_three_d_c2p(x_range, y_range, z_range, x, y, z) -> np.ndarray:
    """`ThreeDAxes.coords_to_point` of the pinned release, its default lengths: the x and y axes
    centred on the middle of their ranges (`Axes.__init__`), the z axis 6.5 long through the
    plane's origin, from its own origin (`ThreeDAxes.__init__`)."""
    (x0, x1), (y0, y1), (z0, z1) = x_range[:2], y_range[:2], z_range[:2]
    return np.array([(x - (x0 + x1) / 2) * 10.5 / (x1 - x0), (y - (y0 + y1) / 2) * 10.5 / (y1 - y0),
                     (z - _origin_shift(z0, z1)) * 6.5 / (z1 - z0)])


@pytest.mark.parametrize("x_range, y_range, z_range", [((-6, 6, 1), (-5, 5, 1), (-4, 4, 1)),
                                                       ((-1, 5, 1), (0, 4, 1), (1, 5, 1))])
def test_the_three_d_axes_form_as_worded_builds_at_manims_points(x_range, y_range, z_range):
    form = _form("top", "ThreeDAxes")
    assert "narrow with distance" in form and "draw no ticks or tips" in form
    z_min, z_max = z_range[:2]
    ns = _author(x_range=x_range, y_range=y_range, z_range=z_range, z_min=z_min, z_max=z_max,
                 z0=_origin_shift(z_min, z_max))
    exec(_span(form, "r = "), ns)
    exec(_span(form, "c = "), ns)
    assert (ns["r"], ns["c"]) == (0.01, WHITE)
    _, right = _span(form, "c2p(x, y, z) = ").split(" = ", 1)
    ns["c2p"] = eval(f"lambda x, y, z: {right}", ns)
    for x, y, z in [(0, 0, 0), (x_range[0], y_range[1], z_max), (2, 3, z_min), (4.5, 0.5, 2.5)]:
        np.testing.assert_allclose(ns["c2p"](x, y, z), _manim_three_d_c2p(x_range, y_range, z_range, x, y, z),
                                   atol=1e-12)
    x0, y0 = _origin_shift(*x_range[:2]), _origin_shift(*y_range[:2])
    tubes = []
    for lo, hi, along_out in [((x_range[0], y0, ns["z0"]), (x_range[1], y0, ns["z0"]), False),
                              ((x0, y_range[0], ns["z0"]), (x0, y_range[1], ns["z0"]), False),
                              ((x0, y0, z_min), (x0, y0, z_max), True)]:
        ns.update(start=np.asarray(ns["c2p"](*lo), float), end=np.asarray(ns["c2p"](*hi), float))
        tube, fn = _tube(form, ns, along_out)
        _check_manims_tube(fn, ns["start"], ns["end"], 0.01)
        tubes.append(tube)
    assert _built(*tubes) and _colour(tubes[0]) == srgb_to_linear(WHITE)


def test_the_cylinder_form_as_worded_builds_as_manims_cylinder():
    form = _form("top", "Cylinder")
    r, h = 0.8, 2.0
    code = _span(form, "Group(ParametricSurface(")
    ns = _author(r=r, h=h, c=BLUE_D)
    cylinder = eval(code, ns)
    wall, top, bottom = (eval(m, ns) for m in re.findall(r"(lambda \w, v: \(.*?\)), [uv]_range=", code))
    # Manim's Cylinder(radius=r, height=h): its wall r from OUT between -h/2 and h/2, its ends discs of
    # radius r at h/2 and -h/2; every normal faces out of the solid
    for u in np.linspace(0.05, TAU - 0.05, 9):
        for v in (-h / 2, 0.0, h / 2):
            x, y, z = wall(u, v)
            assert np.hypot(x, y) == pytest.approx(r, abs=1e-12) and z == v
    _outward(wall, np.zeros(3), np.array([0.0, 0.0, 1.0]), [(u, v) for u in np.linspace(0.05, TAU - 0.05, 9)
                                                             for v in (-0.9, 0.0, 0.9)])
    for end, z, facing in ((top, h / 2, 1.0), (bottom, -h / 2, -1.0)):
        assert np.hypot(*end(1.0, 0.7)[:2]) == pytest.approx(r, abs=1e-12) and end(0.0, 0.7)[:2] == (0.0, 0.0)
        for s_, v in [(0.3, 0.4), (0.8, 2.5), (0.5, 5.0)]:
            assert end(s_, v)[2] == z and _normal(end, s_, v)[2] * facing > 0, (z, s_, v)
    assert _built(cylinder) and all(_colour(m) == srgb_to_linear(BLUE_D) for m in cylinder.submobjects)


def test_the_fixed_orientation_form_as_worded_puts_the_mobject_at_manims_projection():
    form = _form("Scene", "add_fixed_orientation_mobjects")
    phi, theta = 68 * PI / 180, -56 * PI / 180
    mob = Square(0.3).move_to((2.0, -1.0, 1.5))
    centre = mob.get_center()
    ns = _author(phi=phi, theta=theta, mob=mob, scene=Scene())
    for start in ("R = ", "q = ", "mob.move_to(", "scene.add("):
        exec(_span(form, start), ns)
    rq = _manim_rotation(phi, theta) @ centre  # Manim's projection of its centre
    np.testing.assert_allclose(mob.get_center()[:2], rq[:2] * 20 / (20 - rq[2]), atol=1e-12)
    assert ns["scene"].to_wire()


def test_the_fixed_in_frame_form_as_worded_builds():
    ns = _author(scene=Scene(), mobjects=[Square(), Square().shift(RIGHT)])
    exec(_span(_form("Scene", "add_fixed_in_frame_mobjects"), "scene.add("), ns)
    assert ns["scene"].to_wire()
