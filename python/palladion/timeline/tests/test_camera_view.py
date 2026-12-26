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
from palladion.core.tests.layout_stage import assert_built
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


def Frame(scene, *, run_time=1.0, rate_func=linear, height=None, factor=None, center=None, by=None):  # noqa: N802
    """An animation of the camera's frame, linear in its time."""
    move = scene.camera.frame.animate(run_time=run_time, rate_func=rate_func)
    for value, what in ((height, move.set_height), (factor, move.scale), (center, move.move_to)):
        if value is not None:
            what(value)
    return move if by is None else move.shift(by)


def Pan(scene, **kw):  # noqa: N802
    """The camera panned to (-0.5, -0.25) and zoomed to height 4 (magnification 2) over the animation, linear."""
    return Frame(scene, center=(-0.5, -0.25), height=4.0, **kw)


def follower_scene(*, camera=None):
    """A square `a` that moves right, and a square `b` that always sits above it.
    `camera`: None, "still" (the frame set where it is), "moved" (the frame set off centre
    and zoomed by 2, held so: the group's translation (0.5, -0.25) and scale 2), or "pan"
    (a `Pan` during the move)."""
    s = TL.Scene(fps=FPS)
    a, b = square(at=(1.0, 0.5), key="a"), square(0.5, key="b")
    s.add(a, b)
    b.always.next_to(a, C.UP)
    items = [a.animate(run_time=1.0, rate_func=linear).shift(2 * C.RIGHT)]
    if camera == "still":
        V.set_frame(s, center=(0.0, 0.0), height=8.0)
    elif camera == "moved":
        V.set_frame(s, center=(-0.25, 0.125), height=4.0)
    elif camera == "pan":
        items.append(Pan(s, run_time=1.0))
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
    monkeypatch.setattr(V, "emit", lambda scene, compiler=None: None)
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


def test_a_read_given_its_frame_stays_as_written_and_a_node_off_the_tree_is_kept_as_camera_content(pld_ir) -> None:
    s, h = follower_scene(camera="moved")
    off = square(key="off")  # in no scene: Manim reads it where it stands and never draws it
    h["b"].node.opacity = 0.5 + 0.0 * off.node.read_world(12)  # read, never drawn
    framed = h["a"].node.read_world(13, frame=h["a"].node)
    h["b"].node.z_index = 0.0 * framed
    # kept, hidden, at the top level (presence's `_keep_read_node`), so under the group with the rest: its
    # read answers in the group, in the scene's coordinates, as Manim's read of it does
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    i, o = m.node("a"), m.node("off")
    reads = {(r.Node(), r.Frame()) for r in m.reads}
    assert (i, i) in reads and (o, view) in reads, reads
    assert_built(pld_ir.build(s))  # the build takes the group as the kept node's frame: an ancestor of it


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
def test_strokes_take_the_cameras_zoom() -> None:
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


class Flip(Animation):
    """A zoom through 0 to a mirror, written on the group by an animation of its own."""

    def __init__(self, scene, carrier, **kw):
        super().__init__(carrier, rate_func=linear, **kw)
        self.g = V.view_group(scene)

    def changes(self):
        return [Change(self.g, "scale", lambda p, cur: (k := 1 - 2 * p, k, 1.0))]


class Stretch(Flip):
    def changes(self):
        return [Change(self.g, "scale", lambda p, cur: (cur[0] * (1 + p), cur[1] * (1 + p), 1.0))]


# The three refusals' words. The author's surface is `V7`'s (`scene.camera.frame`, not on this
# base): a remedy here is applied through `set_frame`, what that surface calls.
STATED = "set the camera through `scene.camera.frame`"
ANIMATED = "animate the camera through `scene.camera.frame.animate`"
READ_FACT = "which only the camera's own reads may do"


@pytest.mark.parametrize("write", ["uneven", "zero", "mirrored", "deep", "stretch clip", "flip clip"])
def test_a_scale_written_on_the_group_but_by_the_cameras_calls_is_refused(write) -> None:
    """Only the camera's calls write its group, so its zoom is one positive number for x
    and y by construction; anything else that writes it is refused, whatever it writes."""
    s, h = follower_scene(camera="moved")
    g = V.view_group(s)
    values = {"uneven": (2.0, 1.0, 1.0), "zero": (0.0, 0.0, 1.0), "mirrored": (-2.0, -2.0, 1.0),
              "deep": (2.0, 2.0, 2.0)}
    if write in values:
        g.scale = values[write]
    else:
        made = Stretch if write == "stretch clip" else Flip
        s.timeline = TL.Sequential(TL.Wait(1 / FPS), made(s, h["a"], run_time=1.0), TL.Wait(1 / FPS))
    with pytest.raises(NotImplementedError, match="the 2D camera's view group") as e:
        s.to_wire()
    assert (STATED if write in values else ANIMATED) in str(e.value)
    s, h = follower_scene()  # the remedy as worded
    V.set_frame(s, center=(-0.25, 0.125), height=4.0)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Pan(s, run_time=1.0), TL.Wait(1 / FPS))
    s.to_wire()


def test_a_frame_of_no_height_is_refused_at_the_call() -> None:
    s, _ = follower_scene()
    with pytest.raises(ValueError, match="positive height"):
        V.set_frame(s, height=0.0)
    with pytest.raises(ValueError, match="positive height"):
        s.camera.frame.animate.set_height(-1.0)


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


