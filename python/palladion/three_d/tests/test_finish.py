"""What `scene.camera` does to the whole picture (`three_d/finish.py`): what an author's words come to in the frames the engine
evaluates."""

from __future__ import annotations

import json
import subprocess
from fractions import Fraction
from types import SimpleNamespace

import pytest

import palladion as P
from palladion.core.finish import SETS, WORDS
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner import early
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.timeline.tests.test_at_distance import ROOT, _number, pld_ir  # noqa: F401
from palladion.timeline.tests.wiremodel import Model


@pytest.fixture
def finishes(tmp_path, pld_ir):  # noqa: F811
    """`finishes(scene, 0, 10)`: what is done to the whole picture in each of these frames, None for nothing, and how many
    drawings lie under it."""
    def of(scene, *which, at=None) -> list:
        wire, package = tmp_path / "s.wire", tmp_path / "s.pldn"
        wire.write_bytes(scene.to_wire(at=at))
        built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
        assert built.returncode == 0, built.stdout + built.stderr
        out = []
        for f in which:
            got = subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(f)], capture_output=True, text=True)
            assert got.returncode == 0, got.stdout + got.stderr
            frame = json.loads(got.stdout)
            under = [len(x.get("draws", [])) for x in frame["overlay"].get("steps", [])]
            x = frame.get("finish")
            if x is not None:
                x = {k: [_number(v.get(c, 0)) for c in "xyz"] if k.startswith("tint") else _number(v) if k in WORDS else v for k, v in x.items()}
            out.append((x, *under))
        return out
    return of


def scene(*things):
    s = P.Scene(fps=10)
    s.add(*things)
    return s


def dot(x=0.0, y=0.0):
    return P.Dot(stroke_width=0).move_to((x, y, 0))


def test_the_words_are_the_engines_numbers_and_none_is_no_finish(finishes):
    s = scene(dot())
    s.camera.set(bloom=1, grain=2, contrast=1.2, glare=.5, vignette=1, tint_darks="#0000ff", tint=.5)
    s.wait(1)
    (got, _), = finishes(s, 3)
    assert got["bloom"] == pytest.approx(.28) and got["grain"] == pytest.approx(.015) and got["contrast"] == pytest.approx(1.2) and got["glare"] == .5
    assert got["vignette"] == pytest.approx(.4)
    assert got["tint_darks"] == pytest.approx([-.0361, -.0361, .4639], abs=1e-6)  # blue without its own grey
    plain = scene(dot())
    plain.camera.set(bloom=0, exposure=0)
    plain.wait(1)
    assert finishes(plain, 3)[0][0] is None
    assert "FrameFinish" not in Model(plain.to_wire()).types  # nor the bend that one has on PQ at every moment
    untouched = scene(dot())
    untouched.wait(1)
    assert "FrameFinish" not in Model(untouched.to_wire()).types


def test_each_moves_in_a_play_from_none_and_follows_a_value(finishes):
    s = scene(d := dot())
    v = P.ValueTracker(0)
    s.play(s.camera.animate(rate_func=P.linear).set(exposure=-2, tint_lights="#ff0000"), d.animate.shift(P.RIGHT))
    s.camera.halation = 1  # a line after a play
    s.play(s.camera.animate(rate_func=P.linear).set(contrast=1 + v.value), v.animate(rate_func=P.linear).set_value(1))
    s.wait(1)
    a, b, c, d, e = (x for x, _ in finishes(s, 0, 5, 9, 15, 25))
    assert a is None
    assert b["exposure"] == pytest.approx(.5) and b["tint_lights"][0] == pytest.approx(.5 * .15 * .7874, abs=1e-6)
    assert not c.get("halation") and d["halation"] == pytest.approx(.15) and d["exposure"] == pytest.approx(.25)
    assert d["contrast"] == pytest.approx(1.25) and e["contrast"] == pytest.approx(2)


def test_two_moves_at_once_each_keep_their_word(finishes):
    s = scene(dot())
    s.play(s.camera.animate(rate_func=P.linear).set(bloom=1), s.camera.animate(rate_func=P.linear).set(exposure=1),
           s.camera.frame.animate.scale(.5))
    s.wait(.2)
    half, end = (x for x, _ in finishes(s, 5, 11))
    assert half["bloom"] == pytest.approx(.14) and half["exposure"] == pytest.approx(2 ** .5)
    assert end["bloom"] == pytest.approx(.28) and end["exposure"] == pytest.approx(2)


