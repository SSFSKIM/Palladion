"""The 2D camera's content group (`timeline/view.py`): a scene's content hangs from one
view group whose transform is the camera's, put in at the compile only when the camera
moves; every read of camera content answers in the group's coordinates, so a moving
camera changes no read, and strokes thicken with the zoom as the pinned Manim's do
(C3 AD6, "A read answers in a named ancestor's coordinates"; AD4, "Units")."""

from __future__ import annotations

import json
import re
import struct
import subprocess

import numpy as np
import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.rate import linear
from palladion.theme import constants as C
from palladion.timeline import view as V
from palladion.timeline.animation import Animation, Change

from .wiremodel import Model

FPS = 10


def square(side=1.0, at=(0.0, 0.0), key=None) -> M.VMobject:
    x, y = at
    m = M.VMobject().set_points_as_corners(
        [[x, y, 0], [x + side, y, 0], [x + side, y + side, 0], [x, y + side, 0], [x, y, 0]])
    m.node.key = key
    return m


class Pan(Animation):
    """The camera's content moved by `shift` and scaled about the origin by `zoom` over
    the animation (a stand-in for `V5`'s camera animations): the group's translation and
    scale, linear in its progress, its scale one magnification for x and y."""

    def __init__(self, scene, carrier, shift=(1.0, 0.5, 0.0), zoom=2.0, **kw):
        super().__init__(carrier, rate_func=linear, **kw)
        self.g, self.shift, self.zoom = V.view_group(scene), shift, zoom

    def changes(self):
        s, z = self.shift, self.zoom
        return [Change(self.g, "translation", lambda p, cur: tuple(c + p * d for c, d in zip(cur, s, strict=True))),
                Change(self.g, "scale", lambda p, cur: (k := cur[0] * (1 + p * (z - 1)), k, 1.0))]


def follower_scene(*, camera=None):
    """A square `a` that moves right, and a square `b` that always sits above it.
    `camera`: None, "still" (the group stated at the identity), "moved" (translated and
    zoomed, held so), or "pan" (a `Pan` during the move)."""
    s = TL.Scene(fps=FPS)
    a, b = square(at=(1.0, 0.5), key="a"), square(0.5, key="b")
    s.add(a, b)
    b.always.next_to(a, C.UP)
    items = [a.animate(run_time=1.0, rate_func=linear).shift(2 * C.RIGHT)]
    if camera in ("still", "moved"):
        g = V.view_group(s)
        g.translation = (0.5, -0.25, 0.0) if camera == "moved" else (0.0, 0.0, 0.0)
        g.scale = (2.0, 2.0, 1.0) if camera == "moved" else (1.0, 1.0, 1.0)
    elif camera == "pan":
        items.append(Pan(s, a, run_time=1.0))
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), TL.Parallel(*items), TL.Wait(1 / FPS))
    return s, {"a": a, "b": b}


def reads_of(model: Model, key: str) -> list[tuple[int, int]]:
    """(channel, frame) of every read of node `key`'s world or boxes."""
    i = model.node(key)
    return [(r.Channel(), r.Frame()) for r in model.reads if r.Node() == i and r.Channel() != 0]


# -- the bytes of a scene whose camera does not move ------------------------------------------
@pytest.mark.parametrize("camera", [None, "still"])
def test_a_scene_whose_camera_never_moves_emits_what_it_did_without_the_group(monkeypatch, camera) -> None:
    s, _ = follower_scene(camera=camera)
    with_hook = s.to_wire()
    monkeypatch.setattr(V, "emit", lambda scene: None)
    assert s.to_wire() == with_hook
    assert V.VIEW_TYPE not in Model(with_hook).types
    assert Model(with_hook).comp.ViewGroup() == 0xFFFFFFFF  # no mark: no field


# -- the group in the tree -----------------------------------------------------------------
@pytest.mark.parametrize("camera", ["moved", "pan"])
def test_every_child_of_the_root_hangs_from_one_view_group(camera) -> None:
    s, h = follower_scene(camera=camera)
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    assert m.types.count(V.VIEW_TYPE) == 1 and m.parents[view] == 0
    assert [i for i, p in enumerate(m.parents) if p == 0] == [view]
    assert m.comp.ViewGroup() == view  # the package's mark
    assert s.core.view_group is None  # rolled back with the compile
    assert m.parents[m.node("a")] == view and m.parents[m.node("b")] == view
    assert s.root.children == [h["a"].node, h["b"].node]  # the compile rolled it back
    assert V.view_group(s).parent is None and not V.view_group(s).children
    assert s.to_wire() == s.to_wire()


