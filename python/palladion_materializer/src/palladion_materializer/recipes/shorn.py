"""The recipe ``shorn``: a picture whose thing has lost its whiskers and loose hairs, for a service that makes a solid stick of each.

Nothing is drawn anew. What stands out of the plain ground and is thinner than ``thin`` gets what the ground has beside it, its colour or that it is clear;
what lies before the body stays, where it did no harm (the comparison of 2026-12-27), and so does every point of the body. A picture that has no such
hair, or whose ground isn't plain, goes on as the file that it was."""

from __future__ import annotations

from importlib.metadata import version

from itertools import product

import numpy as np

from . import Job, NotMade, likeness
from .colour import lab, rgb

THIN = .005  # of the picture's longer side: a whisker and a lock's loose end, and no claw, tail or finger
FAINT, SURELY = 3.0, 8.0  # so far from the ground's colour (Lab) a hair, and a body
LARGEST = 3072  # points a side: a larger one could be more than a service takes
MOST_BYTES = 20_000_000  # and so could one of more bytes than any of them takes (``formats.capabilities.SERVICES``)
KINDS = {"PNG": ("png", "image/png"), "JPEG": ("jpg", "image/jpeg")}  # that every one of them takes
LONG = 8  # times half of ``thin`` a hair is long at least
STRANDS = .3  # of what is hardly another colour than the ground has surely another, where it is hair and no shadow
DENSE = .6  # of a place may be thin things: whiskers have ground between them, and more is a head of hair
MOST = .04  # of a picture may be hairs: more is a ground with something in it


def make(job: Job) -> dict:
    from PIL import Image, ImageOps

    thin = float(job.parameters.get("thin", THIN))
    if not 0 < thin < .1:
        raise NotMade(f"thin is {thin:g}, a share of the picture's longer side: .005 as a rule")
    source = job.input("picture").read_bytes()
    with Image.open(job.input("picture")) as im:
        kind, profile = KINDS.get(im.format), im.info.get("icc_profile")
        good = kind is not None and max(im.size) <= LARGEST and len(source) <= MOST_BYTES and im.getexif().get(0x0112, 1) == 1  # it lies as it is shown
        im = ImageOps.exif_transpose(im).convert("RGBA")
        im.thumbnail((LARGEST, LARGEST))
        picture = np.asarray(im)
    try:
        new, share = without_hairs(picture, thin)
        said = f"{share:.2%} of the picture were hairs that stood off it, and are as the ground beside them now" if share else "as it was: no hair stands off it"
    except likeness.Unsure as e:
        new, share, said = picture, 0.0, f"as it was: {e}"
    name, media = kind if good and not share else KINDS["PNG"]
    if good and not share:
        (job.out / f"shorn.{name}").write_bytes(source)
    else:
        Image.fromarray(new if (new[..., 3] < 255).any() else new[..., :3]).save(job.out / f"shorn.{name}", icc_profile=profile)
    return {"main": f"shorn.{name}", "files": [{"path": f"shorn.{name}", "role": "picture", "media_type": media}],
            "tools": {**{k: version(k) for k in ("numpy", "scipy", "pillow")}, "shorn": said}}


def _before(picture: np.ndarray) -> np.ndarray:
    """A picture, (h, w, 4), as it is seen; where it is clear, before the colour that is furthest from all that it shows: a grey thing would be lost on grey."""
    clear = 1 - picture[..., 3:] / 255
    if not clear.any():
        return picture[..., :3]
    its = picture[picture[..., 3] > 127][:, :3]
    if not len(its):
        raise likeness.Unsure("all of it is clear")
    its = lab(its[np.random.default_rng(0).choice(len(its), min(20000, len(its)), replace=False)] / 255)
    behind = max((np.array(c) for c in product((0, 128, 255), repeat=3)), key=lambda c: np.percentile(np.linalg.norm(its - lab(c / 255), axis=1), 2))
    return np.round(picture[..., :3] * (1 - clear) + behind * clear).astype("u1")