# -- the frame, through the views that Manim's passes, at its own pace --------------------------
def paced(p, h0, h1) -> tuple[float, float]:
    """(the height, the share of its way that it has come) where Manim's zoom, linear in its rated progress, has come by
    `p`: by equal ratios in equal shares. The centre has come by the same share, so the view is one of Manim's."""
    h = h0 * (h1 / h0) ** p
    return h, (h - h0) / (h1 - h0) if h1 != h0 else p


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
def test_a_zoom_passes_the_view_that_manims_has_halfway(pld_ir, to, manim) -> None:
    """Manim CE 0.20.1, `MovingCamera`, `frame.animate(rate_func=linear).scale(0.5)` (and
    `.move_to([2, 1, 0])`) interpolated to 0.5: the frame is 6 high about (0, 0) (and (1, 0.5)), and the point (1.5, 1)
    shows at `manim` in frame units (8 high). By equal ratios it is that high after log2(8/6) of its way."""
    s, h = follower_scene()
    p = np.log2(8 / 6)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, run_time=1.0, rate_func=lambda q: 2 * p * q, **to), TL.Wait(1 / FPS))
    ids, frames = _evaluate(pld_ir, s, "zoom")
    shown = _world(frames[1 + FPS // 2], ids[V.VIEW_TYPE]) @ np.array([1.5, 1.0, 0.0, 1.0])
    np.testing.assert_allclose(shown[:2], manim, atol=1e-12)


def test_a_zoom_takes_as_long_for_each_doubling_and_keeps_its_fixed_point(pld_ir) -> None:
    """In and back out by a million times."""
    s, h = follower_scene()
    s.timeline = TL.Sequential(Frame(s, run_time=1.0, height=8e-6, center=(1.5, 1.0)), TL.Wait(1 / FPS),
                               Frame(s, run_time=1.0, height=8.0, center=(0.0, 0.0)), TL.Wait(1 / FPS))
    ids, frames = _evaluate(pld_ir, s, "deep")
    ks = [_world(f, ids[V.VIEW_TYPE])[0, 0] for f in frames]
    np.testing.assert_allclose(ks[:FPS + 1], [10 ** (6 * k / FPS) for k in range(FPS + 1)], rtol=1e-9)
    np.testing.assert_allclose(ks[FPS + 1:2 * FPS + 2], ks[FPS::-1], rtol=1e-9)
    still = np.array([1.5, 1.0]) / (1 - 1e-6)  # the point that both ends show at one place
    for k, f in enumerate(frames):
        shown = _world(f, ids[V.VIEW_TYPE]) @ np.array([*still, 0.0, 1.0])
        np.testing.assert_allclose(shown[:2], still, atol=2e-9, err_msg=f"frame {k}")


# -- the engine's rule: every World or box read of camera content is framed at the group -----
def spatial_reads(m: Model) -> list[tuple[int, int, int]]:
    """(node, channel, frame) of every World or box read in the wire."""
    return [(r.Node(), r.Channel(), r.Frame()) for r in m.reads if r.Channel() != 0]


def test_a_read_framed_at_the_root_is_framed_at_the_group() -> None:
    s, h = follower_scene(camera="moved")
    h["b"].node.z_index = 0.0 * h["a"].node.read_world(12, frame=s.root)
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    got = spatial_reads(m)
    assert (m.node("a"), 1, view) in got and all(f == view for _, _, f in got), got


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
                                                             Pan(s, run_time=1.0)), TL.Wait(1 / FPS))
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
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), group(Frame(s, run_time=1.0, height=4.0),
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


def test_a_zoom_plays_under_any_rate_and_never_turns_over(pld_ir) -> None:
    """The height goes by ratios, so a rate that leaves [0, 1] leaves it above 0."""
    from palladion import rate as R

    for rate in (R.ease_out_back, R.ease_in_back, R.ease_out_elastic, R.running_start, R.wiggle, lambda p: p, R.there_and_back):
        s, h = follower_scene()
        s.timeline = TL.Sequential(Frame(s, height=0.65, rate_func=rate), TL.Wait(1 / FPS))
        ids, frames = _evaluate(pld_ir, s, "rated")
        got = [_world(f, ids[V.VIEW_TYPE])[0, 0] for f in frames]
        np.testing.assert_allclose(got, [(8 / 0.65) ** float(rate(min(k / FPS, 1.0))) for k in range(len(got))], rtol=1e-9)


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
            items.append(Frame(s, run_time=1.0, height=4.0))
        s.timeline = TL.Sequential(TL.Wait(1 / FPS), TL.Parallel(*items), TL.Wait(1 / FPS))
        return s

    plain = _snap_opacities(pld_ir, scene(False), "plain")
    assert np.isclose(plain[-1], 0.2, atol=1e-6)
    assert _snap_opacities(pld_ir, scene(True), "framed") == plain


@pytest.mark.parametrize("still", ["untouched", "identity"])
def test_the_zoom_of_a_still_camera_reads_its_value(pld_ir, still) -> None:
    s = TL.Scene(fps=FPS)
    a, dot = square(at=(1.0, 0.5), key="a"), square(0.2, key="dot")
    s.add(a, dot)
    g = V.view_group(s)
    if still == "identity":
        V.set_frame(s, center=(0.0, 0.0), height=8.0)
    dot.node.opacity = 0.5 * V.stroke_scale_of(g) * V.zoom_of(s) - 0.1 * s.root.read_box("points", 3) \
        + 0.1 * s.root.read_box("points", 3)
    s.timeline = TL.Wait(0.5)
    assert V.VIEW_TYPE not in Model(s.to_wire()).types
    assert np.allclose(_snap_opacities(pld_ir, s, "still"), [1.0, 0.5], atol=1e-6)


def test_the_zoom_is_the_one_read_of_the_group_an_emitter_writes(pld_ir) -> None:
    """`zoom_of(scene)`: the camera's magnification, read live; a value reading it follows
    the zoom (here, opacity 0.25 per unit of zoom, 1 to 2)."""
    s, h = follower_scene()
    h["b"].node.opacity = 0.25 * V.zoom_of(s)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, run_time=1.0, height=4.0), TL.Wait(1 / FPS))
    ops = []
    _evaluate(pld_ir, s, "zoomed")
    for k in (0, 12):
        out = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / "zoomed.pldn"), "--frame", str(k)],
                             capture_output=True, text=True, check=True)
        draws = [d for st in json.loads(out.stdout)["overlay"]["steps"] for d in st.get("draws", [])]
        ops.append(sorted(struct.unpack(">f", bytes.fromhex(d["opacity"][4:]))[0] for d in draws))
    assert np.allclose(ops[0], [0.25, 1.0]) and np.allclose(ops[1], [0.5, 1.0]), ops