# -- choosing the frame --------------------------------------------------------------------
@pytest.mark.parametrize("camera", ["moved", "pan"])
def test_a_read_of_camera_content_answers_in_the_group(camera) -> None:
    s, _ = follower_scene(camera=camera)
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    got = reads_of(m, "a")
    assert got and all(frame == view for _, frame in got), got


def test_a_read_given_its_frame_and_a_read_of_a_node_off_the_tree_stay_as_written() -> None:
    s, h = follower_scene(camera="moved")
    off = square(key="off")  # in no scene: its world is its own
    h["b"].node.opacity = 0.5 + 0.0 * off.node.read_world(12)  # read, never drawn
    framed = h["a"].node.read_world(13, frame=h["a"].node)
    h["b"].node.z_index = 0.0 * framed
    with pytest.raises(ValueError, match="not in this scene"):
        s.to_wire()  # the emitter's own refusal: the read reaches a node outside the scene, as written
    h["b"].node.opacity = 1.0
    m = Model(s.to_wire())
    i = m.node("a")
    assert (i, i) in {(r.Node(), r.Frame()) for r in m.reads}


# -- what the group may hold ---------------------------------------------------------------
def _with(kind: str, s):
    from palladion.core import Camera, Group, Light, Surface

    made = {"surface": lambda: Surface(positions=np.zeros((3, 3)), indices=np.array([[0, 1, 2]])),
            "camera": lambda: Camera(), "light": lambda: Light(),
            "card": lambda: Group(embedding="planar_in_world"), "curve": lambda: Group(embedding="curve_3d")}[kind]()
    made.key = kind
    s.core.root.add(made)
    return made


@pytest.mark.parametrize("kind,named", [("surface", "a Surface"), ("camera", "a Camera"), ("light", "a Light"),
                                        ("card", "an in-world card"), ("curve", "Curve3D content")])
def test_a_moving_camera_over_3d_or_in_world_content_is_refused_naming_it(kind, named) -> None:
    s, _ = follower_scene(camera="pan")
    _with(kind, s)
    with pytest.raises(NotImplementedError, match=named) as e:
        s.to_wire()
    assert f"'{kind}'" in str(e.value) and "keep the 2D camera still" in str(e.value)
    # the remedy as worded: the camera kept still
    s2, _ = follower_scene(camera="still")
    _with(kind, s2)
    assert V.VIEW_TYPE not in Model(s2.to_wire()).types


# -- strokes under zoom --------------------------------------------------------------------
def test_strokes_take_the_cameras_zoom_and_an_uneven_frame_is_refused() -> None:
    from palladion.ir.schema_fb import ExprOp, PropertyId, ReadChannel

    for camera in ("moved", "pan"):  # one form, constant camera or not: abs of a live read of its own scale x
        s, _ = follower_scene(camera=camera)
        m = Model(s.to_wire())
        view = m.types.index(V.VIEW_TYPE)
        ((kind, out),) = m.base[(view, PropertyId.StrokeScale)]
        e = m.expr[out]
        assert kind == "expr" and e.Op() == ExprOp.Abs, camera
        r = m.reads[m.expr[e.Args(0)].Index()]
        assert (r.Node(), r.Channel(), r.Property(), r.Component(), r.Captured()) == \
            (view, ReadChannel.Property, PropertyId.Scale, 0, False)
        assert not m.clips(view, PropertyId.StrokeScale)
    s, _ = follower_scene(camera="moved")
    V.view_group(s).scale = (2.0, 1.0, 1.0)
    with pytest.raises(NotImplementedError, match="x and y differ") as e:
        s.to_wire()
    assert "zoom the frame evenly" in str(e.value)
    V.view_group(s).scale = (2.0, 2.0, 1.0)  # the remedy as worded
    s.to_wire()
    s, h = follower_scene()
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Pan(s, h["a"], zoom=2.0, run_time=1.0), TL.Wait(1 / FPS))
    s.to_wire()
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Stretch(s, h["a"], run_time=1.0), TL.Wait(1 / FPS))
    with pytest.raises(NotImplementedError, match="x and y differ"):
        s.to_wire()  # equal at every instant here, but two expressions: the form is one object for both
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Pan(s, h["a"], run_time=1.0), TL.Wait(1 / FPS))
    s.to_wire()  # the remedy as worded