def test_what_is_put_over_the_others_later_leaves_the_finish_alone(finishes):
    s = scene(x := dot(), y := dot(1))
    s.camera.bloom = 1
    s.play(P.FadeOut(x))
    s.play(P.FadeIn(x))
    s.bring_to_front(y)
    s.wait(1)
    assert finishes(s, 25)[0][0]["bloom"] == pytest.approx(.28)


def test_what_draws_nothing_has_no_place_in_the_order_of_what_comes_and_goes(tmp_path, pld_ir):  # noqa: F811
    """Labels of the camera's that go and come back under what came on meanwhile, and lamps that go and come, in a scene
    whose camera has a finish: the engine takes the film, and only what is drawn is given a place."""
    s, key, late = P.Scene(fps=10), P.Lamp(direction=(-.8, .5, .3)), P.Lamp(direction=(.8, .5, .3))
    s.camera.set(look_at=(0, 0, 0), distance=8, bloom=.6)
    s.add(P.Sphere(radius=1), key, P.Haze(half_at=20))
    a, b = (s.camera.label(P.Square(.3), at=(x, 0, 1.4), side=P.UP) for x in (-1, 1))
    s.play(P.FadeIn(a, b))
    s.play(P.FadeOut(a, b, key), s.camera.animate.set(azimuth=-1.2))
    s.play(P.FadeIn(a, b, key, late, P.Cube().shift(P.UP)))
    s.bring_to_back(a)
    s.wait(.5)
    wire, package = tmp_path / "s.wire", tmp_path / "s.pldn"
    wire.write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr
    film = fb.ScenePackage.GetRootAs(container.read(wire.read_bytes()).ir).Composition()
    nodes = [film.Nodes(i) for i in range(film.NodesLength())]
    ranked = {t.Node() for t in map(film.Tracks, range(film.TracksLength())) if t.Property() == fb.PropertyId.PaintRank} | {
        i for i, n in enumerate(nodes) if fb.PropertyId.PaintRank in {n.Properties(k).Id() for k in range(n.PropertiesLength())}}
    kinds, still = {nodes[i].KindType() for i in ranked}, {fb.NodeKind.FrameFinish, fb.NodeKind.Light, fb.NodeKind.Camera}
    assert still <= {n.KindType() for n in nodes} and {fb.NodeKind.Path2D, fb.NodeKind.Surface} <= kinds and not kinds & still


@pytest.mark.parametrize("moves", [False, True])
def test_what_is_fixed_to_the_frame_lies_over_it(finishes, moves):
    s = scene(dot(), dot(1), title := dot(0, 3).fix_in_frame())
    s.camera.exposure = -1
    s.play(s.camera.frame.animate.scale(.5) if moves else title.animate.shift(P.RIGHT))
    later = dot(2)
    s.add(later)
    s.wait(.5)
    later.fix_in_frame()
    s.wait(.5)
    first, then, last = finishes(s, 5, 12, 17)
    assert [len(x["fixed"]["draws"]) for x, _ in (first, then, last)] == [1, 1, 2]
    assert [n for _, n in (first, then, last)] == [2, 3, 2]


def test_under_solids_too_what_is_fixed_lies_over_it(finishes):
    s = scene(P.Sphere(), dot(), dot(0, 3).fix_in_frame())
    s.camera.set(bloom=1, distance=12)
    s.wait(1)
    (got, under), = finishes(s, 5)
    assert len(got["fixed"]["draws"]) == 1 and under == 1


def test_a_scene_in_the_world_has_it_and_one_that_poses_no_camera_holds_none(finishes):
    s = scene(dot().at_distance(40), dot(1))
    s.camera.set(bloom=1)
    s.play(s.camera.animate.travel(4))
    (got, _), = finishes(s, 5)
    assert got["bloom"] == pytest.approx(.28) and got["above_white"]
    flat = scene(dot())
    flat.play(flat.camera.animate.set(bloom=1))
    assert "Camera" not in Model(flat.to_wire()).types