@pytest.mark.parametrize("camera", ["still", "moved"])
@pytest.mark.parametrize("read", ["world", "box", "translation", "framed world", "framed box"])
def test_a_read_naming_the_group_is_refused(camera, read) -> None:
    s, h = follower_scene(camera=camera)
    g, a = V.view_group(s), h["a"].node
    value = {"world": lambda: g.read_world(12), "box": lambda: g.read_box("points", 3),
             "translation": lambda: g.read("translation", 0), "framed world": lambda: a.read_world(0, frame=g),
             "framed box": lambda: a.read_box("points", 3, frame=g)}[read]()
    h["b"].node.z_index = 0.0 * value
    with pytest.raises(NotImplementedError, match="reads the 2D camera's view group") as e:
        s.to_wire()
    assert READ_FACT in str(e.value) and "scene.camera.frame" in str(e.value)
    h["b"].node.z_index = 0.0  # the remedy as worded: the camera moved by its calls, the group not read
    s.to_wire()


def test_a_camera_first_made_during_the_compile_is_rolled_back() -> None:
    s, h = follower_scene()
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, run_time=1.0, height=4.0), TL.Wait(1 / FPS))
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
    assert STATED in str(e.value)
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
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, run_time=1.0, height=2.0), TL.Wait(0.5))
    ids, frames = _evaluate(pld_ir, s, "followed-zoom")
    for k, f in enumerate(frames):
        view = _world(f, ids[V.VIEW_TYPE])
        np.testing.assert_allclose(view @ np.array([2.0, 0.0, 0.0, 1.0]), (0.0, 0.0, 0.0, 1.0), atol=1e-12,
                                   err_msg=f"frame {k}")
    np.testing.assert_allclose(_world(frames[-1], ids[V.VIEW_TYPE])[0, 0], 4.0, atol=1e-12)


def test_a_clip_on_the_group_but_the_cameras_is_refused() -> None:
    """`follow` on the group (here reading a tracker): written by something other than the
    camera's calls, refused, whatever it reads."""
    import palladion as P

    s, _ = follower_scene()
    t = P.ValueTracker(0.5)
    V.view_group(s).follow("translation", lambda p: (t.get_value(), 0.0, 0.0), during=s.core.beat(1))
    with pytest.raises(NotImplementedError, match="the 2D camera's view group") as e:
        s.to_wire()
    assert ANIMATED in str(e.value)
    s, _ = follower_scene()  # the remedy as worded
    V.set_frame(s, center=(-t.get_value() / 2, 0.0))
    s.to_wire()


def test_a_zoom_written_on_the_group_is_not_kept() -> None:
    """A scale written on the group by anything but the camera's calls (here an expression
    of a tracker that goes through 0) is refused where `set_frame` would keep it, and at
    the build."""
    import palladion as P

    s, h = follower_scene()
    t = P.ValueTracker(1.0)
    g = V.view_group(s)
    k = t.get_value()
    g.scale = (k, k, 1.0)
    with pytest.raises(NotImplementedError, match="the 2D camera's view group") as e:
        V.set_frame(s, center=(0.0, 0.0))
    assert STATED in str(e.value)
    s.timeline = TL.Sequential(t.animate(run_time=1.0).set_value(-1.0), Frame(s, run_time=1.0, height=4.0))
    with pytest.raises(NotImplementedError, match="the 2D camera's view group"):
        s.to_wire()
    s, h = follower_scene()  # the remedy as worded
    V.set_frame(s, center=(0.0, 0.0), height=8.0)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, run_time=1.0, height=4.0))
    s.to_wire()


def test_a_zoom_to_a_tiny_height_ends_on_it_exactly(pld_ir) -> None:
    import palladion as P

    s = TL.Scene(fps=FPS)
    dot = square(0.2, key="dot")
    s.add(dot)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), P.AnimationGroup(Frame(s, run_time=1.0, height=1e-16),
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
        pan = Pan(self.scene, run_time=1.0)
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


# -- the third review (1813a35f..a27d183d), and C3's cut ------------------------------------
def test_a_translation_written_on_a_following_camera_is_refused() -> None:
    """A followed centre (`set_frame`) then a tween of the group's translation, or a
    translation of the group that reads a tracker written by hand: refused, whatever a
    zoom after it would make of them."""
    import palladion as P

    s, h = follower_scene()
    t = P.ValueTracker(2.0)
    V.set_frame(s, center=(t.get_value(), 0.0))
    g = V.view_group(s)
    g.tween("translation", to=(-3.0, 0.0, 0.0), during=s.core.beat(1))
    with pytest.raises(NotImplementedError, match="the 2D camera's view group") as e:
        s.to_wire()
    assert ANIMATED in str(e.value)
    s, h = follower_scene()
    g = V.view_group(s)
    g.translation = (-t.get_value(), 0.0, 0.0)
    with pytest.raises(NotImplementedError, match="the 2D camera's view group"):
        s.to_wire()
    s, h = follower_scene()  # the remedy as worded
    V.set_frame(s, center=(t.get_value(), 0.0))
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, run_time=1.0, height=4.0))
    s.to_wire()


