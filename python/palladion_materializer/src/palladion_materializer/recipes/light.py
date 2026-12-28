"""The light taken out of a picture of a thing, so that what is laid on a solid is the thing's own colour and a film's lamps light it alone.

A model that has learnt it (``card/models.py``, ``light_out``) gives the same picture without light, point on point. It is right about what is of one colour and
what only shines or lies in shade there, and wrong about three things: how light and of which hue a matter is on the whole (dark enamel comes out black), what
is coloured and shines (the blue iris of an eye is gone), and what is finer than any mesh (between strands of moss it is dark in every light). These the picked
picture says. Its light is taken for as white as the ground behind the thing where that is light and nearly grey, as our own sentences ask for
(``palladion.assets.chains``), and for white where it isn't."""

from __future__ import annotations

import numpy as np

from .colour import lab, linear, rgb, step, table, through, tones

FINE = 4  # points: what is finer is relief that no mesh has
SHARE = .7  # of that relief stays: a mesh has some of it
PALE = .5  # of the white in a colour that comes back
DARK = 20, 50  # how light what a thing mirrors no longer changes much
VEILED = .6  # so much of what is smooth mirrors the room, and shows its own colour elsewhere
TELLS = (30, 45), (12, 25)  # how light a ground must be to say how white the light is, and how colourful it may be
SAME = .7  # so far they show one thing in one place (the right ones .75 to .96, one that lies 8 points beside .5 to .77, of another thing .6 at most)
TAKEN = "light and shade of {:.0f} in the mean and {:.0f} at most were taken out of the picture first"
LEFT = "its light and shade stay in it: the picture without light shows something else (the same to {:.2f} of 1)"
_LUMINANCE = np.array([.2126, .7152, .0722])


def _soft(v: np.ndarray, wide: float) -> np.ndarray:
    from scipy.ndimage import gaussian_filter

    return gaussian_filter(v, (wide, wide, 0)[:v.ndim])


def _free(c: np.ndarray) -> np.ndarray:
    """Colours without the white in them, which light that is mirrored adds."""
    return c - c.min(-1, keepdims=True)


def same(picture: np.ndarray, own: np.ndarray, its: np.ndarray) -> float:
    """How far the two show the same thing in the same places, 1 at most: whether where one has an edge the other has it, too. Lab, (h, w, 3)."""
    if not its.any():
        return 0.0
    a, b = (np.linalg.norm(np.stack(np.gradient(_soft(v, 1.5), axis=(0, 1)), -1), axis=(2, 3))[its] for v in (picture, own))
    a, b = np.minimum(a, 4 * a.mean()), np.minimum(b, 4 * b.mean())
    return float((a * b).sum() / np.sqrt((a * a).sum() * (b * b).sum() + 1e-9))


def much(picture: np.ndarray, new: np.ndarray, its: np.ndarray) -> tuple[float, float]:
    """How much light and shade was taken out, in the mean and at most (but for a hundredth), black to white being 100."""
    off = np.abs(_soft((picture - new)[..., 0], 4)[its])
    return float(off.mean()), float(np.percentile(off, 99))


def out_of(picture: np.ndarray, own: np.ndarray, its: np.ndarray, smooth: np.ndarray, ground: np.ndarray) -> np.ndarray:
    """``picture`` as ``own``, the same without light, has it. Both, and what comes back, are Lab, (h, w, 3). ``its``: which points are the thing's;
    ``smooth``: how much each mirrors, 0 to 1; ``ground``: the colour behind the thing, Lab."""
    c, flat = linear(rgb(picture)), linear(rgb(through(_led(own[its], picture[its], smooth[its]), rgb(own))))
    white = linear(rgb(ground))
    white = 1 + (white / max(white.mean(), 1e-3) - 1) * step(ground[0], *TELLS[0]) * (1 - step(np.hypot(*ground[1:]), *TELLS[1]))
    # What is more colourful than all light on its own colour makes it is of that colour.
    seen, left = _soft(c, .7), _free(_soft(flat, .7) / white)
    more = _free(seen / white)
    more = np.maximum(more - np.clip((more * left).sum(-1) / ((left * left).sum(-1) + 1e-6), 0, 2)[..., None] * left, 0)
    much = _soft(step(np.linalg.norm(more, axis=-1) / (seen.max(-1) + .01), .12, .4), 1)
    pale = np.maximum((seen / white).min(-1) - (_soft(flat, .7) / white).min(-1), 0)[..., None] * white  # some of the white there is its own, too
    flat = flat + (_soft(more, .7) + PALE * pale) * much[..., None]
    # And what lies between its finest parts is dark in every light.
    off = np.log(c @ _LUMINANCE + .003) - np.log(flat @ _LUMINANCE + .003)
    off = np.clip(SHARE * (off - _soft(off, FINE)), -1.2, .7 * (1 - smooth))  # of what is smooth the light lines are glints
    flat = (flat + .003) * np.exp(off)[..., None] - .003
    flat = np.clip(flat, 0, 1)
    flat = lab(np.where(flat <= .0031308, 12.92 * flat, 1.055 * np.maximum(flat, 1e-9) ** (1 / 2.4) - .055))
    return np.where(np.isfinite(flat).all(-1, keepdims=True), flat, picture)


def _led(own: np.ndarray, seen: np.ndarray, smooth: np.ndarray) -> np.ndarray:
    """What leads its own colours to those that the picture has of each: in the middle of its light and shade; but what is dark and smooth is veiled by
    the room that it mirrors, and shows its own colour where that is the least."""
    middle, of = tones(own)
    often = np.bincount(of, minlength=len(middle))
    keep, by = np.flatnonzero(often > .0005 * len(own)), []
    for i in keep:
        b, veil = seen[of == i], VEILED * smooth[of == i].mean() * (1 - step(middle[i, 0], *DARK))
        x = np.median(b[b[:, 0] <= np.quantile(b[:, 0], 1 - veil)], 0)
        for _ in range(8 * (veil < .1)):  # what is many there, and not the middle between two
            w = (1 + ((b - x) ** 2).sum(1) / 14 ** 2) ** -2
            x = w @ b / w.sum()
        by.append(x - middle[i])
    return table(middle[keep], np.ones(len(keep)), np.array(by), 6, else_nearest=1)