def test_a_flat_lamp_shines_where_there_is_a_finish(finishes, pld_ir, tmp_path):  # noqa: F811
    s = scene(P.Circle(brightness=4, fill_opacity=1, stroke_width=0))
    s.camera.bloom = 1
    s.wait(1)
    (got, _), = finishes(s, 5)
    assert got["overlay_above"] and got["above_white"]
    snap = subprocess.run([pld_ir, "snapshot", str(tmp_path / "s.pldn"), "--frame", "5"], capture_output=True, text=True).stdout
    assert [_number(d["brightness"]) for x in json.loads(snap)["overlay"]["steps"] for d in x["draws"]] == [4]
    bare = scene(P.Circle(brightness=4))
    bare.wait(1)
    with pytest.raises(AssertionError, match="LAYER_INVALID.*brightness above 1 in a scene without a finish"):
        finishes(bare, 5)


def test_one_frame_alone_has_what_the_film_has_there(finishes):
    s = scene(dot(), *(dot(.01 * i, 1) for i in range(20)))
    s.play(s.camera.animate(rate_func=P.linear).set(bloom=1))
    s.play(s.camera.animate(rate_func=P.linear).set(exposure=-1, bloom=0))
    s.add(dot(0, 3).fix_in_frame())
    s.wait(2)
    whole = finishes(s, 5, 15, 25)
    for f, want in zip((5, 15, 25), whole, strict=True):
        assert finishes(s, f, at=Fraction(f, 10)) == [want]


def test_two_scenes_and_a_wire_asked_for_twice_go_by_their_own_words(finishes):
    s = scene(dot())
    s.camera.bloom = 1
    s.play(s.camera.animate.set(grain=1))
    first = s.to_wire()
    other = scene(dot())
    other.wait(1)
    assert finishes(other, 7)[0][0] is None
    assert s.to_wire() == first and finishes(s, 7)[0][0]["bloom"] == pytest.approx(.28)


def test_a_finish_by_its_name_gives_way_to_a_word(finishes):
    s = scene(dot())
    s.camera.set(halation=1)
    s.camera.set(finish="film", bloom=2)
    s.camera.grain = 0
    s.play(s.camera.animate(rate_func=P.linear).set(vignette=0))
    s.wait(.5)
    half, end = (x for x, _ in finishes(s, 5, 12))
    assert half["bloom"] == pytest.approx(.56) and half["contrast"] == pytest.approx(1.175) and half["contrast_color"] == pytest.approx(.35) and not half.get("grain") and half["halation"] == pytest.approx(.15)
    assert half["vignette"] == pytest.approx(.2) and not end.get("vignette")
    s = scene(dot())
    s.play(s.camera.animate(rate_func=P.linear).set(finish="film"))
    s.camera.finish = None  # a line after a play
    s.wait(1)
    half, end = (x for x, _ in finishes(s, 5, 12))
    assert half["bloom"] == pytest.approx(.07) and end is None
    s = scene(dot())
    s.camera.finish = "film"
    s.camera.finish = None
    s.wait(1)
    assert "FrameFinish" not in Model(s.to_wire()).types


def test_a_word_of_ones_own_stands_whichever_line_names_the_finish(finishes):
    def of(*lines):
        s = scene(dot())
        for line in lines:
            s.camera.set(**line)
        s.wait(1)
        return finishes(s, 5)[0][0]

    said = dict(exposure=1, bloom=2, halation=1)
    first, last, one, other = of(said, {"finish": "film"}), of({"finish": "film"}, said), of({**said, "finish": "film"}), of({"finish": "film", **said})
    assert first == last == one == other
    assert first["exposure"] == pytest.approx(2) and first["bloom"] == pytest.approx(.56) and first["halation"] == pytest.approx(.15) and first["contrast"] == pytest.approx(1.175)
    # None is no finish, and leaves one's own words too; what a name said goes with the name
    none = of(said, {"finish": "film"}, {"finish": None})
    assert none == of({"finish": None}, said) == of(said) and none.get("contrast", 1) == 1
    assert of({"finish": "film"}, {"finish": None}) is None