def test_the_frame_is_read_from_the_group_and_nothing_else() -> None:
    """`frame_of` reads the group's values (a hand-written translation is refused there),
    and a frame set inside the compile is rolled back with it."""
    s, h = follower_scene()
    V.set_frame(s, center=(1.0, 0.0), height=4.0)
    assert V.frame_of(s) == ((1.0, 0.0), 4.0)

    class Sets(Animation):
        def changes(self):
            V.set_frame(s, center=(7.0, 0.0))
            return []

    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Sets(h["a"], run_time=1.0))
    s.to_wire()
    assert V.frame_of(s) == ((1.0, 0.0), 4.0)
    V.view_group(s).translation = (-4.0, 0.0, 0.0)
    with pytest.raises(NotImplementedError, match="the 2D camera's view group") as e:
        V.frame_of(s)
    assert STATED in str(e.value)


@pytest.mark.parametrize("camera", ["still", "moved"])
def test_a_box_of_the_root_framed_below_it_is_refused_whether_the_camera_moves_or_not(pld_ir, camera) -> None:
    import palladion as P

    s, h = follower_scene(camera=camera)
    inner = P.VGroup(P.Square(side_length=0.3))
    s.add(inner)
    h["b"].node.opacity = 0.1 * s.root.read_box("points", 3, frame=inner[0].node)
    built = pld_ir.build(s, f"root-below-{camera}")
    assert built.returncode != 0
    diagnostics = [json.loads(line) for line in built.stderr.splitlines() if line.startswith("{")]
    want = {  # still: the frame of a root read is the root or an ancestor of it; moved: V1's rule (b)
        "still": r"Composition\.reads\[\d+\]: its frame \(Square \(node \d+\)\) is not Scene \(node 0\) or an "
                 r"ancestor of it",
        "moved": r"Composition\.view_group: Composition\.reads\[\d+\]: a PointsBox read of Scene \(node 0\), which "
                 r"holds the view group View \(node \d+\): the box takes in the camera's content, whatever its frame",
    }[camera]
    assert [(d["code"], bool(re.fullmatch(want, d["message"]))) for d in diagnostics] == [("PACKAGE_INVALID", True)], \
        built.stderr


@pytest.mark.parametrize("scale", ["mirrored y", "tracker y"])
def test_a_scale_written_by_hand_is_not_kept_by_set_frame(scale) -> None:
    import palladion as P

    s, _ = follower_scene()
    g = V.view_group(s)
    g.scale = (2.0, -1.0, 1.0) if scale == "mirrored y" else (2.0, P.ValueTracker(1.0).get_value(), 1.0)
    with pytest.raises(NotImplementedError, match="the 2D camera's view group") as e:
        V.set_frame(s, center=(0.5, 0.0))
    assert STATED in str(e.value)
    s, _ = follower_scene()  # the remedy as worded
    V.set_frame(s, center=(0.5, 0.0), height=4.0)
    s.to_wire()


def test_a_clip_on_the_group_reading_a_tracker_that_reads_another_is_refused() -> None:
    import palladion as P

    def scene(remedied: bool):
        s, _ = follower_scene()
        t, u = P.ValueTracker(0.5), P.ValueTracker(0.25)
        t.node.follow("value", lambda p: (u.get_value(), 0.0), during=s.core.beat(1))
        if remedied:  # the remedy as worded; the trackers added, as any value reading a chain of them needs
            s.add(t, u)  # (a tracker reached only through another's clip is not found: not the camera's)
            V.set_frame(s, center=(-t.get_value() / 2, 0.0))
        else:
            V.view_group(s).follow("translation", lambda p: (t.get_value(), 0.0, 0.0), during=s.core.beat(1))
        return s

    with pytest.raises(NotImplementedError, match="the 2D camera's view group") as e:
        scene(False).to_wire()
    assert ANIMATED in str(e.value)
    scene(True).to_wire()


class _Sets(TL.Wait):
    """A wrapper whose stand-in, asked while the compile indexes the timeline, sets the
    frame (moving the camera by its base alone) and keeps the group."""

    def __init__(self, scene, carrier):
        super().__init__(1.0)
        self.scene, self.carrier, self.g = scene, carrier, None

    def _stands_for(self):
        V.set_frame(self.scene, center=(5.0, 0.0))
        self.g = V.view_group(self.scene)
        return self.carrier.animate(run_time=1.0).shift(C.RIGHT)


def test_nothing_the_compile_writes_on_a_group_made_while_indexing_survives() -> None:
    s, h = follower_scene()
    w = _Sets(s, h["a"])
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), w, TL.Wait(1 / FPS))
    s.to_wire()
    g = w.g
    assert s.__dict__.get("_view") is None
    assert g.stored("stroke_scale") is None and not g.clips() and g.parent is None and not g.children


