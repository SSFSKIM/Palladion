"""The recipe ``shorn``: a picture whose thing has lost its whiskers and loose hairs, for a service that makes a solid stick of each.

Nothing is drawn anew. What stands out of the plain ground and is thinner than ``thin`` gets the ground's own colour of that place; what lies before the
body stays, where it did no harm (the comparison of 2026-12-27), and so does every point of the body. A picture whose ground isn't plain stays as it is."""

from __future__ import annotations

from importlib.metadata import version

import numpy as np

from . import Job, NotMade, likeness
from .colour import lab, rgb

THIN = .005  # of the picture's longer side: a whisker and a lock's loose end, and no claw, tail or finger
FAINT, SURELY = 3.0, 8.0  # so far from the ground's colour (Lab) a hair, and a body
LARGEST = 3072  # points a side: a larger one could be more than a service takes
LONG = 10  # times half of ``thin`` a hair is long at least
DENSE = .5  # of a place may be thin things: whiskers have ground between them, and more is a head of hair
MOST = .04  # of a picture may be hairs: more is a ground with something in it


def make(job: Job) -> dict:
    from PIL import Image

    thin = float(job.parameters.get("thin", THIN))
    if not 0 < thin < .1:
        raise NotMade(f"thin is {thin:g}, a share of the picture's longer side: .005 as a rule")
    with Image.open(job.input("picture")) as im:
        im = im.convert("RGBA")
        im.thumbnail((LARGEST, LARGEST))
        picture = np.asarray(im)
    picture = np.round(picture[..., :3] * (much := picture[..., 3:] / 255) + 204 * (1 - much)).astype("u1")
    try:
        new, share = without_hairs(picture, thin)
        said = f"{share:.2%} of the picture were hairs that stood off it, and have the ground's colour now"
    except likeness.Unsure as e:
        new, said = picture, f"as it was: {e}"
    Image.fromarray(new).save(job.out / "shorn.png")
    return {"main": "shorn.png", "files": [{"path": "shorn.png", "role": "picture", "media_type": "image/png"}],
            "tools": {**{k: version(k) for k in ("numpy", "scipy", "pillow")}, "shorn": said}}


def without_hairs(picture: np.ndarray, thin: float = THIN) -> tuple[np.ndarray, float]:
    """The picture without what is thinner than ``thin`` and stands out of its ground; and how much of it that was."""
    from scipy.ndimage import binary_dilation, distance_transform_edt, find_objects, gaussian_filter, grey_opening, label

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
    body = _filled(_large(_opened(on, r)) | _large(_opened(~_opened(~on, r), 8 * r)))
    fine = (out - grey_opening(out, footprint=disc)) * ~body  # what is thin, over a soft shadow too
    dense = gaussian_filter((fine > FAINT / 2) * 1.0, 4 * r) / np.maximum(gaussian_filter(~body * 1.0, 4 * r), .05)
    if (mass := _large(dense * ~body > DENSE, 300 * r * r)).any():
        body |= distance_transform_edt(~mass) < 6 * r
    hair = (fine > FAINT) & ~body
    parts, _ = label(hair, np.ones((3, 3)))
    long = [max(i.stop - i.start for i in at) > LONG * r for at in find_objects(parts)]
    hair = np.array([False, *long])[parts]  # the end of a claw or of a horn is as thin, and short
    if (share := float(hair.mean())) > MOST:
        raise likeness.Unsure("its ground isn't plain")
    hair = binary_dilation(hair, iterations=2) & ~body
    free = ~(hair | binary_dilation(body, iterations=2)) * 1.0
    near = gaussian_filter(free, 2 * r)
    beside = np.stack([gaussian_filter((c[..., i] - flat[..., i]) * free, 2 * r) for i in range(3)], -1) / (near + .02)[..., None] + flat
    much = np.where(body, 0, gaussian_filter(hair * 1.0, .7))[..., None]
    much = np.where(hair[..., None], 1, much)
    return np.where(much > 0, np.round(255 * rgb(c + (beside - c) * much)), picture).astype("u1"), share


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