@pytest.mark.parametrize("scale,why", [((0.0, 0.0, 1.0), "not positive"), ((-2.0, -2.0, 1.0), "not positive"),
                                       ((2.0, 2.0, 2.0), "z is not 1")])
def test_a_frame_of_no_height_or_mirrored_is_refused(scale, why) -> None:
    s, h = follower_scene(camera="moved")
    V.view_group(s).scale = scale
    with pytest.raises(NotImplementedError, match=why) as e:
        s.to_wire()
    assert "by a positive factor" in str(e.value)
    V.set_frame(s, center=(0.0, 0.0), height=4.0)  # the remedy as worded
    s.to_wire()
    with pytest.raises(ValueError, match="positive height"):
        V.set_frame(s, height=0.0)
    with pytest.raises(ValueError, match="positive height"):
        V.frame_changes(s, height=-1.0)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Flip(s, h["a"], run_time=1.0), TL.Wait(1 / FPS))
    with pytest.raises(NotImplementedError, match="not positive"):
        s.to_wire()


class Flip(Pan):
    """A zoom through 0 to a mirror: the magnification 1 - 2p."""

    def changes(self):
        return [Change(self.g, "scale", lambda p, cur: (k := 1 - 2 * p, k, 1.0))]


class Stretch(Pan):
    def changes(self):
        return [Change(self.g, "scale", lambda p, cur: (cur[0] * (1 + p), cur[1] * (1 + p), 1.0))]


# -- against the engine ---------------------------------------------------------------------
def _evaluate(pld_ir, scene, name: str) -> tuple[dict, list]:
    wire, pkg = pld_ir.tmp / f"{name}.wire", pld_ir.tmp / f"{name}.pldn"
    wire.write_bytes(scene.to_wire())
    built = subprocess.run([pld_ir.exe, "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr
    dump = json.loads(subprocess.run([pld_ir.exe, "dump", str(pkg)], capture_output=True, text=True,
                                     check=True).stdout)
    ids = {n.get("key", n.get("type_name")): str(n["id"]) for n in dump["composition"]["nodes"]}
    for n in dump["composition"]["nodes"]:
        if n.get("type_name") == V.VIEW_TYPE:
            ids[V.VIEW_TYPE] = str(n["id"])
    out = subprocess.run([pld_ir.exe, "evaluate", str(pkg)], capture_output=True, text=True)
    assert out.returncode == 0, out.stderr
    return ids, [json.loads(line)["nodes"] for line in out.stdout.splitlines()]


def _world(frame: dict, i: str) -> np.ndarray:
    return np.array([float.fromhex(v) for v in frame[i]["world"]]).reshape(4, 4).T


def _in_view(ids, frames, key: str) -> list[np.ndarray]:
    """`key`'s world transform in the view group's coordinates, at each frame."""
    view = ids.get(V.VIEW_TYPE)
    return [np.linalg.inv(_world(f, view)) @ _world(f, ids[key]) if view else _world(f, ids[key]) for f in frames]


@pytest.mark.parametrize("camera", ["pan", "moved"])
def test_a_camera_changes_no_place_a_read_of_camera_content_gives(pld_ir, camera) -> None:
    ids0, plain = _evaluate(pld_ir, follower_scene()[0], "plain")
    ids1, framed = _evaluate(pld_ir, follower_scene(camera=camera)[0], camera)
    assert len(plain) == len(framed)
    view = [_world(f, ids1[V.VIEW_TYPE]) for f in framed]
    assert not np.allclose(view[0], view[-1]) if camera == "pan" else np.allclose(view[0], view[-1])
    assert not np.allclose(view[-1], np.identity(4))  # the content does move on screen
    for want, got in zip(_in_view(ids0, plain, "b"), _in_view(ids1, framed, "b"), strict=True):
        np.testing.assert_allclose(got, want, atol=1e-9)


def _widths(pld_ir, name: str, frame: int) -> list[float]:
    out = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / f"{name}.pldn"), "--frame", str(frame)],
                         capture_output=True, text=True, check=True)
    steps = json.loads(out.stdout)["overlay"]["steps"]
    return [struct.unpack(">f", bytes.fromhex(d["stroke"]["width"][4:]))[0] for d in steps[0]["draws"]]