def test_a_finish_named_along_the_way_takes_the_words_that_it_names(finishes):
    s = scene(dot())
    s.camera.set(exposure=1, bloom=2, halation=1)
    s.play(s.camera.animate(rate_func=P.linear).set(finish="film"))
    s.play(s.camera.animate(rate_func=P.linear).set(finish=None))
    s.wait(1)
    film, none = (x for x, _ in finishes(s, 10, 25))
    assert film["bloom"] == pytest.approx(.14) and film["halation"] == pytest.approx(.15) and film["exposure"] == pytest.approx(2)
    assert none["exposure"] == pytest.approx(2) and not none.get("bloom") and not none.get("halation") and none.get("contrast", 1) == 1


def stone(**look):
    return P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0), (0, 0, 1)], [(0, 2, 1), (0, 1, 3), (1, 2, 3), (2, 0, 3)], **look)


def test_a_picture_of_lit_things_has_a_films_finish_and_mathematics_on_a_bare_page_has_none(finishes):
    def of(*things, at=5, scene_=None, **words):
        s = scene_ or scene(*things)
        if words:
            s.camera.set(**words)
        s.wait(1)
        return finishes(s, at)[0][0]

    whole = of(stone())
    assert whole["vignette"] == pytest.approx(.4) and whole["grain"] > 0
    of_words = of(stone(), bloom=0)
    assert not of_words.get("bloom") and of_words["contrast"] == whole["contrast"]
    assert of(stone(), finish=None) is None and of(dot()) is None and of(P.Cube(), finish="film") == whole
    # mathematics: what a formula draws, and what one reads it by, on a bare page
    ax = P.ThreeDAxes()
    assert of(ax, ax.plot_surface(lambda x, y: P.expr.sin(x) * y), P.Sphere(color=P.RED)) is None
    assert of(P.Cube()) == of(P.Cube(), P.Sphere()) == whole  # bodies alone
    assert "FrameFinish" in Model(scene(P.Cube(), P.Haze(1 / 40)).to_wire()).types
    # a floor, a rough surface and a ball of one's own on it leave it clean; a thing to look at and metal don't
    hill = P.ParametricSurface(lambda u, v: (u, v, P.expr.sin(u) * v), color_by="height", roughness=.8)
    assert of(hill.copy(), P.Box(9, 9, .1).shift(2 * P.IN), stone().scale(.2)) is None
    for more in ((stone(),), (P.Box(9, 9, .1, metalness=1).shift(2 * P.IN),), (P.Box(9, 9, .1).shift(2 * P.IN), stone())):
        assert of(hill.copy(), *more) == whole, more
    # a play moves a word from what the scene has; and what a later play brings decides from the first frame on, for one frame alone too
    s = scene(stone())
    s.play(s.camera.animate(rate_func=P.linear).set(vignette=0))
    assert of(scene_=s)["vignette"] == pytest.approx(.2)
    def grows():
        s = scene(P.Cube(), dot(0, 3).fix_in_frame())
        s.wait(1)
        s.play(P.FadeIn(stone()))
        return s

    alone = SimpleNamespace(to_wire=lambda at: early.wire(grows(), SimpleNamespace(report={}), at))
    (got, under), = finishes(grows(), 5)
    assert {**got, "fixed": 0} == {**whole, "fixed": 0, "time": got.get("time")} and under == 0
    (first, _), = finishes(alone, 5, at=Fraction(1, 2))
    assert {**first, "fixed": 0} == {**got, "fixed": 0}


def test_only_a_lit_picture_takes_the_share_that_a_films_contrast_gives_to_colours_and_at_1_it_is_the_look_before(finishes, monkeypatch):
    def flat(**words):
        s = scene(dot(), P.Square(fill_opacity=1))
        s.camera.set(**words) if words else None
        s.wait(1)
        return s

    def lit(**words):
        s = scene(stone())
        s.camera.set(**words) if words else None
        s.wait(1)
        return s

    def page():
        ax = P.ThreeDAxes()
        s = scene(ax, ax.plot_surface(lambda x, y: P.expr.sin(x) * y))
        s.wait(1)
        return s

    others = lambda: [s.to_wire() for s in (flat(), flat(contrast=1.3), lit(finish=None), lit(finish=None, contrast=1.3), page())]  # noqa: E731
    got, now, one, own = others(), *(finishes(lit(**w), 5)[0][0] for w in ({}, {"contrast_color": 1}, {"contrast_color": .8}))
    monkeypatch.setitem(SETS, "film", {k: v for k, v in SETS["film"].items() if k != "contrast_color"})  # the set before the word
    assert others() == got
    before = finishes(lit(), 5)[0][0]
    assert one == before
    assert now == {**before, "contrast_color": pytest.approx(.35)} and own == {**before, "contrast_color": pytest.approx(.8)}


