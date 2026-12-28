"""`SkyPicture` and `P.Scene(sky=)`: what a script says of the sky, and what the package then holds."""

from __future__ import annotations

import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.core import sky_suns
from palladion.core.tests.test_paints import kind_of, nodes_of, package
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError


def harbour(high: int = 128, sun: float = 3000.0) -> np.ndarray:
    y, x = np.mgrid[0:high, 0:2 * high]
    v, u = (y + .5) / high * np.pi, (x + .5) / high * np.pi - np.pi
    way = np.stack([np.sin(v) * np.sin(u), np.sin(v) * np.cos(u), np.cos(v)], -1)
    to = np.array([1., 1., 1.]) / 3**.5
    out = np.where(way[..., 2:] > 0, [.3, .5, 1.], [.2, .15, .1]) + (np.arccos(np.clip(way @ to, -1, 1)) < .06)[..., None] * [sun, .9 * sun, .7 * sun]
    return out.astype(np.float32)


def lights(scene) -> list:
    return [kind_of(n, fb.Light) for n in nodes_of(scene) if n.KindType() == fb.NodeKind.Light]


def test_a_picture_lights_as_much_as_a_scene_that_says_nothing_and_its_sun_is_a_lamp():
    picture = harbour()
    sky = P.SkyPicture(picture)
    kept = sky.node.picture
    assert kept.dtype == np.float16 and kept.shape == (128, 256, 3)
    assert float(sky_suns.facing(kept.astype(np.float32)) @ sky_suns.LUMINANCE) * float(sky.node.base("illuminance")) == pytest.approx(4, rel=1e-2)
    (sun,), (cap,) = sky.suns, sky.node.caps
    assert np.allclose(cap[:3], 3**-.5, atol=.01) and sun.node.casts_shadows
    scene = P.Scene(sky=sky)
    scene.add(P.Sphere())
    of_sky, of_sun, _ = lights(scene)  # and what surfaces send on
    assert of_sky.Kind() == fb.LightKind.Environment and of_sky.CapsLength() == 1 and not of_sky.Unseen()
    assert of_sun.Kind() == fb.LightKind.Directional and scene.sky is sky
    sky.remove(sun)
    assert len(lights(scene)) == 2 and lights(scene)[0].CapsLength() == 1  # it stays in the picture, and out of the light


def test_a_sun_brighter_than_a_half_holds_is_kept_whole():
    sky = P.SkyPicture(harbour(sun=1e9), measured=True)
    assert sky._unit == pytest.approx(1e9 / 65504, rel=1e-3) and sky.strength == pytest.approx(1)
    bright = harbour(sun=1e9)
    assert float(sky.node.picture.max()) * sky._unit == pytest.approx(float(bright.max()), rel=1e-2)


def test_it_dims_turns_and_takes_a_colour_over_time():
    scene = P.Scene(sky=P.SkyPicture(harbour(), turn=.5, strength=.5, color="#ff8800"))
    scene.add(P.Box())
    assert scene.sky.strength == .5 and scene.sky.turn == .5 and scene.sky.get_color() == P.ManimColor("#ff8800")
    scene.play(scene.sky.animate.set(strength=2, turn=1.5, color=P.BLUE), run_time=1)
    tracks = {t.Property() for t in _tracks(scene)}
    assert tracks == {fb.PropertyId.Illuminance, fb.PropertyId.Angle, fb.PropertyId.LightColor}


def test_a_sky_may_be_seen_and_mirrored_and_light_nothing_and_its_suns_with_it():
    plain, kept = P.Scene(sky="#9db8d8"), P.Scene(sky="#9db8d8")
    kept.sky.diffuse = 0
    assert kept.sky.diffuse == 0 and (kept.sky.specular, plain.sky.diffuse) == (1, 1)
    words = {"diffuse", "specular"}
    assert not words & plain.sky.node.stated_properties().keys() and words & kept.sky.node.stated_properties().keys() == {"diffuse"}
    scene = P.Scene(sky=P.SkyPicture(harbour(), specular=.5))
    scene.add(P.Box())
    assert scene.sky.specular == .5
    scene.play(scene.sky.animate.set(diffuse=0), run_time=1)
    tracks = [t.Property() for t in _tracks(scene)]
    assert tracks == [fb.PropertyId.LightDiffuse]


def _tracks(scene):
    c = package(scene).Composition()
    return [c.Tracks(i) for i in range(c.TracksLength())]


def test_a_colour_is_a_clear_sky():
    scene = P.Scene(sky="#9db8d8")
    scene.add(P.Box())
    only, sent = lights(scene)
    assert only.Kind() == fb.LightKind.Sky and sent.Automatic() and scene.sky.strength == pytest.approx(1)