def test_a_stroke_thickens_with_the_zoom_as_manims_does(pld_ir) -> None:
    """The pinned Manim draws a line `w` wide in scene units, so on screen it widens with
    the zoom: `stroke_width=20` measured 0.1995 frame units at the default frame and 0.4000
    with the frame scaled by 0.5 (Manim CE 0.20.1, `MovingCamera`, 540 px high)."""
    _evaluate(pld_ir, follower_scene()[0], "plain")
    ids, frames = _evaluate(pld_ir, follower_scene(camera="pan")[0], "pan")
    w0 = _widths(pld_ir, "plain", 0)
    assert len(set(w0)) == 1
    for k, f in enumerate(frames):
        zoom = np.linalg.norm(_world(f, ids[V.VIEW_TYPE])[:3, 0])
        np.testing.assert_allclose(_widths(pld_ir, "pan", k), [w0[0] * zoom] * len(w0), rtol=1e-6)
    assert np.isclose(np.linalg.norm(_world(frames[-1], ids[V.VIEW_TYPE])[:3, 0]), 2.0)


# -- the frame, as Manim moves it ----------------------------------------------------------
class Frame(Animation):
    """The camera's frame animated as `camera.frame.animate...` does (`frame_changes`)."""

    def __init__(self, scene, carrier, **to):
        super().__init__(carrier, rate_func=linear, **{k: to.pop(k) for k in ("run_time",) if k in to})
        self.scene, self.to = scene, to

    def changes(self):
        return V.frame_changes(self.scene, **self.to)


def test_set_frame_places_the_group_as_the_inverse_of_the_frame() -> None:
    s, _ = follower_scene()
    V.set_frame(s, center=(1.0, 0.5), height=4.0)
    g = V.view_group(s)
    assert g.base("scale") == (2.0, 2.0, 1.0) and g.base("translation") == (-2.0, -1.0, 0.0)
    assert V.frame_of(s) == ((1.0, 0.5), 4.0)
    V.set_frame(s, height=8.0)  # the centre kept
    assert V.frame_of(s) == ((1.0, 0.5), 8.0)


@pytest.mark.parametrize("to,manim", [
    ({"height": 4.0}, (2.0, 1.3333333333333333)),
    ({"height": 4.0, "center": (2.0, 1.0)}, (0.6666666666666666, 0.6666666666666666)),
])
def test_halfway_through_a_zoom_a_point_is_where_manim_shows_it(pld_ir, to, manim) -> None:
    """Manim CE 0.20.1, `MovingCamera`, `frame.animate(rate_func=linear).scale(0.5)` (and
    `.move_to([2, 1, 0])`) interpolated to 0.5: the frame is 6 high (not the 1.5x zoom a
    tween of the magnification gives) about (0, 0) (and (1, 0.5)), and the point (1.5, 1)
    shows at `manim` in frame units (8 high), from its pixel coordinates as from the
    frame's centre and height."""
    s, h = follower_scene()
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, h["a"], run_time=1.0, **to), TL.Wait(1 / FPS))
    ids, frames = _evaluate(pld_ir, s, "zoom")
    mid = frames[1 + FPS // 2]  # the frame at progress 0.5
    shown = _world(mid, ids[V.VIEW_TYPE]) @ np.array([1.5, 1.0, 0.0, 1.0])
    np.testing.assert_allclose(shown[:2], manim, atol=1e-12)
    end = _world(frames[-1], ids[V.VIEW_TYPE])
    np.testing.assert_allclose(end[0, 0], 2.0, atol=1e-12)


# -- the engine's rule: every World or box read of camera content is framed at the group -----
def spatial_reads(m: Model) -> list[tuple[int, int, int]]:
    """(node, channel, frame) of every World or box read in the wire."""
    return [(r.Node(), r.Channel(), r.Frame()) for r in m.reads if r.Channel() != 0]


def test_a_read_framed_at_the_root_and_a_read_of_the_group_are_framed_at_the_group() -> None:
    s, h = follower_scene(camera="moved")
    root, g = s.root, V.view_group(s)
    h["b"].node.z_index = 0.0 * h["a"].node.read_world(12, frame=root) + 0.0 * g.read_world(12)
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    got = spatial_reads(m)
    assert (view, 1, view) in got and all(f == view for _, _, f in got), got


def test_every_read_of_a_scene_of_placements_braces_axes_and_trackers_is_framed_at_the_group(pld_ir) -> None:
    """Reads that other parts of the SDK write (a brace's, an axis label's, `always`, a
    tracker set from a box) all answer in the group, and the package builds."""
    from palladion import ValueTracker
    from palladion.geometry import Brace, Rectangle
    from palladion.plot import Axes

    s = TL.Scene(fps=FPS)
    a = square(at=(1.0, 0.5), key="a")
    ax = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    rect = Rectangle(width=2.0, height=1.0)
    brace = Brace(rect, C.UP)
    b = square(0.5, key="b")
    b.always.next_to(a, C.UP)
    t = ValueTracker(0.0)
    t.set_value(a.live.get_center()[0])
    s.add(ax, rect, brace, a, b)
    c = square(0.25, key="c")
    s.add(c)
    c.always.move_to(rect)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), TL.Parallel(a.animate(run_time=1.0).shift(C.RIGHT),
                                                             rect.animate(run_time=1.0).shift(C.DOWN),
                                                             Pan(s, a, run_time=1.0)), TL.Wait(1 / FPS))
    t.node.key = "t"
    c.node.opacity = 1.0 + 0.0 * t.get_value() + 0.0 * t.node.read_world(12)  # the tracker on the scene, read
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    got = spatial_reads(m)
    assert {m.keys[n] for n, _, _ in got} >= {"a", "t"} and all(f == view for _, _, f in got), got
    assert m.parents[m.node("t")] == view  # the tracker, put on the scene by the compile, is under the group
    _evaluate(pld_ir, s, "rich")