def test_a_height_whose_magnification_is_not_finite_is_refused(pld_ir) -> None:
    s, h = follower_scene()
    for call in (lambda: V.set_frame(s, height=1e-308), lambda: s.camera.frame.animate.set_height(1e-308)):
        with pytest.raises(ValueError, match="give a larger height"):
            call()
    V.set_frame(s, height=1e-3)  # the remedy as worded
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, run_time=1.0, height=1e-4), TL.Wait(1 / FPS))
    ids, frames = _evaluate(pld_ir, s, "small")
    for f in frames:
        assert np.all(np.isfinite(_world(f, ids[V.VIEW_TYPE])))


@pytest.mark.parametrize("method", ["move_to", "shift"])
@pytest.mark.parametrize("zoom", [False, True])
def test_a_pan_of_a_frame_that_follows(pld_ir, method, zoom):
    """The dot goes on while the pan goes: `move_to` leaves it by and by, `shift` stays that far from it."""
    s = TL.Scene(fps=FPS)
    dot = square(0.2, at=(1.9, -.1), key="dot")
    s.add(dot)
    frame = s.camera.frame
    frame.move_to(dot.live.get_center())
    s.play(dot.animate(run_time=1, rate_func=linear).shift(C.RIGHT))
    pan = getattr(frame.animate(run_time=1, rate_func=linear), method)((5., 1., 0.) if method == "move_to" else (2., 1., 0.))
    s.play(pan.set(height=2) if zoom else pan, dot.animate(run_time=1, rate_func=linear).shift(3 * C.RIGHT))
    s.wait(.2)
    ids, frames = _evaluate(pld_ir, s, "pan-after-follow")
    for k, f in enumerate(frames):
        p = min(max(k / FPS - 1, 0), 1)
        h, share = paced(p, 8.0, 2.0 if zoom else 8.0)
        dot = 2 + min(k / FPS, 1) + 3 * p
        at = (dot + 2 * share if method == "shift" else 5 - (1 - share) * (5 - dot), share, 0.0, 1.0)
        np.testing.assert_allclose(_world(f, ids[V.VIEW_TYPE]) @ np.array(at), (0, 0, 0, 1), atol=1e-9, err_msg=f"frame {k}")
        np.testing.assert_allclose(_world(f, ids[V.VIEW_TYPE])[0, 0], 8 / h, rtol=1e-9)


def test_an_explicit_offset_follow_combines_pan_motion_and_zoom(pld_ir):
    from palladion import ValueTracker

    s = TL.Scene(fps=FPS)
    offset = ValueTracker(0.)
    dot = square(0.2, at=(1.9, -.1), key="dot")
    s.add(dot, offset)
    x, y, _ = dot.live.get_center()
    V.set_frame(s, center=(x + offset.value, y), height=4.)
    s.timeline = TL.Sequential(TL.Parallel(
        dot.animate(run_time=1., rate_func=linear).shift(2*C.RIGHT),
        offset.animate(run_time=1., rate_func=linear).set_value(-1.5),
        s.camera.frame.animate(run_time=1., rate_func=linear).set(height=2.)), TL.Wait(.3))
    ids, frames = _evaluate(pld_ir, s, "offset-follow")
    for k, f in enumerate(frames):
        u = min(k / FPS, 1.)
        shown = _world(f, ids[V.VIEW_TYPE]) @ np.array([2. + 2*u, 0., 0., 1.])
        assert shown[0] == pytest.approx(1.5*u * 8. / paced(u, 4., 2.)[0], abs=1e-9)


def _following():
    """A camera at height 4 that follows a dot at (2, 0), and a square to carry its animations."""
    s = TL.Scene(fps=FPS)
    dot = square(0.2, at=(1.9, -0.1), key="dot")
    carrier = square(0.1, at=(-3.0, -2.0), key="carrier")
    s.add(dot, carrier)
    V.set_frame(s, center=dot.live.get_center()[:2], height=4.0)
    return s, dot, carrier


@pytest.mark.parametrize("moves", [False, True], ids=["the point rests", "the point moves"])
def test_a_camera_that_follows_a_point_stays_on_it_as_it_zooms(pld_ir, moves) -> None:
    s, dot, carrier = _following()
    zoom = Frame(s, run_time=1.0, height=2.0)
    s.timeline = TL.Sequential(TL.Parallel(zoom, dot.animate(run_time=1.0, rate_func=linear).shift(2 * C.RIGHT))
                               if moves else zoom, TL.Wait(0.3))
    ids, frames = _evaluate(pld_ir, s, "followed")
    assert len(frames) >= 13
    for k, f in enumerate(frames):
        p = min(k / 10, 1)
        cx, h = 2.0 + 2.0 * p * moves, paced(p, 4.0, 2.0)[0]
        shown = _world(f, ids[V.VIEW_TYPE]) @ np.array([1.5, 1.0, 0.0, 1.0])
        np.testing.assert_allclose(shown[:2], ((1.5 - cx) * 8.0 / h, 1.0 * 8.0 / h), atol=1e-9,
                                   err_msg=f"frame {k}")


