"""A picture that loses its whiskers and loose hairs, and nothing else."""

import json

import numpy as np
import pytest
from PIL import Image, ImageDraw

from palladion_materializer import recipes
from palladion_materializer.formats.recipes import DEFAULT

GROUND, FUR = (205, 208, 212), (150, 100, 60)


def animal(whiskers: bool, coat=FUR, ground=GROUND):
    im = Image.new("RGB", (900, 700), ground)
    d = ImageDraw.Draw(im)
    for k in range(5) if whiskers else ():
        d.line([(300, 300), (90, 180 + 60 * k)], (60, 50, 45), 2)
        d.line([(320, 330), (520, 440 + 20 * k)], (250, 250, 250), 2)  # some lie before its body
    d.ellipse((250, 200, 700, 600), coat)
    d.polygon([(640, 260), (820, 60), (690, 330)], coat)  # an ear, whose end is as thin as a whisker
    return im


def shorn(folder, im, kind="png"):
    folder.mkdir()
    im.save(folder / f"in.{kind}")
    source = folder / f"in.{kind}"
    (folder / "job.json").write_text(json.dumps({"recipe": {"name": "shorn", "version": DEFAULT["shorn"].version, "parameters": {}}, "form": None,
                                                 "inputs": [["picture", str(source)]]}))
    done = recipes.run(folder)
    assert done["ok"], done
    shorn.same = (folder / "out" / done["main"]).read_bytes() == source.read_bytes()
    return np.asarray(Image.open(folder / "out" / done["main"])).astype(int), done["tools"]["shorn"]


def test_whiskers_get_the_grounds_colour_and_the_body_is_as_it_was(tmp_path):
    bare, was = (np.asarray(animal(w)).astype(int) for w in (False, True))
    new, said = shorn(tmp_path / "a", animal(True))
    beside = (bare == GROUND).all(2)
    hairs, left = (np.abs(x - bare).max(2) * beside > 12 for x in (was, new))
    assert hairs.sum() > 1000 and left.sum() < .03 * hairs.sum() and "were hairs" in said, left.sum()  # where they leave the body a stub may stay
    assert (new == was)[~beside].all()  # those before the body, too


def cleared(im, *bare):
    """Without its ground, as a drawer of cut-outs gives it."""
    out = np.dstack([np.asarray(im), np.where((np.asarray(im) == GROUND).all(2), 0, 255).astype("u1")])
    return Image.fromarray(out)


@pytest.mark.parametrize("kind, im", [("png", cleared(animal(False, coat=(204, 204, 204)))), ("png", animal(False)), ("jpg", animal(False))])
def test_a_picture_without_hairs_goes_on_as_the_file_that_it_was(tmp_path, kind, im):
    """The first: a grey thing on a clear ground, which is laid on no grey."""
    _, said = shorn(tmp_path / "a", im, kind)
    assert shorn.same and "as it was" in said, said


def test_whiskers_on_a_clear_ground_become_clear_and_no_other_point_changes(tmp_path):
    im, bare = np.asarray(cleared(animal(True))).astype(int), np.asarray(cleared(animal(False))).astype(int)
    new, said = shorn(tmp_path / "a", cleared(animal(True)))
    hairs = (bare[..., 3] == 0) & (im[..., 3] > 0)
    assert "were hairs" in said and hairs.sum() > 1000 and (new[..., 3][hairs] > 12).sum() < .03 * hairs.sum()
    assert (new == im)[bare[..., 3] > 0].all()
    from scipy.ndimage import binary_dilation

    assert (new == im)[~binary_dilation(hairs, iterations=8)].all()


def test_a_picture_that_a_service_would_not_take_is_written_anew(tmp_path):
    new, _ = shorn(tmp_path / "a", animal(False), "webp")
    assert not shorn.same and new.shape == (700, 900, 3) and (tmp_path / "a/out/shorn.png").exists()


def test_grey_hair_before_a_grey_ground_is_no_loose_hair(tmp_path):
    im = animal(False, coat=(208, 210, 214))
    d = ImageDraw.Draw(im)
    for x in range(330, 620, 9):
        d.line([(x, 260), (x + 30, 540)], (120, 122, 126), 3)
    new, _ = shorn(tmp_path / "a", im)
    assert (new == np.asarray(im))[280:520, 380:600].all()


def temple(ground):
    """A bald head whose light grey hair stands at its side in a narrow strip, and one whisker as far off it as the picture is wide."""
    im = Image.new("RGB", (900, 900), ground)
    d = ImageDraw.Draw(im)
    d.ellipse((420, 90, 760, 700), (226, 190, 172))
    d.polygon([(470, 170), (408, 260), (396, 420), (420, 520), (440, 420)], tuple(v + k for v, k in zip(ground, (-9, -7, 2))))
    for k in range(9):
        d.line([(464 - 6 * k, 190 + 14 * k), (438 - 4 * k, 300 + 26 * k)], (128, 128, 138), 2)
    d.line([(420, 640), (90, 780)], (60, 50, 45), 2)
    return im


def test_light_grey_hair_at_a_temple_stays_and_a_whisker_beside_it_goes(tmp_path):
    im = temple((190, 191, 193))
    was = np.asarray(im).astype(int)
    new, said = shorn(tmp_path / "a", im)
    assert (new != was).any(2)[170:560, 396:470].sum() < 100  # the end of the last strand, where no other is beside it
    assert "were hairs" in said and np.abs(new - (190, 191, 193)).max(2)[720:800, 80:200].max() < 12


def test_a_ground_that_isn_t_plain_leaves_the_picture_as_it_was(tmp_path):
    im = animal(True)
    d = ImageDraw.Draw(im)
    for y in range(0, 700, 28):
        d.line([(0, y), (900, y + 9)], (90, 60, 40), 3)
    new, said = shorn(tmp_path / "a", im)
    assert (new == np.asarray(im)).all() and "as it was" in said