def test_a_camera_that_follows_a_dot_reads_it_in_the_group(pld_ir) -> None:
    """A camera kept centred on a moving dot: the group's translation an expression of the
    dot's centre, read in the group, so it never reads its own result; on screen the dot
    stays at the centre of the frame."""
    s = TL.Scene(fps=FPS)
    dot = square(0.2, at=(1.0, 0.5), key="dot")
    s.add(dot, square(key="other"))
    V.set_frame(s, center=dot.live.get_center()[:2], height=4.0)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), dot.animate(run_time=1.0, rate_func=linear).shift(2 * C.RIGHT),
                               TL.Wait(1 / FPS))
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    got = spatial_reads(m)
    assert got and all(n == m.node("dot") and f == view for n, _, f in got), got
    ids, frames = _evaluate(pld_ir, s, "follow")
    for f in frames:
        centre = _world(f, ids["dot"]) @ np.array([1.1, 0.6, 0.0, 1.0])  # the square's centre, on screen
        np.testing.assert_allclose(centre[:2], (0.0, 0.0), atol=1e-12)


# -- review of the head (208106a2..eff96700) ----------------------------------------------
def _snap_opacities(pld_ir, s, name: str) -> list[float]:
    _evaluate(pld_ir, s, name)
    out = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / f"{name}.pldn"), "--frame", "0"],
                         capture_output=True, text=True, check=True)
    draws = [d for st in json.loads(out.stdout)["overlay"]["steps"] for d in st.get("draws", [])]
    return [struct.unpack(">f", bytes.fromhex(d["opacity"][4:]))[0] for d in draws]


@pytest.mark.parametrize("kind", ["AnimationGroup", "LaggedStart", "Succession"])
def test_a_zoom_inside_any_group_kind_builds(pld_ir, kind) -> None:
    """A group's lowering wraps each component of the zoom in a selection of its end value,
    both branches the same: still one even, positive zoom."""
    import palladion as P

    s = TL.Scene(fps=FPS)
    dot = square(0.2, key="dot")
    s.add(dot)
    group = getattr(P, kind)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), group(Frame(s, dot, run_time=1.0, height=4.0),
                                                       dot.animate(run_time=1.0).shift(C.RIGHT)),
                               TL.Wait(1 / FPS))
    ids, frames = _evaluate(pld_ir, s, "grouped")
    np.testing.assert_allclose(_world(frames[-1], ids[V.VIEW_TYPE])[0, 0], 2.0, atol=1e-12)


def test_a_tracker_only_the_camera_reads_is_put_on_the_scene(pld_ir) -> None:
    import palladion as P

    s = TL.Scene(fps=FPS)
    s.add(square(key="a"))
    t = P.ValueTracker(2.0)
    V.set_frame(s, center=(t.get_value(), 0.0), height=4.0)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), t.animate(run_time=1.0).set_value(3.0), TL.Wait(1 / FPS))
    first = s.to_wire()
    assert s.to_wire() == first and t.node.parent is None  # rolled back
    s.timeline = TL.Wait(0.5)  # read, never animated
    ids, frames = _evaluate(pld_ir, s, "tracked")
    np.testing.assert_allclose(_world(frames[0], ids[V.VIEW_TYPE])[:2, 3], (-4.0, 0.0), atol=1e-12)