def test_a_look_of_ones_own_is_finished_by_its_author(tmp_path):
    (tmp_path / "look.slang").write_text("""import palladion.shader;
struct Darker : IFrameEffect {
    struct Params {}
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) { return float4(colour.rgb * .9, colour.a); }
};""")

    def has(**words):
        s = scene(stone())
        s.camera.add_effects(P.ShaderEffect(str(tmp_path / "look.slang"), "Darker"))
        s.camera.set(**words)
        return "FrameFinish" in Model(s.to_wire()).types

    assert not has() and has(finish="film")


def test_before_a_pale_page_the_corners_stay(finishes):
    def corners(background, *things):
        s = P.Scene(fps=10, background=background)
        s.add(stone(), *things)
        s.wait(1)
        return finishes(s, 5)[0][0].get("vignette")

    assert not corners("#f2efe8") and not corners(P.WHITE)
    assert corners("#101820") and corners(P.WHITE, P.Box(90, 90, .1).shift(2 * P.IN))  # a ground is a place
    assert not corners(P.WHITE, P.Box(3, 3, .1).shift(2 * P.IN))


@pytest.mark.skipif(not hasattr(P, "View"), reason="there are no views yet")
def test_a_page_whose_solids_a_view_alone_shows_has_none():
    def has(*under, at=(0, 0, 0)):
        thing = P.Cube().shift(at)
        view = P.View(P.Camera(look_at=thing, distance=6), width=4, height=3).to_corner(P.UR)
        return "FrameFinish" in Model(scene(thing, *under, view).to_wire()).types

    page = P.Rectangle(width=16, height=9, fill_color=P.WHITE, fill_opacity=1)
    assert has() and has(page.copy().scale(.5))
    assert not has(page) and not has(at=(0, 60, 0))


@pytest.mark.parametrize("words, says", [
    ({"bloom": -1}, "camera.bloom=-1: 0 or more"), ({"contrast_around": 0}, "above 0"), ({"grain": "much"}, "a number, or a value that changes"),
    ({"blooom": 1}, "Camera has no 'blooom'.*bloom"), ({"tint_darks": "greeen"}, "greeen"),
    ({"finish": "filmm"}, "camera.finish='filmm': 'film', or None")])
def test_what_cannot_be_says_what_to_write(words, says):
    with pytest.raises((TypeError, ValueError), match=says):
        scene(dot()).camera.set(**words)


@needs_daemon
def test_the_guides_scene_runs(measured, monkeypatch, finishes):  # noqa: F811
    text = (ROOT / "docs/authoring.md").read_text().split("### Glow, colour and grain of the whole picture")[1]
    ran = []
    monkeypatch.setattr(P, "run", ran.append)
    exec(compile(text.split("```python\n")[1].split("```")[0], "guide.py", "exec"), {"__name__": "guide"})
    assert "FrameFinish" in Model(ran[0].to_wire()).types


def test_a_finish_has_no_rank_among_things_that_leave_and_come_back():
    s, ball = P.Scene(fps=24), P.Sphere(radius=.3)
    s.camera.set(grain=.5)
    s.add(ball)
    s.play(P.Do(s.remove, ball).at(.2), P.Add(ball).at(.6), P.Wait(1))
    s.to_wire()
    assert "paint_rank" not in s.core.finish.stated_properties()


def test_what_changes_nothing_is_no_finish_and_a_value_is_one() -> None:
    from palladion.core.finish import WORDS, say

    v = P.ValueTracker(0).get_value()
    for words, none in ((dict(WORDS), True), ({}, True), (dict(exposure=0, tint_darks=(0, 0, 0)), True), (dict(tint_darks=(v, v, v)), False),
                        (dict(exposure=v), False), (dict(tint_lights=[0, .1, 0]), False)):
        core = P.Scene().core
        say(core, words)
        assert (core.finish is None) == none, words
