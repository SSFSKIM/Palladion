"""The recipe ``portrait``: whether a picture of somebody from near is one, before a head is made of it. The picture goes on as the file that it was.

A drawer that is told of somebody's shoes draws them, small, at the collar or on a whole little figure, and the head made of that has a fifth of the points
that it could have. So the picture is held against the head cut out of the picture that was picked (``near``): the same face, large, on shoulders that leave
the picture at its lower edge, and below the chin nothing in a colour that the picked one hasn't got there."""

from __future__ import annotations

from importlib.metadata import version

import numpy as np
from PIL import Image

from .. import Job, NotMade
from ..colour import lab
from . import detect
from .plain import OVAL

# Measured on 18 pictures of ten people (2026-12-28). The ten good ones have .38 of the height, 1.9 faces, .032 and .006, and nobody is within .035 of another;
# of the eight bad ones four are whole small figures and four have trousers or boots on the chest, .11 and more.
SMALL = .30  # so much of the picture's height its face is at least, from chin to brow
SHOULDERS = 1.5  # so many faces wide it is at least where the picture ends
UNLIKE = .06  # so far the marks of two faces are apart, as a share of a face's size, where they are two people's
STRANGE = .04  # so much of what is under the chin may be of a colour that the picked picture hasn't got near there
LAB, REACH, LOW = 14.0, .20, .60  # that is: so far off in colour, looked for so far around, and so far down, in heights of the face


def make(job: Job) -> dict:
    source = job.input("picture").read_bytes()
    with Image.open(job.input("picture")) as a, Image.open(job.input("picked")) as b:
        kind = {"PNG": ("png", "image/png"), "JPEG": ("jpg", "image/jpeg")}.get(a.format)
        picture, picked = (np.asarray(im.convert("RGB")) for im in (a, b))
    why = fault(picture, picked)
    if why is not None and not job.parameters.get("as_it_is"):
        raise NotMade(f"it is no picture of the head and shoulders of the one who was picked: {why}", unfit="picture")
    name = f"portrait.{(kind or ('png',))[0]}"
    if kind:
        (job.out / name).write_bytes(source)
    else:
        Image.fromarray(picture).save(job.out / name)
    return {"main": name, "files": [{"path": name, "role": "picture", "media_type": (kind or ("", "image/png"))[1]}],
            "tools": {"face": "sha256:" + detect.FILES["face"].sha256, **{k: version(k) for k in ("ai-edge-litert", "pillow")}, "portrait": why or "it shows the head and shoulders of the one who was picked"}}


def fault(picture: np.ndarray, picked: np.ndarray) -> str | None:
    """What is wrong with a picture of a head, beside another of the same head."""
    its, was = detect.face(picture), detect.face(picked)
    if its is None:
        return "no face is seen in it"
    high, wide = picture.shape[:2]
    middle, top, chin, across = _at(its)
    if chin - top < SMALL * high:
        return f"the face is {(chin - top) / high:.0%} of the picture's height"
    what = detect.stuffs(picture, (wide / 2, high / 2), max(high, wide))[0].argmax(-1)
    n = len(what)
    end = int(n / 2 + n / 2 * high / max(high, wide))  # the picture's lower edge in that square
    if (what[max(end - 6, 0):max(end - 1, 1)] != 0).mean() * max(high, wide) < SHOULDERS * across:
        return "it isn't cut off at the chest, and shows a whole small figure"
    if was is None:
        return None
    if (far := _apart(its, was)) > UNLIKE:
        return f"its face is another one, {far:.0%} off in its proportions"
    if (much := _strange(picture, its, picked, was)) > STRANGE:
        return f"{much:.0%} of what is under the chin has colours that the picked picture hasn't got there"
    return None


def _at(marks: np.ndarray) -> tuple[float, float, float, float]:
    """The middle of a face, its brow, its chin and how wide it is, in its picture's points."""
    low, high = marks[OVAL, :2].min(0), marks[OVAL, :2].max(0)
    return (low[0] + high[0]) / 2, low[1], high[1], high[0] - low[0]


def _apart(a: np.ndarray, b: np.ndarray) -> float:
    """How far the marks of two faces are apart when the one is laid over the other, turned and sized."""
    def alone(m):
        p = m[:468, :2] - m[:468, :2].mean(0)
        return p / np.sqrt((p ** 2).sum(1).mean())

    a, b = alone(a), alone(b)
    u, s, v = np.linalg.svd(a.T @ b)
    return float(np.sqrt((((a @ (u @ v)) * s.sum() / len(a) - b) ** 2).sum(1).mean()))


def _chest(picture: np.ndarray, marks: np.ndarray, down: float, n: int = 96) -> tuple[np.ndarray, np.ndarray]:
    """What a picture has under the chin: its colours, and where they are in heights of the face."""
    from scipy.ndimage import gaussian_filter

    middle, top, chin, _ = _at(marks)
    tall = chin - top
    y, x = (np.mgrid[:int(n * down), :2 * n] + .5) / n
    x -= 1
    i, j = np.floor(chin + tall * (.03 + y)).astype(int), np.floor(middle + tall * x).astype(int)
    ok = (i >= 0) & (i < picture.shape[0]) & (j >= 0) & (j < picture.shape[1])
    soft = gaussian_filter(picture.astype(np.float32), (1.5 * tall / n, 1.5 * tall / n, 0)) / 255
    return lab(soft[i[ok], j[ok]]) * (.5, 1, 1), np.stack([x[ok], y[ok]], 1)


def _strange(a: np.ndarray, of_a: np.ndarray, b: np.ndarray, of_b: np.ndarray) -> float:
    """How much of what is under the chin in ``a`` is in a colour that ``b`` has nowhere near that place."""
    from scipy.spatial import cKDTree

    (c, at), (d, by) = _chest(a, of_a, LOW), _chest(b, of_b, LOW + REACH)
    if not len(d):
        return 0.0
    seen = at[:, 1] < by[:, 1].max() - .02
    if not seen.any():
        return 0.0
    of = lambda c, at: np.concatenate([c, at * LAB / REACH], 1)  # noqa: E731
    return float((cKDTree(of(d, by)).query(of(c[seen], at[seen]))[0] > LAB).mean())