def test_a_frame_given_its_height_keeps_a_centre_that_follows(pld_ir) -> None:
    """The centre kept where only the height is given is the one set, an expression of
    the dot's centre: never read as a number."""
    s = TL.Scene(fps=FPS)
    dot = square(0.2, at=(1.0, 0.5), key="dot")
    s.add(dot, square(key="other"))
    V.set_frame(s, center=dot.live.get_center()[:2])
    V.set_frame(s, height=4.0)
    c, h = V.frame_of(s)
    assert h == 4.0 and all(isinstance(x, V.X.Expr) for x in c)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), dot.animate(run_time=1.0, rate_func=linear).shift(2 * C.RIGHT),
                               TL.Wait(1 / FPS))
    ids, frames = _evaluate(pld_ir, s, "follow-height")
    for f in frames:
        centre = _world(f, ids["dot"]) @ np.array([1.1, 0.6, 0.0, 1.0])
        np.testing.assert_allclose(centre[:2], (0.0, 0.0), atol=1e-12)
    np.testing.assert_allclose(_world(frames[0], ids[V.VIEW_TYPE])[0, 0], 2.0, atol=1e-12)


class Zoom(Animation):
    """`camera.frame.animate.set(height=...)` as `V5` plays it: the animation's own
    `rate_func` (Manim's default, `smooth`, when none is given) is the frame's rate."""

    def __init__(self, scene, carrier, run_time=1.0, **to):
        rate = {k: to.pop(k) for k in ("rate_func",) if k in to}
        super().__init__(carrier, run_time=run_time, **rate)
        self.scene, self.to = scene, to

    def changes(self):
        return V.frame_changes(self.scene, rate=self.rate_func, **self.to)


def test_a_rate_that_overshoots_is_refused_and_removing_it_builds(pld_ir) -> None:
    """The frame's height is `(1 - r(p)) h0 + r(p) h1`; with `r` in [0, 1] it lies between
    two positive heights. A rate that leaves [0, 1] could take it through 0 (from 8 to 0.65
    with `ease_out_back` the picture would flip), and the start height `h0` is the frame's
    when the animation starts, which only the build's solve places: refused, and the
    remedy is to remove `rate_func` (Manim's default, `smooth`)."""
    from palladion import rate as R

    for bad in (R.ease_out_back, R.ease_in_back, R.ease_out_elastic, R.running_start, R.wiggle, lambda p: p):
        s, h = follower_scene()
        s.timeline = TL.Sequential(TL.Wait(1 / FPS), Zoom(s, h["a"], height=0.65, rate_func=bad), TL.Wait(1 / FPS))
        with pytest.raises(ValueError, match="overshoot") as e:
            s.to_wire()
        assert "remove `rate_func` (Manim's default, `smooth`)" in str(e.value)
        s.timeline = TL.Sequential(TL.Wait(1 / FPS), Zoom(s, h["a"], height=0.65), TL.Wait(1 / FPS))  # removed
        ids, frames = _evaluate(pld_ir, s, "unrated")
        np.testing.assert_allclose(_world(frames[-1], ids[V.VIEW_TYPE])[0, 0], 8.0 / 0.65, rtol=1e-12)


def test_a_rate_is_admitted_by_identity_not_by_equality() -> None:
    from palladion import rate as R

    class Equal:
        def __eq__(self, other):
            return True

        __hash__ = object.__hash__

        def __call__(self, p):
            return R.linear(p)

    s, _ = follower_scene()
    with pytest.raises(ValueError, match="overshoot"):
        V.frame_changes(s, height=4.0, rate=Equal())
    V.frame_changes(s, height=4.0, rate=R.linear)


def test_the_rates_taken_as_staying_in_the_unit_interval_do() -> None:
    p = np.linspace(0.0, 1.0, 20001)
    for f in V._IN_UNIT:
        v = np.array([float(f(x)) for x in p])
        assert v.min() >= -1e-12 and v.max() <= 1.0 + 1e-12, f.__name__


def test_a_read_of_the_roots_box_answers_the_contents_box_under_a_moved_camera(pld_ir) -> None:
    """The root holds only the group, at the identity, so its box is the group's in the
    group's coordinates: the read is that one, and draws what it drew without a camera."""
    def scene(camera: bool):
        s = TL.Scene(fps=FPS)
        a, dot = square(at=(1.0, 0.5), key="a"), square(0.2, key="dot")
        s.add(a, dot)
        dot.node.opacity = 0.1 * s.root.read_box("points", 3)
        items = [a.animate(run_time=1.0, rate_func=linear).shift(2 * C.RIGHT)]
        if camera:
            V.set_frame(s, center=(0.5, 0.0), height=6.0)
            items.append(Frame(s, a, run_time=1.0, height=4.0))
        s.timeline = TL.Sequential(TL.Wait(1 / FPS), TL.Parallel(*items), TL.Wait(1 / FPS))
        return s

    plain = _snap_opacities(pld_ir, scene(False), "plain")
    assert np.isclose(plain[-1], 0.2, atol=1e-6)
    assert _snap_opacities(pld_ir, scene(True), "framed") == plain