# -- building twice -------------------------------------------------------------------------
def _same(a, b) -> bool:
    """Equal as authored: an expression by identity, containers element by element (the
    transaction gives back copies of containers and arrays)."""
    if isinstance(a, V.X.Expr) or isinstance(b, V.X.Expr):
        return a is b
    if isinstance(a, np.ndarray) or isinstance(b, np.ndarray):
        a, b = np.asarray(a), np.asarray(b)
        return a.shape == b.shape and all(_same(x, y) for x, y in zip(a.flat, b.flat, strict=True))
    if isinstance(a, (tuple, list)) and isinstance(b, (tuple, list)):
        return type(a) is type(b) and len(a) == len(b) and all(_same(x, y) for x, y in zip(a, b, strict=True))
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(_same(a[k], b[k]) for k in a)
    return a is b or a == b


def _authored(s) -> list:
    """What `_camera_only` and `_no_reads_of` read: every node's stated properties, its
    public attributes (geometry, layout members) and its clips' fields, the group's too."""
    out = []
    for n in [*V._subtree(s.root), V.view_group(s)]:
        attrs = {k: v for k, v in vars(n).items() if not k.startswith("_") and k not in ("parent", "children")}
        clips = [(c.start, c.end, c.rate, c.expr, c.spring) for c in n.clips()]
        out.append((n, n.parent, list(n.children), n.stated_properties(), attrs, clips))
    return out


def test_a_scene_with_a_moved_camera_and_a_follower_builds_twice_alike(pld_ir) -> None:
    """Set off centre and zoomed, then panned and zoomed, with `b` kept
    above `a` (box reads `_choose_frames` frames at the group) and strokes that follow the
    zoom (`emit`'s `stroke_scale`): the second `to_wire()` gives the first's bytes, is not
    refused, and meets the scene as authored, nothing the first build wrote left on it."""
    from palladion.ir.schema_fb import PropertyId

    s, h = follower_scene(camera="pan")
    V.set_frame(s, center=(-0.25, 0.125), height=6.0)
    before = _authored(s)
    first = s.to_wire()
    m = Model(first)
    view = m.types.index(V.VIEW_TYPE)
    assert (view, PropertyId.StrokeScale) in m.base  # the first build wrote the stroke scale
    a = m.node("a")
    assert any(r.Node() == a and r.Channel() != 0 and r.Frame() == view for r in m.reads)  # and framed reads
    after = _authored(s)
    assert len(after) == len(before)
    for x, y in zip(before, after, strict=True):
        assert x[0] is y[0] and x[1] is y[1] and _same(x[2], y[2]), x[0]
        assert _same(x[3], y[3]) and _same(x[4], y[4]) and _same(x[5], y[5]), x[0]
    g = V.view_group(s)
    assert g.stored("stroke_scale") is None and not g.clips() and g.parent is None and not g.children
    assert s.core.view_group is None
    second = s.to_wire()
    assert second == first
    _evaluate(pld_ir, s, "twice")


# -- relative frame changes (V7's `frame.animate.scale(f)`, `.shift(d)`) ---------------------
# Pinned Manim (CE 0.20.1, `MovingCameraScene`, 10 fps, linear, run_time 1, then a 0.3 s wait),
# the frame first set to centre (1, 0.5) and height 6 (`frame.set(height=6).move_to([1, 0.5, 0])`):
# its centre and height at each frame the camera captured, which ours has where it has come as far (`paced`). "scale and move":
# `frame.animate.scale(0.28).move_to([2, -1, 0])`; "shift": `frame.animate.shift([1.5, -0.5, 0])`;
# "scale and shift": `frame.animate.scale(0.5).shift([1.5, -0.5, 0])`. Manim interpolates the
# frame's points, so the centre and the height are linear in the progress.
MANIM_RELATIVE = {
    "scale and move": ({"factor": 0.28, "center": (2.0, -1.0)},
                       [(1.0 + 0.1 * k, 0.5 - 0.15 * k, 6.0 - 0.432 * k) for k in range(11)]),
    "shift": ({"by": (1.5, -0.5)}, [(1.0 + 0.15 * k, 0.5 - 0.05 * k, 6.0) for k in range(11)]),
    "scale and shift": ({"factor": 0.5, "by": (1.5, -0.5)},
                        [(1.0 + 0.15 * k, 0.5 - 0.05 * k, 6.0 - 0.3 * k) for k in range(11)]),
}


@pytest.mark.parametrize("case", sorted(MANIM_RELATIVE))
def test_a_relative_frame_change_goes_through_what_manim_draws(pld_ir, case) -> None:
    """`scale(f)` ends at f times the height at the start, `shift(d)` at the centre
    at the start plus d: from a frame set off centre and zoomed, as pinned Manim draws."""
    to, manim = MANIM_RELATIVE[case]
    s = TL.Scene(fps=FPS)
    carrier = square(0.1, at=(-3.0, -2.0), key="carrier")
    s.add(square(0.2, at=(1.9, -0.1), key="dot"), carrier)
    V.set_frame(s, center=(1.0, 0.5), height=6.0)
    s.timeline = TL.Sequential(Frame(s, run_time=1.0, **to), TL.Wait(0.3))
    ids, frames = _evaluate(pld_ir, s, "relative")
    assert len(frames) >= len(manim) + 2
    for k, f in enumerate(frames):
        (x0, y0, h0), (x1, y1, h1) = manim[0], manim[-1]
        h, share = paced(min(k / (len(manim) - 1), 1.0), h0, h1)
        cx, cy = x0 + share * (x1 - x0), y0 + share * (y1 - y0)
        shown = _world(f, ids[V.VIEW_TYPE]) @ np.array([1.5, 1.0, 0.0, 1.0])
        np.testing.assert_allclose(shown[:2], ((1.5 - cx) * 8.0 / h, (1.0 - cy) * 8.0 / h), atol=1e-9,
                                   err_msg=f"frame {k}")


