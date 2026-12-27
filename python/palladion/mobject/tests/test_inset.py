"""`P.View` (C7): what a camera sees of the scene, as an object in it."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir import schema_fb as fb
from palladion.ir.container import read
from palladion.ir.diagnostics import DiagnosticError


def composition(scene):
    return fb.ScenePackage.GetRootAs(read(scene.to_wire()).ir).Composition()


def views(comp):
    """The Footages of the package that show a view, as (node, View)."""
    out = []
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        if n.KindType() == fb.NodeKind.Footage:
            f = fb.Footage()
            f.Init(n.Kind().Bytes, n.Kind().Pos)
            if f.View() is not None:
                out.append((n, f.View()))
    return out


def test_a_window_is_a_frame_beside_the_picture(pld_ir):
    s = P.Scene(fps=60)
    leaf = P.Circle(1).shift(3 * P.RIGHT)
    window = P.Rectangle(width=2, height=1).move_to((3, 1, 0))
    inset = P.View(window, width=5).to_corner(P.UL)
    assert np.allclose([inset.width, inset.height], [5, 2.5])
    s.add(leaf, window, inset)
    inset.node.fill_paint.node.footage.key = "inset"
    s.play(window.animate(rate_func=P.linear).shift(2 * P.LEFT))
    comp = composition(s)
    (_, v), = views(comp)
    frame = comp.Nodes(v.Frame())
    assert frame.Parent() == comp.Nodes(comp.ViewGroup()).Parent() and v.Camera() == 0xFFFFFFFF
    assert v.Sees().ButLength() == 1 and v.Sees().OnlyLength() == 0  # the window itself
    assert np.allclose([v.Size().X(), v.Size().Y()], [16, 8])
    assert comp.Camera() == 0xFFFFFFFF
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert film  # the engine takes it


def test_what_was_never_added_marks_a_place(pld_ir):
    s = P.Scene(fps=60)
    s.add(P.Circle(1), P.View(P.Square(2), height=3).to_corner(P.UR))
    s.wait(1)
    comp = composition(s)
    (_, v), = views(comp)
    assert comp.Nodes(v.Frame()).Parent() == 0
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_it_has_the_shape_of_its_window():
    round_one = P.View(P.Circle(.5).shift(P.LEFT), width=3)
    at = np.linalg.norm(round_one.points[:, :2], axis=1)
    assert np.isclose(round_one.height, 3) and np.isclose(at[0], 1.5) and at.min() > 1.4
    for about, given in ((P.Dot((1, 0, 0), radius=.5), {}), (P.VGroup(P.Circle(), P.Square()), {})):  # a thing, and not a window
        square = P.View(about, width=3, **given)
        assert len(square.points) == 16 and square.seeing.exclude == ()
    window = P.Square()
    assert P.View(window).seeing.exclude == (window,) and P.View(window, exclude=[]).seeing.exclude == ()


def test_what_it_leaves_out_and_what_takes_its_place(pld_ir):
    s = P.Scene(fps=60)
    roof, wall, other = P.Triangle(), P.Square(), P.Circle()
    s.add(roof, wall, P.View(exclude=roof, width=3).to_corner(P.UL), P.View(only=[wall], width=3).to_corner(P.UR))
    s.play(P.ReplacementTransform(roof, other))
    s.wait(1)
    comp = composition(s)
    (_, a), (_, b) = views(comp)
    assert a.Sees().ButLength() >= 2 and a.Sees().OnlyLength() == 0  # the circle that the roof turns into too
    assert b.Sees().OnlyLength() == 1 and b.Sees().ButLength() == 0
    assert a.Size() is None and a.Frame() == 0xFFFFFFFF
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_another_camera_in_3d(pld_ir):
    s = P.Scene(fps=60)
    ball = P.Sphere()
    camera = P.Camera(look_at=ball, distance=6)
    inset = P.View(camera, width=3, height=3).to_corner(P.UR)
    s.add(ball, inset, P.Dot(inset.project(ball)))
    s.play(camera.animate.orbit(60 * P.DEGREES))
    comp = composition(s)
    (_, v), = views(comp)
    kinds = [comp.Nodes(i).KindType() for i in range(comp.NodesLength())]
    assert kinds.count(fb.NodeKind.Camera) == 2 and kinds[comp.Camera()] == fb.NodeKind.Camera and v.Camera() != comp.Camera()
    assert np.allclose([v.Size().X(), v.Size().Y()], [8, 8])
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_its_moment_is_the_scenes_or_its_own(pld_ir):
    def seconds(at, then=None, **how):
        s = P.Scene(fps=60)
        s.wait(1)
        inset = P.View(width=3, **how).to_corner(P.UR)
        s.add(P.Dot(), inset)
        s.wait(1)
        if then is not None:
            s.play(inset.animate(run_time=0).set(**then))
        s.wait(2)
        inset.node.fill_paint.node.footage.key = "shown"
        film = Evaluated(pld_ir.exe, s, pld_ir.tmp)
        return [film.prop("shown", "sample_time", round(t * 60))[0] for t in at]

    s = P.Scene(fps=60)
    s.add(P.Dot(), P.View(width=3))
    s.wait(1)
    (n, _), = views(composition(s))
    assert all(n.Properties(i).Id() != fb.PropertyId.SampleTime for i in range(n.PropertiesLength()))  # the scene's own moment
    assert np.allclose(seconds([1.5, 2, 3], then={"speed": 0}), [1.5, 2, 2])
    assert np.allclose(seconds([1, 3], time=2, speed=0), [2, 2])
    assert np.allclose(seconds([1, 2], speed=.5), [0, .5])
    assert np.allclose(seconds([1, 1.5, 2.25], trim=(1, 2), loop=True), [1, 1.5, 1.25])
    assert np.allclose(seconds([1, 3], time=P.expr.time() - .5), [.5, 2.5])


def test_where_a_thing_is_seen_in_it(pld_ir):
    s = P.Scene(fps=60)
    leaf = P.Dot((3, 1, 0))
    inset = P.View(P.Rectangle(width=4, height=2).move_to((3, 0, 0)), width=6).move_to((-3, 0, 0))
    by_object, by_point = P.Dot(inset.project(leaf)), P.Dot(inset.project((4, 0, 0)))
    whole = P.View(width=4).move_to((0, -3, 0))
    small = P.Dot(whole.project(leaf))
    s.add(leaf, inset, whole, by_object, by_point, small)
    for name, m in {"a": by_object, "b": by_point, "c": small}.items():
        m.node.key = name
    s.play(P.Rotate(inset, P.PI / 2, rate_func=P.linear), leaf.animate(rate_func=P.linear).shift(P.RIGHT))
    s.wait(1)
    film = Evaluated(pld_ir.exe, s, pld_ir.tmp)

    def at(key, t):
        points = film.points(key, round(t * 60))
        return (points.min(0) + points.max(0))[:2] / 2

    assert np.allclose(at("a", 0), (-3, 1.5), atol=1e-4) and np.allclose(at("b", 0), (-1.5, 0), atol=1e-4)
    assert np.allclose(at("a", 1.5), (-4.5, 1.5), atol=1e-4) and np.allclose(at("b", 1.5), (-3, 1.5), atol=1e-4)
    k = 4 / float(s.core.frame_size[0])
    assert np.allclose(at("c", 1.5), (4 * k, -3 + k), atol=1e-4)


def test_what_cannot_be_is_refused():
    ball = P.Sphere()
    with pytest.raises(ValueError, match="scene has no end yet"):
        P.View(loop=True)
    with pytest.raises(ValueError, match="keeps its proportions"):
        P.View(width=3, height=3)
    with pytest.raises(ValueError, match="bloom.*finished picture is the scene's"):
        P.View(P.Camera(bloom=1))
    with pytest.raises(TypeError, match="P.View takes a P.Camera, a P.Stage, an object"):
        P.View(3)
    s = P.Scene()
    s.add(ball, P.View(P.Square(), width=3))
    s.wait(1)
    with pytest.raises(DiagnosticError, match="a camera of its own"):
        s.to_wire()


def test_what_lights_the_things_that_only_names(pld_ir):
    from palladion.core import Light

    lights = lambda comp, v: [i for i in (v.Sees().Only(k) for k in range(v.Sees().OnlyLength())) if comp.Nodes(i).KindType() == fb.NodeKind.Light]  # noqa: E731
    lamp = lambda x: P.Mobject(Light(kind="directional", key=x))  # noqa: E731
    for own in (False, True):  # the lamps of a scene that states none, and its own
        s = P.Scene(fps=60)
        ball, box, sun, moon = P.Sphere(), P.Box(1, 1, 1), lamp("sun"), lamp("moon")
        s.add(ball, box, *((sun, moon) if own else ()), P.View(only=ball, width=3), P.View(only=[ball, sun] if own else ball, width=3))
        s.wait(1)
        comp = composition(s)
        (_, a), (_, b) = views(comp)
        there = [i for i in range(comp.NodesLength()) if comp.Nodes(i).KindType() == fb.NodeKind.Light]
        assert lights(comp, a) == there and len(there) == (2 if own else len(there)) and there
        assert len(lights(comp, b)) == (1 if own else len(there))
        Evaluated(pld_ir.exe, s, pld_ir.tmp)


def keyed(**things):
    for key, m in things.items():
        for i, part in enumerate(m.submobjects or [m]):
            part.node.key = f"{key}{i}"
    return things.values()


def names(comp, listed, at) -> set:
    """Of the keyed nodes of the test those that a view names."""
    keys = {(comp.Nodes(at(i)).Key() or b"").decode() for i in range(listed())}
    return {k for k in keys if k[:-1] in ("old", "new", "other")}


def sees(play, old, new, name=None):
    """What two views see, one of `name(old)` alone and one of all but it, once `play(old, new)` was played."""
    s = P.Scene(fps=60)
    keyed(old=old, new=new)
    what = old if name is None else name(old)
    s.add(old, P.View(only=what, width=3).to_corner(P.UL), P.View(exclude=what, width=3).to_corner(P.UR))
    s.play(play(old, new))
    s.wait(1)
    comp = composition(s)
    (_, a), (_, b) = views(comp)
    only, but = names(comp, a.Sees().OnlyLength, a.Sees().Only), names(comp, b.Sees().ButLength, b.Sees().But)
    assert only == but
    return only


def test_what_a_transform_puts_in_its_place(pld_ir):
    pair = lambda: (P.VGroup(P.Square(), P.Circle().shift(2 * P.RIGHT)), P.VGroup(P.Circle().shift(P.UP), P.Triangle()))  # noqa: E731
    both, all_new = {"old0", "old1", "new0", "new1"}, {"new0", "new1"}
    for play in (P.ReplacementTransform, P.TransformMatchingShapes, P.FadeTransform):
        assert sees(play, *pair()) >= all_new, play
    assert sees(P.TransformFromCopy, *pair()) == both - all_new  # the old ones stay, and the others are others
    # Of a group of which a part is named, what that part turns into.
    first = lambda g: g[0]  # noqa: E731
    assert sees(P.ReplacementTransform, *pair(), first) == {"old0", "new0"}
    assert sees(P.TransformMatchingShapes, *pair(), lambda g: g[1]) == {"old1", "new0"}  # the circle
    assert sees(P.FadeTransform, *pair(), first) == {"old0"}
    assert sees(P.TransformFromCopy, *pair(), first) == {"old0"}


def test_a_caption_fixed_to_the_frame_beside_layers(pld_ir):
    s = P.Scene(fps=60)
    far, window = P.Circle(), P.Rectangle(width=2, height=1)
    far.at_distance(40)
    s.add(far, window, P.View(window, width=3).to_corner(P.UR), P.Dot((0, -3, 0)).fix_in_frame())
    s.wait(1)
    comp = composition(s)
    (_, v), = views(comp)
    assert comp.Nodes(v.Frame()).Parent() == comp.Nodes(comp.ViewGroup()).Parent()
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_a_caption_fixed_to_the_frame_beside_solids(pld_ir):
    """No group tells what the camera moves there: it is left out by name, and shown where it is named."""
    s = P.Scene(fps=60)
    word = P.Dot((0, -3, 0), key="word").fix_in_frame()
    s.add(P.Sphere(), word, P.View(width=3).to_corner(P.UR), P.View(only=word, width=3).to_corner(P.UL))
    s.wait(1)
    comp = composition(s)
    at = next(i for i in range(comp.NodesLength()) if (comp.Nodes(i).Key() or b"").endswith(b"word"))
    whole, named = (v.Sees() for _, v in views(comp))
    assert comp.ViewGroup() == 0xFFFFFFFF
    assert [whole.But(k) for k in range(whole.ButLength())] == [at] and whole.OnlyLength() == 0
    assert named.ButLength() == 0 and at in [named.Only(k) for k in range(named.OnlyLength())]
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_a_window_that_follows_something(pld_ir):
    for by_value in (True, False):
        for there in (True, False):  # on the scene, and only a mark of a place
            x, dot, w = P.ValueTracker(1.0), P.Dot((1, 0, 0)), P.Circle(.7)
            w.move_to((x.get_value(), 0, 0)) if by_value else w.always.move_to(dot)
            lens = P.View(w, width=2)
            assert lens.seeing.exclude == (w,) and len(lens.points) == len(P.Circle().points)
            assert np.allclose(np.ptp(lens.points, 0), (2, 2, 0))
            s = P.Scene(fps=60)
            s.add(dot, lens, *([w] if there else []))
            s.play(dot.animate(rate_func=P.linear).shift(P.RIGHT), x.animate(rate_func=P.linear).set_value(2))
            comp = composition(s)
            (_, v), = views(comp)
            frame = comp.Nodes(v.Frame())
            # What the frame reads is on the scene, whether anything else reads it or not.
            assert any(frame.Properties(i).Id() == fb.PropertyId.Translation and frame.Properties(i).ValueType() == fb.Value.ExprRef
                       for i in range(frame.PropertiesLength()))
            Evaluated(pld_ir.exe, s, pld_ir.tmp)
    s = P.Scene(fps=60)
    s.add(P.Square(), P.View(P.Circle(.7).move_to((P.ValueTracker(1.0).get_value(), 0, 0)), width=2))  # a value that nothing else reads
    s.wait(1)
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_a_solid_seen_through_a_camera(pld_ir):
    def seen(view, after=lambda s, v: None, camera=None):
        s = P.Scene(fps=60) if camera is None else P.Scene(fps=60, camera=camera)
        ball, inset = P.Sphere(radius=.3).move_to((1, .5, .4)), view(s).move_to((2, 1, 0))
        mark = P.Dot(inset.project(ball))
        mark.node.key = "mark"
        s.add(ball, inset, mark)
        after(s, inset)
        s.wait(1)
        points = Evaluated(pld_ir.exe, s, pld_ir.tmp).points("mark", 30)
        return (points.min(0) + points.max(0))[:2] / 2 - (2, 1)

    how = {"look_at": (0, 0, 0), "distance": 8, "elevation": .5, "azimuth": .3}
    own = lambda **more: lambda s: P.View(P.Camera(**how, **more), width=4, height=4)  # noqa: E731
    plain = seen(own())
    assert np.linalg.norm(plain) > .1
    turned = seen(own(), lambda s, v: v.seeing.camera.set(roll=P.PI / 2))  # said on a later line
    assert np.allclose(turned, seen(own(roll=P.PI / 2)), atol=1e-5) and np.isclose(np.linalg.norm(turned), np.linalg.norm(plain), atol=1e-5)
    assert not np.allclose(turned, plain, atol=.05)
    # Through the scene's own, whatever is said of it later: the same share of the view as of the frame.
    for view in (lambda s: P.View(width=128 / 9 / 2), lambda s: P.View(height=4, exclude=[]), lambda s: P.View(s.camera, height=4)):
        assert np.allclose(seen(view, camera=P.Camera(**how)), plain, atol=1e-5)
        assert np.allclose(seen(view, lambda s, v: s.camera.set(roll=P.PI / 2), P.Camera(**how)), turned, atol=1e-5)
    with pytest.raises(DiagnosticError, match="lens_shift acts on what stands in the world"):  # of solids nothing draws it yet
        seen(own(lens_shift=(0, 1)))


def test_a_views_camera_moves_as_a_scenes(pld_ir):
    """Moves at once, one after the other over the same value, and a way it goes before the first frame."""
    def seen(own, after, at):
        s = P.Scene(fps=60, **({"camera": P.Camera(distance=8)} if own else {}))
        camera = s.camera if own else P.Camera(distance=8)
        ball = P.Sphere(radius=.3).move_to((1, .5, .4))
        inset = P.View(camera, height=8) if not own else s.camera
        mark = P.Dot(inset.project(ball))
        mark.node.key = "mark"
        s.add(ball, mark, *([] if own else [inset]))
        after(s, camera)
        points = Evaluated(pld_ir.exe, s, pld_ir.tmp).points("mark", at)
        return (points.min(0) + points.max(0))[:2] / 2

    def at_once(s, camera):
        s.play(camera.animate(run_time=1).orbit(40 * P.DEGREES), camera.animate(run_time=.5).orbit(-10 * P.DEGREES, 5 * P.DEGREES), camera.animate(run_time=1).set(distance=5))
    for after in (at_once, lambda s, camera: (camera.orbit(20 * P.DEGREES), camera.travel(1), at_once(s, camera))):
        for at in (0, 20, 50):
            assert np.allclose(seen(False, after, at), seen(True, after, at), atol=1e-4), at
    late = P.Scene()
    camera = P.Camera()
    late.add(P.Sphere(), P.View(camera, height=3))
    camera.set(bloom=1)
    with pytest.raises(ValueError, match="bloom of a view's camera"):
        late.to_wire()


def test_a_place_seen_by_a_shifted_lens(pld_ir):
    def seen(later: bool, **more):
        s = P.Scene(fps=60)
        inset = P.View(P.Camera(**{} if later else more), width=4, height=4).move_to((2, 1, 0))
        mark = P.Dot(inset.project((1, .5, 0)))
        mark.node.key = "mark"
        s.add(P.Circle().at_distance(40), inset, mark)
        if later:
            inset.seeing.camera.set(**more)
        s.wait(1)
        points = Evaluated(pld_ir.exe, s, pld_ir.tmp).points("mark", 30)
        return (points.min(0) + points.max(0))[:2] / 2

    for later in (False, True):  # it shows what is higher
        assert np.allclose(seen(later, lens_shift=(0, 1)) - seen(later), (0, -.5), atol=1e-5)


def test_a_view_has_an_end_only_where_its_seconds_have():
    for view in (P.View(width=3), P.View(width=3, trim=(2, None))):
        with pytest.raises(ValueError, match=r"no end: say which seconds it shows, trim="):
            view.end
    assert P.View(width=3, trim=(2, 4)).end - 1 is not None


# -- as a colour ---------------------------------------------------------------------------------------------------------
def test_a_view_is_the_colour_or_the_light_of_a_thing(pld_ir):
    s = P.Scene(fps=60)
    ball = P.Sphere(radius=.5).shift(2 * P.LEFT)
    s.add(ball)
    screen = P.Box(3.2, .1, 1.8, color=P.BLACK, emission=P.ViewPaint(P.Camera(look_at=ball, distance=4), ratio=16 / 9))
    poster = P.Circle(1, fill_color=P.ViewPaint(only=ball), fill_opacity=1).to_corner(P.UR)
    s.add(screen, poster)
    s.wait(1)
    comp = composition(s)
    found = views(comp)
    assert len(found) == 2
    through, = (v for _, v in found if v.Camera() != 0xFFFFFFFF)
    assert np.isclose(through.Size().X() / through.Size().Y(), 16 / 9)
    assert sum(v.Sees() is not None and v.Sees().OnlyLength() > 0 for _, v in found) == 1
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_a_view_of_a_stage_brings_the_stage(pld_ir):
    s = P.Scene(fps=60)
    cell = P.Stage(P.Sphere(radius=1))
    s.add(P.Box(2, .1, 2, emission=P.ViewPaint(cell)))
    s.wait(1)
    assert len(views(composition(s))) == 1 and any(m is cell for m in s._handles)
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_a_view_may_be_read_by_an_effect_alone(pld_ir, tmp_path):
    (tmp_path / "look.slang").write_text("""import palladion.shader;
struct Look : IFrameEffect {
    struct Params { Tex2D other; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(lerp(c.rgb, p.other.Load(int3(at.pixel, 0)).rgb, .5), c.a); }
};
""")
    s = P.Scene(fps=60)
    dot = P.Dot()
    s.add(dot, P.Square())
    s.camera.add_effects(P.ShaderEffect(tmp_path / "look.slang", "Look", other=P.ViewPaint(only=dot)))
    s.play(dot.animate.shift(P.UP), run_time=.2)
    comp = composition(s)
    (_, view), = views(comp)
    assert view.Sees().OnlyLength() == 1
    Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_what_a_painted_view_is_not():
    with pytest.raises(DiagnosticError, match="nothing else of it yet"):
        P.Sphere(roughness=P.ViewPaint())
    with pytest.raises(ValueError, match="own colours"):
        P.ViewPaint(color=P.RED)
    with pytest.raises(ValueError, match="no pixels of its own"):
        P.ViewPaint(pixelated=True)
    with pytest.raises(ValueError, match="ratio"):
        P.ViewPaint(P.Camera(), ratio=0)