@pytest.mark.parametrize("still", ["untouched", "identity"])
def test_reads_of_a_still_cameras_group_answer_its_identity(pld_ir, still) -> None:
    s = TL.Scene(fps=FPS)
    a, dot = square(at=(1.0, 0.5), key="a"), square(0.2, key="dot")
    s.add(a, dot)
    g = V.view_group(s)
    if still == "identity":
        V.set_frame(s, center=(0.0, 0.0), height=8.0)
    dot.node.opacity = 0.5 * V.stroke_scale_of(g) * g.read_world(0) + 0.0 * g.read_world(12) \
        + 0.1 * g.read_box("points", 3) - 0.1 * s.root.read_box("points", 3)
    s.timeline = TL.Wait(0.5)
    assert V.VIEW_TYPE not in Model(s.to_wire()).types
    assert np.allclose(_snap_opacities(pld_ir, s, "still"), [1.0, 0.5], atol=1e-6)


def test_a_camera_first_made_during_the_compile_is_rolled_back() -> None:
    s, h = follower_scene()
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, h["a"], run_time=1.0, height=4.0), TL.Wait(1 / FPS))
    first = s.to_wire()
    assert s.__dict__.get("_view") is None
    assert s.to_wire() == first


@pytest.mark.parametrize("write", ["rotate", "angle", "opacity"])
def test_the_view_group_takes_only_the_cameras_scale_and_translation(write) -> None:
    from palladion.mobject import Mobject

    s, _ = follower_scene(camera="moved")
    g = V.view_group(s)
    if write == "rotate":
        Mobject(g).rotate(0.4, axis=C.RIGHT, about_point=C.ORIGIN)
    elif write == "angle":
        g.angle = 0.4
    else:
        g.opacity = 0.5
    with pytest.raises(NotImplementedError, match="the 2D camera") as e:
        s.to_wire()
    assert "set_frame" in str(e.value) and "frame_changes" in str(e.value)
    s2, _ = follower_scene()
    V.set_frame(s2, center=(0.5, 0.0), height=4.0)  # the remedy as worded
    assert V.VIEW_TYPE in Model(s2.to_wire()).types


def test_a_moved_camera_over_a_root_on_an_in_world_card_is_refused() -> None:
    from palladion.core import Node

    def scene():
        s = TL.Scene(fps=FPS)
        s.add(square(key="a"))
        s.root.embedding = Node.EMBEDDINGS["planar_in_world"]
        s.timeline = TL.Wait(0.5)
        return s

    s = scene()
    V.set_frame(s, center=(0.5, 0.0), height=4.0)
    with pytest.raises(NotImplementedError, match="the scene's root") as e:
        s.to_wire()
    assert "keep the 2D camera still" in str(e.value)
    scene().to_wire()  # the remedy as worded


# -- the second review (eff96700..1813a35f) ------------------------------------------------
@pytest.mark.parametrize("follow", ["tracker", "dot"])
def test_a_followed_centre_keeps_through_a_zoom_and_after_it(pld_ir, follow) -> None:
    """A camera that follows a value, zoomed with its centre unchanged: the centre stays
    the followed one at the zoom's magnification, during the zoom and after it."""
    import palladion as P

    s = TL.Scene(fps=FPS)
    dot = square(0.2, at=(1.9, -0.1), key="dot")
    s.add(dot)
    if follow == "tracker":
        t = P.ValueTracker(2.0)
        V.set_frame(s, center=(t.get_value(), 0.0))
    else:
        V.set_frame(s, center=dot.live.get_center()[:2])
    V.set_frame(s, height=4.0)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, dot, run_time=1.0, height=2.0), TL.Wait(0.5))
    ids, frames = _evaluate(pld_ir, s, "followed-zoom")
    for k, f in enumerate(frames):
        view = _world(f, ids[V.VIEW_TYPE])
        np.testing.assert_allclose(view @ np.array([2.0, 0.0, 0.0, 1.0]), (0.0, 0.0, 0.0, 1.0), atol=1e-12,
                                   err_msg=f"frame {k}")
    np.testing.assert_allclose(_world(frames[-1], ids[V.VIEW_TYPE])[0, 0], 4.0, atol=1e-12)