@pytest.mark.parametrize("bad", [0.0, -0.5, float("inf"), float("nan"), 1e-320])
def test_a_factor_that_is_not_a_finite_positive_number_is_refused_at_the_call(bad) -> None:
    s, h = follower_scene()
    with pytest.raises(ValueError, match="give a factor that is a finite positive number, such as 0.5"):
        s.camera.frame.animate.scale(bad)
    s.timeline = TL.Sequential(Frame(s, run_time=1.0, factor=0.5))  # the remedy as worded
    s.to_wire()


# -- the refusals keyed by site (V7's names) -------------------------------------------------
def test_each_refusal_names_the_placement_the_animation_or_the_fact() -> None:
    """A value stated on the group names what wrote it and where, with the one instruction
    to set the camera through `scene.camera.frame`; a clip names its animation and where,
    with the one instruction to animate it through `scene.camera.frame.animate`; a read
    states the fact, with no remedy. (The author's surface is `V7`'s; the remedies are
    applied here through `set_frame`, what it calls.)"""
    import inspect
    import re as _re

    from palladion.mobject import Mobject

    here = __file__
    s, h = follower_scene(camera="moved")
    V.view_group(s).scale = (2.0, 1.0, 1.0); line = inspect.currentframe().f_lineno  # noqa: E702
    with pytest.raises(NotImplementedError) as e:
        s.to_wire()
    assert str(e.value) == (f"the 2D camera's view group has its scale written by an assignment at {here}:{line}: "
                            f"{STATED}")
    s, h = follower_scene(camera="moved")
    Mobject(V.view_group(s)).rotate(0.4, axis=C.RIGHT, about_point=C.ORIGIN); line = inspect.currentframe().f_lineno  # noqa: E702,E501
    with pytest.raises(NotImplementedError) as e:
        s.to_wire()
    assert _re.fullmatch(rf"the 2D camera's view group has its rotation written by \w+\.rotate at "
                         rf"{_re.escape(here)}:{line}: {_re.escape(STATED)}", str(e.value)), str(e.value)
    s, h = follower_scene()
    V.set_frame(s, center=(0.5, 0.0), height=4.0)  # the remedy as worded
    s.to_wire()
    s, h = follower_scene()
    stretch = Stretch(s, h["a"], run_time=1.0)  # its site: the first line outside the package (here its class's)
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), stretch, TL.Wait(1 / FPS))
    with pytest.raises(NotImplementedError) as e:
        s.to_wire()
    assert str(e.value) == (f"the 2D camera's view group has a progress clip of its scale written by Stretch at "
                            f"{stretch.site[0]}:{stretch.site[1]}: {ANIMATED}")
    s.timeline = TL.Sequential(TL.Wait(1 / FPS), Frame(s, run_time=1.0, factor=0.5))  # as worded
    s.to_wire()
    s, h = follower_scene(camera="moved")
    h["b"].node.z_index = 0.0 * V.view_group(s).read_world(12)
    with pytest.raises(NotImplementedError) as e:
        s.to_wire()
    assert str(e.value) == ("VMobject 'b' reads the 2D camera's view group (its world), which only the camera's own "
                            "reads may do: the camera's reads are `scene.camera.frame`'s sizes and centre")


# -- save_state / Restore on the camera frame -------------------------------------------------
def test_the_camera_frames_save_state_text_and_its_instruction_built(pld_ir) -> None:
    """`SAVE_STATE_FRAME`, the text `V7`'s `CameraFrame` raises for `save_state` and
    `Restore`, applied as worded: the centre and height kept (here `frame_of`, what
    `frame.get_center()` and `frame.height` read), the frame zoomed away, then played back to
    them: it builds and ends on the kept centre and height."""
    from palladion.compat.table import SAVE_STATE_FRAME

    assert SAVE_STATE_FRAME == (
        "`save_state` and `Restore` on the camera frame raise MANIM_IDIOM. Keep the centre and height to come back "
        "to (`c, h = frame.get_center(), frame.height`) and play `frame.animate.move_to(c).set(height=h)`, or keep "
        "`saved = frame.copy()` and play `Transform(frame, saved)`: both come back to the frame as the plays so far "
        "left it.")
    s = TL.Scene(fps=FPS)
    carrier = square(0.1, at=(-3.0, -2.0), key="carrier")
    s.add(square(0.2, at=(1.9, -0.1), key="dot"), carrier)
    V.set_frame(s, center=(1.0, 0.5), height=6.0)
    c, h = V.frame_of(s)
    s.timeline = TL.Sequential(Frame(s, run_time=1.0, center=(3.0, -1.0), height=2.0),
                               Frame(s, run_time=1.0, center=c, height=h))
    ids, frames = _evaluate(pld_ir, s, "restore")
    away = _world(frames[FPS], ids[V.VIEW_TYPE])
    np.testing.assert_allclose(away[0, 0], 4.0, atol=1e-12)
    end = _world(frames[-1], ids[V.VIEW_TYPE])
    k = 8.0 / 6.0
    np.testing.assert_allclose((end[0, 0], end[1, 1], end[0, 3], end[1, 3]), (k, k, -k * 1.0, -k * 0.5), atol=1e-12)


# -- whether a camera call wrote the group (`camera_written`, V7's plane under V3's leave) --------
def test_a_frame_set_once_to_its_default_is_a_camera_call() -> None:
    s = TL.Scene(fps=FPS)
    assert not V.camera_written(s)
    V.set_frame(s, center=(0.0, 0.0), height=V.frame_height(s))
    assert V.camera_written(s)