def without_hairs(whole: np.ndarray, thin: float = THIN) -> tuple[np.ndarray, float]:
    """The picture, (h, w, 4), without what is thinner than ``thin`` and stands out of its ground; and how much of it that was. Outside of that no point
    of it changes, in colour or in how clear it is."""
    from scipy.ndimage import binary_dilation, distance_transform_edt, find_objects, gaussian_filter, grey_opening, label

    picture = _before(whole)
    h, w = picture.shape[:2]
    c, rim = lab(picture / 255), np.ones((h, w), bool)
    n = max(4, min(h, w) // 50)
    rim[n:-n, n:-n] = False
    rim &= np.linalg.norm(c - np.median(c[:n], (0, 1)), axis=2) < 20  # and not shoulders that the picture cuts off
    ground = likeness.Ground(c, ~rim)
    flat = ground.at(np.stack(np.mgrid[:h, :w][::-1], -1).reshape(-1, 2) + .5).reshape(h, w, 3)
    r = max(1, round(thin * max(h, w) / 2))
    y, x = np.mgrid[-r:r + 1, -r:r + 1]
    disc = x * x + y * y <= (r + .5) ** 2
    out = np.linalg.norm(c - flat, axis=2)
    on = out > SURELY
    # A large mass of which only strands stand out is of the body too: grey hair before a grey ground.
    body = _large(_opened(on, r)) | _large(_opened(~_opened(~on, r), 8 * r))
    # And so is what is hardly another colour than the ground, as wide as no hair is, and has strands all over: light grey hair at a temple. A soft shadow has none.
    faint = out > FAINT
    strands = gaussian_filter(on * 1.0, 4 * r) / np.maximum(gaussian_filter(faint * 1.0, 4 * r), .05)
    if (mass := _large((wide := _opened(faint, 2 * r)) & (strands > STRANDS))).any():
        body |= wide & (distance_transform_edt(~mass) < 6 * r)
    body = _filled(body)
    fine = (out - grey_opening(out, footprint=disc)) * ~body  # what is thin, over a soft shadow too
    dense = gaussian_filter(((fine > FAINT / 2) | faint & ~body) * 1.0, 4 * r) / np.maximum(gaussian_filter(~body * 1.0, 4 * r), .05)
    if (mass := _large(dense * ~body > DENSE, 120 * r * r)).any():
        body |= distance_transform_edt(~mass) < 6 * r
    hair = (fine > FAINT) & ~body
    parts, n = label(hair, np.ones((3, 3)))
    long = np.array([np.hypot(*(i.stop - i.start for i in at)) for at in find_objects(parts)]) / r
    grows = np.bincount(parts[distance_transform_edt(~body) <= r + 1], minlength=n + 1)[1:] > 0
    goes = long > LONG  # the end of a claw or of a horn is as thin, and short
    if goes.any():  # with the crumbs that a faint hair ends in
        goes |= ~grows & (np.bincount(parts[distance_transform_edt(~np.array([False, *goes])[parts]) < LONG * r], minlength=n + 1)[1:] > 0)
    hair = np.array([False, *goes])[parts]
    if (mass := _opened(~_opened(~hair, r), 5 * r)).any():  # so many beside one another are a head of hair that was missed till here
        hair &= distance_transform_edt(~mass) > 6 * r
    if (share := float(hair.mean())) > MOST:
        raise likeness.Unsure("its ground isn't plain")
    if not share:
        return whole, 0.0
    hair = binary_dilation(hair, iterations=2) & ~body
    free = ~(hair | binary_dilation(body, iterations=2)) * 1.0
    near = gaussian_filter(free, 2 * r)
    beside = np.stack([gaussian_filter((c[..., i] - flat[..., i]) * free, 2 * r) for i in range(3)], -1) / (near + .02)[..., None] + flat
    much = np.where(body, 0, gaussian_filter(hair * 1.0, .7))[..., None]
    much = np.where(hair[..., None], 1, much)
    # As solid as the ground beside it: where that is clear, the hair's own colour is of no account and stays.
    solid = whole[..., 3:] / 255.0
    ground = ((gaussian_filter(solid[..., 0] * free, 2 * r) + .001 * np.median(solid[rim])) / (near + .001))[..., None]
    colour = np.where((much > 0) & (ground > .5), np.round(255 * rgb(c + (beside - c) * much)), whole[..., :3])
    return np.concatenate([colour, np.where(much > 0, np.round(255 * (solid + (ground - solid) * much)), whole[..., 3:])], -1).astype("u1"), share


def _opened(on: np.ndarray, r: int) -> np.ndarray:
    """What a disc of that radius fits into; the picture goes on beyond its edges as it is there."""
    from scipy.ndimage import distance_transform_edt

    within = distance_transform_edt(np.pad(on, r + 1, "edge")) > r
    return (distance_transform_edt(~within) <= r)[r + 1:-r - 1, r + 1:-r - 1] if within.any() else np.zeros_like(on)


def _large(on: np.ndarray, least: float = 0) -> np.ndarray:
    """Without crumbs, such as there are where hairs cross or meet."""
    from scipy.ndimage import label

    parts, _ = label(on)
    much = np.bincount(parts.ravel())
    much[0] = 0
    return (much > max(.01 * much.max(), least))[parts]


def _filled(on: np.ndarray) -> np.ndarray:
    """With what it encloses, alone or together with one side of the picture that cuts it off."""
    from scipy.ndimage import binary_fill_holes

    out = on.copy()
    for i in range(4):
        page = np.pad(np.rot90(on, i), ((1, 0), (0, 0)), constant_values=True)
        out |= np.rot90(binary_fill_holes(page)[1:], -i)
    return out