@pytest.mark.parametrize("ending, depth", [("exr", "gbrpf32le"), ("hdr", "gbrpf32le")])
def test_a_file_is_read_as_the_light_it_holds(tmp_path, monkeypatch, ending, depth):
    picture = harbour(32, sun=40.0)
    raw = np.stack([picture[..., k] for k in (1, 2, 0)]).astype("<f4").tobytes()
    asked = ["ffmpeg", "-v", "error", "-f", "rawvideo", "-pix_fmt", depth, "-s", "64x32", "-i", "-", str(tmp_path / f"harbour.{ending}")]
    subprocess.run(asked, input=raw, check=True)
    script = tmp_path / "scene.py"
    script.write_text("")
    from palladion import files

    monkeypatch.setattr(files, "beside", lambda site: script)
    from palladion.three_d.sky import _read

    assert np.allclose(_read(f"harbour.{ending}"), picture, rtol=.02, atol=.02)


def test_things_keep_the_light_of_a_sky_off_one_another_unless_it_says_not_to():
    for sky in ("#9db8d8", P.SkyPicture(harbour(32))):
        scene = P.Scene(sky=sky)
        scene.add(P.Box())
        assert scene.sky.casts_shadows and lights(scene)[0].CastsShadows()
    for scene in (P.Scene(sky=P.SkyPicture(harbour(), casts_shadows=False)), P.Scene(sky="#9db8d8")):
        scene.sky.casts_shadows = False
        scene.add(P.Box())
        of_sky, *suns = lights(scene)
        assert not of_sky.CastsShadows() and all(sun.CastsShadows() for sun in suns)
    with pytest.raises(ValueError, match="whole film"):
        scene.play(scene.sky.animate.set(casts_shadows=True))
    with pytest.raises(ValueError, match="True or False"):
        scene.sky.casts_shadows = "all"


def test_what_is_no_sky_is_refused_with_the_reason():
    for said, why in (("photo.jpg", "no light brighter than white"), (np.zeros((4, 4, 3)), "twice as wide as high"), (np.zeros((2, 4, 3)), "gives any light")):
        with pytest.raises(DiagnosticError, match=why):
            P.SkyPicture(said)
    with pytest.raises(DiagnosticError, match="no light brighter than white"):
        P.Scene(sky="photo.jpg")


def test_a_large_picture_is_kept_smaller_and_as_bright():
    from palladion.three_d.sky import _light

    picture = harbour(300, sun=5.0)
    small = _light(picture, "", 256)
    assert small.shape == (128, 256, 3)
    assert np.allclose(small.mean(axis=(0, 1), dtype=float), picture.mean(axis=(0, 1), dtype=float), rtol=1e-5)


def test_a_drawing_over_a_sky_has_a_camera_and_a_sky_that_is_not_seen_needs_none():
    for seen in (True, False):
        scene = P.Scene(sky=P.SkyPicture(harbour(32), seen=seen))
        scene.add(P.Circle())
        assert any(n.KindType() == fb.NodeKind.Camera for n in nodes_of(scene)) == seen


def test_an_authors_own_sky_is_a_name_like_any_other():
    scene = P.Scene()
    scene.sky = P.Rectangle()
    scene.add(scene.sky)
    scene.remove(scene.sky)
    assert not any(n.KindType() == fb.NodeKind.Path2D for n in nodes_of(scene))
    scene = P.Scene()
    scene.sky = "blue"
    scene.add(P.Circle())
    assert nodes_of(scene)


def test_a_picture_of_few_pixels_has_no_sun():
    assert P.SkyPicture(harbour(256), resolution=16).suns is not None
    assert sky_suns.find(harbour(8)) == []


def test_a_haze_under_a_sky_has_the_light_of_its_horizon():
    from palladion.ir import container
    from palladion.ir import schema_fb as fb

    picture = np.full((90, 180, 3), .2, np.float32)
    picture[41:45] = (.5, .6, .8)
    picture[41:45, 20:30] = 40  # a low sun, and its glow
    for unlit, seen in ((False, True), (True, True), (False, False)):
        s = P.Scene(background="#203040", sky=P.SkyPicture(picture, measured=True, seen=seen))
        s.add(P.Haze(20, unlit=unlit))
        s.play(s.sky.animate.set(strength=.5))
        composition = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir).Composition()
        (n,) = (n for n in map(composition.Nodes, range(composition.NodesLength())) if n.KindType() == fb.NodeKind.Density)
        (colour,) = (p for p in map(n.Properties, range(n.PropertiesLength())) if p.Id() == fb.PropertyId.LightColor)
        follows = seen and not unlit
        assert (colour.ValueType() == fb.Value.Constant) != follows
        assert n.Domain() == (fb.RadiometricDomain.Inherit if follows else fb.RadiometricDomain.DisplayReferred)


def test_colours_are_a_sky_from_overhead_down_to_the_horizon():
    scene = P.Scene(sky=("#0f1737", "#75405a", "#d98a5e"))
    sky, high = scene.sky, scene.sky.node.picture.shape[0]
    rows = sky.node.picture[:, 0].astype(np.float32)
    top, low, ground = rows[0], rows[high // 2 - 1], rows[-1]
    assert top[2] > top[0] and low[0] > 3 * low[2] and low.sum() > ground.sum() > 0 and not sky.suns
    assert P.Scene(sky=P.SkyPicture(("#0f1737", "#d98a5e"), strength=.2)).sky.strength == pytest.approx(.2)
    assert P.Box(unlit=True).node.domain == fb.RadiometricDomain.DisplayReferred != P.Box().node.domain