def test_a_frame_change_is_a_camera_call_once_it_is_played() -> None:
    s = TL.Scene(fps=FPS)
    Frame(s, height=4.0)  # never played: its changes wrote nothing
    assert not V.camera_written(s)
    s, _ = follower_scene(camera="pan")
    assert not V.camera_written(s)
    s.to_wire()
    assert V.camera_written(s)


def test_a_read_of_the_frame_alone_is_no_camera_call() -> None:
    s = TL.Scene(fps=FPS)
    V.zoom_of(s)  # makes the group
    V.frame_of(s)
    assert s.__dict__.get("_view") is not None
    assert not V.camera_written(s)


# -- a size that follows a value ---------------------------------------------------------------
def _shown(pld_ir, s, name) -> list[tuple[float, float, float]]:
    """The frame's centre and height at each frame."""
    ids, frames = _evaluate(pld_ir, s, name)
    out = []
    for f in frames:
        w = _world(f, ids[V.VIEW_TYPE])
        out.append((-w[0, 3] / w[0, 0], -w[1, 3] / w[0, 0], 8 / w[0, 0]))
    return out


def test_a_frame_goes_to_a_value_and_goes_on_with_it_and_leaves_it(pld_ir) -> None:
    import palladion as P

    s, h, x = TL.Scene(fps=FPS), P.ValueTracker(4.0), P.ValueTracker(1.0)
    s.add(square(0.2, key="dot"))
    frame, W = s.camera.frame, 128 / 9
    s.play(frame.animate(run_time=1, rate_func=linear).set(height=h.get_value()).move_to((x.get_value(), 0, 0)))
    s.play(h.animate(run_time=1, rate_func=linear).set_value(2.0), x.animate(run_time=1, rate_func=linear).set_value(3.0))
    assert isinstance(frame.height, V.X.Expr)
    s.play(frame.animate(run_time=1, rate_func=linear).scale(4), h.animate(run_time=1, rate_func=linear).set_value(7.0))
    s.play(frame.animate(run_time=1, rate_func=linear).set(width=W))
    assert frame.width == pytest.approx(W) and type(frame.width) is float
    s.wait(.2)
    for k, got in enumerate(_shown(pld_ir, s, "to-a-value")):
        a, b, c, d = (min(max(k / FPS - i, 0), 1) for i in range(4))
        first, share = paced(a, 8, 4)
        want = first if k <= FPS else 4 - 2 * b if k <= 2 * FPS else (2 + 5 * c) * 4 ** c if k <= 3 * FPS else 28 * (8 / 28) ** d
        np.testing.assert_allclose(got, (share if k <= FPS else 1 + 2 * b, 0, want), atol=1e-9, err_msg=f"frame {k}")


def test_a_size_follows_a_value_from_a_line_on_and_through_a_million_times(pld_ir) -> None:
    import palladion as P

    s, v = TL.Scene(fps=FPS), P.ValueTracker(0.0)
    s.add(square(0.2, key="dot"))
    s.wait(.5)
    s.camera.frame.set(height=8 * V.X.exp(-v.get_value() * np.log(1e6)))
    s.camera.frame.move_to((.1, .1, 0))
    s.play(v.animate(run_time=1, rate_func=linear).set_value(1.0))
    s.wait(.2)
    for k, got in enumerate(_shown(pld_ir, s, "from-a-line")):
        np.testing.assert_allclose(got, (0, 0, 8) if k < 5 else (.1, .1, 8 * 1e-6 ** min((k - 5) / FPS, 1)), rtol=1e-9, err_msg=f"frame {k}")


def test_a_zoom_beside_a_pan_leaves_each_its_own(pld_ir) -> None:
    s = TL.Scene(fps=FPS)
    s.add(square(0.2, key="dot"))
    frame = s.camera.frame
    s.play(frame.animate(run_time=1, rate_func=linear).move_to((2, 0, 0)), frame.animate(run_time=2, rate_func=linear).set(height=2))
    s.wait(.2)
    for k, got in enumerate(_shown(pld_ir, s, "beside")):
        np.testing.assert_allclose(got, (2 * min(k / FPS, 1), 0, paced(min(k / FPS / 2, 1), 8, 2)[0]), atol=1e-9, err_msg=f"frame {k}")


def test_a_frame_of_no_size_is_refused_by_the_engine_with_the_moment(pld_ir, tmp_path) -> None:
    import palladion as P

    s, v = TL.Scene(fps=FPS), P.ValueTracker(1.0)
    s.add(square(0.2, key="dot"))
    s.camera.frame.set(height=8 * v.get_value())
    s.play(v.animate(run_time=1, rate_func=linear).set_value(-1.0))
    wire, package = tmp_path / "s.wire", tmp_path / "s.pldn"
    wire.write_bytes(s.to_wire())
    subprocess.run([pld_ir.exe, "build", str(wire), "-o", str(package)], check=True, capture_output=True)
    for frame, said in ((4, None), (5, "frame 5, at 0.500 s: the camera's frame is 0 wide and 0 high"),
                        (8, "frame 8, at 0.800 s: the camera's frame is -8.53333 wide and -4.8 high")):
        r = subprocess.run([pld_ir.exe, "snapshot", str(package), "--frame", str(frame)], capture_output=True, text=True)
        assert (r.returncode == 0) == (said is None) and (said is None or "FRAME_SIZE_INVALID" in r.stderr and said in r.stderr), r.stderr