@pytest.mark.parametrize("camera", [None, "moved"])
def test_a_read_framed_at_the_view_group_builds_whether_the_camera_moves_or_not(pld_ir, camera) -> None:
    s, h = follower_scene(camera=camera)
    g = V.view_group(s)
    h["b"].node.opacity = 0.5 * h["a"].node.read_world(0, frame=g) + 0.0 * h["a"].node.read_box("points", 3,
                                                                                                    frame=g)
    ids, frames = _evaluate(pld_ir, s, f"framed-{camera}")
    assert frames


def test_a_tracker_only_an_authored_camera_clip_reads_is_put_on_the_scene(pld_ir) -> None:
    import palladion as P

    s, _ = follower_scene()
    t = P.ValueTracker(0.5)
    V.view_group(s).follow("translation", lambda p: (t.get_value(), 0.0, 0.0), during=s.core.beat(1))
    first = s.to_wire()
    assert s.to_wire() == first and t.node.parent is None
    ids, frames = _evaluate(pld_ir, s, "followed-clip")
    assert frames


def test_a_zoom_that_is_not_a_positive_number_is_not_kept() -> None:
    """A scale that is an expression (here of a tracker that goes through 0) is not proven
    positive: refused where `set_frame` would keep it, and at the build."""
    import palladion as P

    s, h = follower_scene()
    t = P.ValueTracker(1.0)
    g = V.view_group(s)
    k = t.get_value()
    g.scale = (k, k, 1.0)
    with pytest.raises(ValueError, match="not a positive number") as e:
        V.set_frame(s, center=(0.0, 0.0))
    assert "height=" in str(e.value)
    s.timeline = TL.Sequential(t.animate(run_time=1.0).set_value(-1.0), Frame(s, h["a"], run_time=1.0, height=4.0))
    with pytest.raises(NotImplementedError, match="not a positive number") as e:
        s.to_wire()
    assert "set_frame" in str(e.value)
    V.set_frame(s, center=(0.0, 0.0), height=8.0)  # the remedy as worded
    s.to_wire()


def test_a_zoom_to_a_tiny_height_ends_on_it_exactly(pld_ir) -> None:
    import palladion as P

    s = TL.Scene(fps=FPS)
    dot = square(0.2, key="dot")
    s.add(dot)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), P.AnimationGroup(Frame(s, dot, run_time=1.0, height=1e-16),
                                                                   dot.animate(run_time=1.0).shift(C.RIGHT)),
                               TL.Wait(0.3))
    ids, frames = _evaluate(pld_ir, s, "tiny")
    for f in frames:
        assert np.all(np.isfinite(_world(f, ids[V.VIEW_TYPE])))
    np.testing.assert_allclose(_world(frames[-1], ids[V.VIEW_TYPE])[0, 0], 8.0 / 1e-16, rtol=1e-12)


@pytest.mark.parametrize("camera", [None, "moved"])
def test_a_box_of_the_root_framed_elsewhere_is_refused_whether_the_camera_moves_or_not(pld_ir, camera) -> None:
    s, h = follower_scene(camera=camera)
    h["b"].node.opacity = 0.1 * s.root.read_box("points", 3, frame=h["a"].node)
    try:
        built = pld_ir.build(s, f"root-box-{camera}")
    except ValueError:
        return
    assert built.returncode != 0


class _Wraps(TL.Wait):
    """A wrapper whose stand-in (asked while the compile indexes the timeline) makes the
    camera's group: a `Pan` of the camera, or a failure after it."""

    def __init__(self, scene, carrier, fails=False):
        super().__init__(1.0)
        self.scene, self.carrier, self.fails = scene, carrier, fails

    def _stands_for(self):
        pan = Pan(self.scene, self.carrier, run_time=1.0)
        if self.fails:
            raise RuntimeError("the stand-in fails")
        return pan


def test_a_camera_made_while_the_timeline_is_indexed_is_rolled_back() -> None:
    s, h = follower_scene()
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), _Wraps(s, h["a"]), TL.Wait(1 / FPS))
    first = s.to_wire()
    assert s.__dict__.get("_view") is None and s.to_wire() == first
    s.timeline = _Wraps(s, h["a"], fails=True)
    with pytest.raises(RuntimeError, match="the stand-in fails"):
        s.to_wire()
    assert s.__dict__.get("_view") is None
