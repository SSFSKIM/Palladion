"""`P.Painting`: a painting whose space the camera travels through (C2, docs/doperpowers/specs/2026-12-28-c2-into-a-painting.md).

A picture made in perspective says of each of its places in which direction its painter saw it. Laid on the surfaces that are seen there it is a set.
What is here is the picture itself: it is cut along drawn outlines, each part a shape that shows the picture where it is painted, and what stands before
the rest is taken out of it, by what is painted behind. Where the surfaces are is `P.Ground`'s (palladion/ground.py), and that a drawing is laid on one as
its painter saw it, `x.at_distance(on=wall)`, is the layers' (mobject/planes.py).

**At an outline a pixel of a painting is a mixture**, C = a F + (1 - a) B in light, of a thing and of what is behind it. Laid back where they were, the
thing (F, a) and the rest give C again, whatever was found for a and F (`taken`); how well they are found is seen as they part."""

from __future__ import annotations

import weakref

import numpy as np

from palladion.ground import Ground
from palladion.ir.schema_fb import PathVerb
from palladion.mobject import planes
from palladion.mobject.handle import Mobject
from palladion.mobject.svg import cubics
from palladion.mobject.values import is_expr
from palladion.mobject.vmobject import VMobject
from palladion.paint.images import ImagePaint

__all__ = ["Painting"]

#: How much farther a surface is cut than its outline, in units, where it goes on behind another: two pixels of 1080 lines, so that no line shows between them.
OVER = .015
#: And where it would lie before the other, as at the outer corner of a house: a fifth of such a pixel.
UNDER = .0015
#: How far from an outline, in pixels of the painting, the edge of a thing is looked for.
BAND = 3
_GROUND = "say where its painter stood, `P.Painting(picture, horizon=.8, below=1.6)`: how high its horizon is drawn, and how far the eye was over the ground"


def _light(v: np.ndarray) -> np.ndarray:
    return np.where(v <= .04045, v / 12.92, ((v + .055) / 1.055) ** 2.4)


def _code(v: np.ndarray) -> np.ndarray:
    v = np.clip(v, 0, 1)
    return np.where(v <= .0031308, v * 12.92, 1.055 * v ** (1 / 2.4) - .055)


def _bytes(v: np.ndarray) -> np.ndarray:
    return np.rint(np.clip(v, 0, 1) * 255).astype(np.uint8)


# -- the pixels ----------------------------------------------------------------------------------------------------------------
def taken(shown: np.ndarray, behind: np.ndarray, cover: np.ndarray, band: int = BAND) -> tuple[np.ndarray, np.ndarray]:
    """What a thing is by itself that covers `cover` of the pixels `shown`, before `behind`, colours in 0 to 1 as encoded: its colours with how opaque it is,
    and the rest without it. Laid on one another in light they are `shown`.

    An outline is seldom drawn to the pixel. Near it a pixel counts to the thing as far as it has gone from the colour behind to the thing's own there, which
    is that of the solid pixels beside it, where the two are to be told apart. What then is left over goes to the thing where that has most of the pixel, and
    to the rest where it hasn't, so that nothing is divided by a small share. Where that would leave the rest another colour than is behind, the thing has more
    of the pixel: as much as it takes for a colour that there is. (Most programs mix an edge as encoded: half black over white is 128, which as light is a fifth
    and not a half.)"""
    from scipy import ndimage

    solid = ndimage.minimum_filter(cover, 2 * band + 1) > .999 if band else cover > .999
    if solid.any():
        near = (ndimage.maximum_filter(cover, 2 * band + 1) > .001 if band else cover > 0) & ~solid
    else:  # a hair: nothing in it is solid
        solid = cover > .95
        near = (cover > 0) & ~solid
    a, C, B = np.where(solid, 1.0, np.where(near, cover, 0.0)), _light(shown), _light(behind)

    def about(size: float) -> tuple:
        return np.stack([ndimage.gaussian_filter(shown[..., k] * solid, size) for k in range(3)], -1), ndimage.gaussian_filter(solid.astype(float), size)

    (own, weight), (wide, more) = about(max(band, 1) * .8), about(max(band, 1) * 2.5)
    own, weight = own + 1e-3 * wide, weight + 1e-3 * more
    known = near & (weight > 1e-9)
    own = np.where(known[..., None], own / np.maximum(weight, 1e-12)[..., None], shown)
    sure = np.clip((np.sqrt(np.sum((own - behind) ** 2, -1)) - .06) / .12, 0, 1)
    own = np.where(near[..., None], _light(own), C)
    if band:
        apart = own - B
        went = np.clip(np.sum((C - B) * apart, -1) / np.maximum(np.sum(apart ** 2, -1), 1e-9), 0, 1)
        went = went * np.clip(went / .05 - .4, 0, 1)  # what is behind is seldom painted alike to the last
        a = np.where(known, a + (went - a) * sure * sure * (3 - 2 * sure), a)

    def split(a: np.ndarray, least: float) -> tuple:
        """The thing's colour and the rest, for its share `a`: between `own` with what that leaves, and `behind` with what that asks of the thing."""
        s = a[..., None]
        F, R = (C - (1 - s) * B) / np.maximum(s, 1e-12), (C - s * own) / np.maximum(1 - s, 1e-6)
        w = np.maximum(s * s / (s * s + (1 - s) * (1 - s)), least)
        # No colour is darker than black or brighter than white: as much more of the first as brings the rest to one.
        out = np.where(R < 0, -R / np.maximum(B - R, 1e-9), np.where(R > 1, (R - 1) / np.maximum(R - B, 1e-9), 0.0)).max(-1, keepdims=True)
        w = np.clip(np.maximum(w, out), 0, 1)
        mine = np.where(s > 0, own + w * (F - own), own)
        held = np.clip(mine, 0, 1)
        left = np.where(s > 0, s * (1 - w) / np.maximum(1 - s, 1e-6) * (F - own), C - B) + s * (mine - held) / np.maximum(1 - s, 1e-6)
        return held, np.clip(B + left, 0, 1)

    F, rest = split(a, 0.0)
    odd = near & (np.abs(_code(rest) - behind).max(-1) > .03)
    least = np.max(np.maximum(1 - C / np.maximum(B, 1e-6), 1 - (1 - C) / np.maximum(1 - B, 1e-6)), -1)
    a = np.where(odd, np.clip(np.maximum(a, least), 0, 1), a)
    F, rest = (np.where(odd[..., None], new, was) for new, was in zip(split(a, 1.0), (F, rest)))
    return np.dstack([_code(F), a]), _code(rest)


# -- the painting --------------------------------------------------------------------------------------------------------------
class Painting:
    """A painting that the camera travels into: a picture file beside the script, an array, or a drawing of shapes, made in perspective.

    `street = P.Painting("street.png", horizon=(.4, .8), below=1.6, behind="street_empty.png")`. It lies in the middle of the frame, 8 units high, or as
    `height=`, `width=` and `at=` say. `horizon` is where level lines that go straight away from us meet, `below` how far its painter's eye was over the
    ground, which says how large all of it is. `eye` is how far before the picture that eye was, in the picture's units, 10 unless you say, or the two places
    of the horizon where the sides of a house go: more makes everything deeper.

    `scene.camera.stand_where_painted(street)` first. Then each surface is cut along its outline, corners or a shape in the scene's places, and laid where it is:

        ground = street.ground
        road = street.cut([(-7.2, -4), (7.2, -4), (.6, .5), (0, .5)]).at_distance(on=ground)
        wall = street.cut(house).at_distance(on=ground.wall((-3.1, -2.4), to=(-.6, .1)))
        cart = street.take_out(outline).stand_on(ground)
        sky = street.cut(above).at_distance(on=ground.backdrop())

    `take_out` lifts out what stands before the rest: where it was, everything that is cut shows `behind=`, the same painting without it, which is another picture
    as large, or a `P.Painting` from which more is taken. A thing that has more than one side is cut again, `house.cut(front)`.

    A drawing whose parts are whole shapes needs none of this: give each part its surface."""

    def __init__(self, picture, *, horizon=None, below=None, eye=None, height=None, width=None, at=(0, 0), behind=None):
        self.art = picture if isinstance(picture, Mobject) else None
        self.ground = None
        if horizon is not None or below is not None or eye is not None:
            if horizon is None or below is None:
                raise ValueError(f"P.Painting: {_GROUND}")
            self.ground = Ground(below=below, horizon=horizon, eye=eye)
        self.behind, self._fronts, self._cuts = None, [], weakref.WeakSet()  # those that have it behind them; and its parts
        if self.art is not None:
            if behind is not None or height is not None or width is not None or tuple(at)[:2] != (0, 0):
                raise ValueError("P.Painting(drawing): a drawing is as large as it is and lies where it does, and what is behind its parts is drawn there: "
                                 "no height=, width=, at= or behind=")
            return
        self.paint = ImagePaint(picture, height=1)
        high, wide = self.paint.pixels.shape[:2]
        if height is not None and width is not None:
            raise ValueError("P.Painting: height= or width=, for a painting keeps its proportions")
        self.height = float(8 if height is None and width is None else height if width is None else width * high / wide)
        self.width, self.middle = self.height * wide / high, tuple(map(float, tuple(at)[:2]))
        if not self.height > 0:
            raise ValueError(f"P.Painting: a painting is larger than 0, not {self.height:g} high")
        self.shown = np.array(self.paint.pixels)
        #: What is cut out of it: the picture, with what is behind where something was taken out. Every cut shows this very array.
        self.rest = self.shown.copy()
        self._went, self._left = np.zeros((high, wide), bool), None  # where something was taken out, and what its edges left there, in light
        if behind is not None:
            self.behind = behind = behind if isinstance(behind, Painting) else Painting(behind, height=self.height, at=self.middle)
            if behind.art is not None or behind.rest.shape != self.rest.shape:
                there = "a drawing" if behind.art is not None else f"{behind.rest.shape[1]} by {behind.rest.shape[0]}"
                raise ValueError(f"P.Painting(behind=...): the same painting without what is taken out of it, as large to the pixel: this one is {wide} by {high}, that is {there}")
            if behind.ground is None:
                behind.ground = self.ground
            behind._fronts.append(self)

    def __repr__(self) -> str:
        return f"P.Painting({self.art if self.art is not None else self.paint.name!r})"

    def __deepcopy__(self, memo) -> Painting:  # a copy of a part is a part of the same
        return self

    def at_pixel(self, x: float, y: float) -> tuple[float, float]:
        """Where a pixel of the picture is in the scene: `x` to the right and `y` down from its upper left corner."""
        self._is_picture("at_pixel(x, y)")
        high, wide = self.shown.shape[:2]
        return self.middle[0] + (x / wide - .5) * self.width, self.middle[1] + (.5 - y / high) * self.height

    def _is_picture(self, word: str) -> None:
        if self.art is not None:
            raise ValueError(f"{self!r}.{word}: it is a drawing and has no pixels. Its parts are its own shapes, `art[\"cart\"].stand_on(ground)`")

    def cut(self, outline=None, over: float = OVER) -> Mobject:
        """What is painted inside `outline`, a shape in the scene's places or its corners, `[(x, y), ...]`; all of it without one. Where a part goes on behind another it
        is cut `over` farther, so that no line shows between them."""
        if self.art is not None:
            from palladion.mobject.layer import Layer

            whole = self.art.copy()
            return whole if outline is None else Layer(whole, clip=_shape(outline))
        return self._piece((self.rest, self.middle, (self.width, self.height)), None if outline is None else self._inside(outline), over)

    def _piece(self, picture: tuple, lines: list[np.ndarray] | None, over: float, front: bool = False) -> Piece:
        """A shape that shows `picture`: pixels, where their middle is and how large they are. `front`: it was taken out, and goes `over` farther all round."""
        pixels, middle, (width, height) = picture
        paint = ImagePaint(np.zeros((1, 1, 4), np.uint8), width=width, height=height, at=(*middle, 0), spread="pad")
        paint.pixels, paint.name, paint.ratio = pixels, self.paint.name, width / height
        if lines is None:
            lines, over = [self._frame()], 0.0
        return Piece(self, picture, lines, paint, over, front)

    def _frame(self) -> np.ndarray:
        (x, y), w, h = self.middle, self.width / 2, self.height / 2
        return np.array([(x - w, y - h), (x + w, y - h), (x + w, y + h), (x - w, y + h)])

    def _inside(self, outline) -> list[np.ndarray]:
        """The lines of an outline as far as the painting goes: past its edge nothing is painted."""
        if not (lines := _lines(_shape(outline, self._frame()))):
            raise ValueError(f"{self!r}.cut(...): that lies outside the painting")
        return lines

    def take_out(self, outline, edge: int = BAND) -> Piece:
        """Lifts out what stands inside `outline` before all the rest, and gives it: `cart.stand_on(street.ground)`. Where it was, all that is cut shows what is behind.

        Take what is nearest first: what was taken before hides what is taken after. `outline` is a shape or corners in the scene's places, or a picture as large as the
        painting, light where the thing is. It needn't be right to the pixel: within `edge` pixels of it the thing's own edge is found, by its colours and those behind it.
        0 takes the outline as it is, for one whose edge is soft or hair-thin."""
        self._is_picture("take_out(...)")
        if self.behind is None:
            raise ValueError(f"{self!r}.take_out(...): nothing is painted behind it, and the camera will see there. Give the same painting without what is taken out, "
                             "`P.Painting(picture, behind=\"empty.png\")`")
        high, wide = self.rest.shape[:2]
        if isinstance(outline, Mobject) or isinstance(outline, (list, tuple, np.ndarray)) and np.ndim(outline) == 2 and np.shape(outline)[1] in (2, 3):
            shape = _shape(outline)
            lines, frame = _lines(shape), self._frame()
            cover = _covered([(shape.node.verbs, shape.node.points)], (*frame[0], *frame[2]), (high, wide))
        else:
            lines, mask = None, ImagePaint(outline).pixels
            if mask.shape[:2] != (high, wide):
                raise ValueError(f"take_out(picture): light where the thing is, and as large as the painting to the pixel: that is {wide} by {high}, this {mask.shape[1]} by {mask.shape[0]}")
            cover = np.rint(mask[..., :3].astype(float) @ (.2126, .7152, .0722)) / 255 * (mask[..., 3] / 255)
        cover = _closed(cover)
        rows, cols = (np.flatnonzero((cover > .002).any(k)) for k in (1, 0))
        if not len(rows):
            raise ValueError(f"{self!r}.take_out(...): that lies outside the painting")
        about = slice(max(rows[0] - edge - 8, 0), min(rows[-1] + edge + 9, high)), slice(max(cols[0] - edge - 8, 0), min(cols[-1] + edge + 9, wide))
        went, back = self._went[about], self.behind.shown[about]
        now = np.where(went[..., None], back, self.shown[about])
        thing, rest = taken(now[..., :3] / 255, back[..., :3] / 255, cover[about], edge)
        own = _bytes(thing)
        own[..., 3] = np.rint(thing[..., 3] * now[..., 3])
        if self._left is None:
            self._left = np.zeros((high, wide, 3), np.float16)
        its = thing[..., 3] > 0
        self._left[about][its] = np.where((went | (thing[..., 3] >= 1))[..., None], 0, _light(rest) - _light(back[..., :3] / 255))[its]
        went |= its
        self._told()
        if lines is None:
            lines = [np.stack(self.at_pixel(q[:, 0] + about[1].start, q[:, 1] + about[0].start), 1) for q in _around(cover[about])]
            if not lines:
                raise ValueError(f"{self!r}.take_out(picture): nowhere is that more than half light")
        (x, y), (X, Y) = self.at_pixel(about[1].start, about[0].stop), self.at_pixel(about[1].stop, about[0].start)
        # Its own edge is in its pixels, and the shape goes past that.
        return self._piece((own, ((x + X) / 2, (y + Y) / 2), (X - x, Y - y)), lines, (edge + 1.5) * self.height / high, True)

    def _gone(self) -> np.ndarray:
        return self._went if self.behind is None else self._went | self.behind._gone()

    def _told(self) -> None:
        """More was taken out of it, or of what is behind it: that is gone here too."""
        if self.behind is not None and (at := self._gone()).any():
            self.rest[at, :3] = _bytes(_code(_light(self.behind.rest[at, :3] / 255) + (0 if self._left is None else self._left[at])))
        for p in self._fronts:
            p._told()

    def _laid(self, part: Piece) -> None:
        """A part was given its place. Each part goes a little farther than its outline where another is before it, so that nothing shows between the two, a floor
        under a wall; and ends there where it would itself lie before the other, or nothing is."""
        family = self
        while family._fronts:
            family = family._fronts[0]
        parts = []
        while family is not None:
            parts += [(p, ahead) for p in family._cuts if (ahead := p._ahead()) is not None]
            family = family.behind
        for p, ahead in parts:
            if p._over and not p._front and p._is_as_cut():
                lines = []
                for q in p._home:
                    past = (q + np.roll(q, -1, 0)) / 2 + _out(q) * p._over
                    behind, before = np.zeros((2, len(q)), bool)
                    for other, there in parts:
                        if other is not p:
                            holds, mine, its = other._holds(past), ahead(past), there(past)
                            behind |= holds & (mine > its * (1 - 1e-6))
                            before |= holds & (mine < its * (1 - 1e-6))
                    lines.append(_wider(q, np.where(behind & ~before, p._over, UNDER)))
                p._draw(lines)


def check(layers: list) -> None:
    """Refuses, as a film is compiled, what is no longer the painting from where it was painted: a part that lies before what was taken out in front of it, and one that is
    seen where its surface isn't."""
    from palladion.mobject.world import _refuse

    parts = [(p, ahead, x.site) for x in layers if isinstance(p := x.handle, Piece) and (ahead := p._ahead()) is not None]
    for p, ahead, site in parts:
        if (said := planes.of(p)) is None or said.how != "seen":
            continue
        past = [at for q in p._home for at in q[~np.isfinite(ahead(q)) & ~np.isfinite(ahead(_wider(q, np.full(len(q), -.02))))]]
        if past:
            _refuse(f"{p!r} is laid on {said.on!r}, which is not seen at ({past[0][0]:.3g}, {past[0][1]:.3g}): it is past its horizon there. Cut it short of that, or lay what is "
                    "farther on another surface, `sky.at_distance(on=ground.backdrop())`", site)
    for front, near, site in parts:
        if not front._front:
            continue
        low, high = np.min([q.min(0) for q in front._home], 0), np.max([q.max(0) for q in front._home], 0)
        grid = np.stack(np.meshgrid(*np.linspace(low, high, 26)[1:-1].T), -1).reshape(-1, 2)
        grid = grid[front._holds(grid)]
        for back, there, _ in parts:
            if back is front or not front._before(back):
                continue
            at = grid[back._holds(grid)]
            hidden = at[near(at) > there(at) * (1 + 1e-6)] if len(at) else at
            if len(hidden) > .02 * len(grid):
                it = hidden[len(hidden) // 2][None]
                _refuse(f"{front!r} was taken out from before {back!r}, and as they are laid it is behind that: {near(it)[0]:.3g} from the painter's eye against {there(it)[0]:.3g}, at "
                        f"({it[0, 0]:.3g}, {it[0, 1]:.3g}). From there it would be hidden. Lay it nearer, or that farther", site)


class Piece(VMobject):
    """A part of a painting: a shape that shows the painting where it was painted. `piece.cut(front)` is a part of it."""

    _within = None  # the part that it was cut from

    def __init__(self, of: Painting, picture: tuple, lines: list[np.ndarray], paint: ImagePaint, over: float, front: bool = False):
        super().__init__(fill_opacity=1, stroke_width=0)
        self._of_painting, self._picture, self._front = of, picture, front
        #: How far it goes past what it was said to be; and that, its outline.
        self._over, self._home = over, _runs(lines)
        if not self._home:
            raise ValueError("an outline without an inside, along which a painting is cut")
        self._draw(_lines(_grown(self._home, over)) if front else [_wider(q, np.full(len(q), over)) for q in self._home])
        self.set_fill(paint, 1)
        of._cuts.add(self)

    def __repr__(self) -> str:
        low, high = (f([f(q, 0) for q in self._home], 0) for f in (np.min, np.max))
        return f"<{'what was taken out' if self._front else 'the part'} of {self._of_painting!r} from ({low[0]:.3g}, {low[1]:.3g}) to ({high[0]:.3g}, {high[1]:.3g})>"

    def _draw(self, lines: list[np.ndarray]) -> None:
        points, breaks = cubics(_verbs(lines), np.concatenate(lines))
        self._paint_stays = True  # where it was painted
        try:
            self._set_points(points, breaks=breaks)
        finally:
            del self._paint_stays
        self._drawn = self.points

    def _is_as_cut(self) -> bool:
        """Whether it is where it was painted, and the film doesn't hold it yet."""
        now = np.asarray(self.points)
        return "_taken_by" not in vars(self) and now.dtype != object and now.shape == self._drawn.shape and np.allclose(now, self._drawn, atol=1e-6)

    def cut(self, outline, over: float = OVER) -> Piece:
        """What of it is inside `outline`: one side of a house that was taken out, to be laid on a wall of its own."""
        out = self._of_painting._piece(self._picture, self._of_painting._inside(outline), over)
        out._within = self
        return out

    def _before(self, back: Piece) -> bool:
        """Whether it was taken out of the painting that `back` was cut from, or of one that has that behind it."""
        of = self._of_painting
        while back._within is not None:
            back = back._within
        while of is not None:
            if back._of_painting is of:
                return of is not self._of_painting or not back._front
            of = of.behind
        return False

    def _holds(self, at: np.ndarray) -> np.ndarray:
        """Which of some places lie inside its outline."""
        ways = np.zeros(len(at), int)
        for q in self._home:
            for (x, y), (X, Y) in zip(q, np.roll(q, -1, 0)):
                if y != Y:
                    ways += np.where((at[:, 1] >= min(y, Y)) & (at[:, 1] < max(y, Y)) & (at[:, 0] < x + (at[:, 1] - y) / (Y - y) * (X - x)), 1 if Y > y else -1, 0)
        return ways != 0

    def _ahead(self):
        """How far from its painter's eye it is as it is laid, for places of the picture; None where that is not said, or it isn't laid."""
        if vars(self).get("_stands") is None or self._of_painting.ground is None:
            return None
        space, said = self._of_painting.ground.space(), planes.of(self)
        if said is None:
            far = self._distance.node.base("value")[0]
            return None if is_expr(far) else lambda at: np.full(len(at), float(far))
        if said.how not in ("seen", "stands") or said.at is not None or not isinstance(said.on, planes._Level) or not said.on.ground.ground.is_painted:
            return None
        plane, eye = said.on.ground.plane_of(space), space.eye
        side = np.sign(plane.faces(eye))

        def ahead(at: np.ndarray) -> np.ndarray:
            (a, b, c), x, y = plane.n, *np.asarray(at, float).T[:2]
            under = side * (c - eye.k * (a * (x - eye.x) + b * (y - eye.y)))
            with np.errstate(divide="ignore", invalid="ignore"):
                return np.where(under > 1e-9, 1 / eye.k + side * (a * x + b * y + plane.r) / under, np.inf)

        if said.how == "stands":
            far = float(ahead(np.array([said.foot]))[0])
            return lambda at: np.full(len(at), far)
        return ahead


# -- outlines ------------------------------------------------------------------------------------------------------------------
def _shape(outline, frame=None):
    """What an outline fills, of `frame` where that is given, in the scene's places: outer lines one way about and holes the other."""
    from palladion.client.vector import Path
    from palladion.geometry.polygram import Polygon
    from palladion.geometry.shapes import _Made, _one
    from palladion.mobject.typeset import measure_provider

    if not isinstance(outline, Mobject):
        corners = np.asarray(outline, float)
        if corners.ndim != 2 or len(corners) < 3 or corners.shape[1] not in (2, 3):
            raise ValueError(f"an outline is a closed shape, or three corners and more, [(x, y), ...], not {outline!r}")
        outline = Polygon(*(np.array([*c[:2], 0.0]) for c in corners))
    path = _one("the outline of a part of a painting", outline)
    if path is None:
        raise ValueError(f"{outline!r} has no inside, along which a painting is cut")
    made = _Made()
    of = [Path(path.verbs, path.points, path.even_odd)]
    if frame is not None:
        of.append(Path([PathVerb.MoveTo, *[PathVerb.LineTo] * 3, PathVerb.Close], np.array(frame, float)))
    made._draw(measure_provider().shape("union" if frame is None else "intersection", of).outline)
    return made


def _lines(shape) -> list[np.ndarray]:
    """The closed lines of a shape, its curves in short straight pieces."""
    from palladion.light.form import flattened

    return [q[:, :2] for q in flattened(shape.node.verbs, shape.node.points)]


def _grown(lines: list[np.ndarray], over: float):
    """What closed lines hold, so much larger all round."""
    from palladion.client.vector import Path
    from palladion.geometry.shapes import _Made
    from palladion.mobject.typeset import measure_provider

    made = _Made()
    made._draw(measure_provider().shape("outset", [Path(_verbs(lines), np.concatenate(lines))], distance=over).outline)
    return made


def _verbs(lines: list[np.ndarray]) -> np.ndarray:
    return np.array([v for q in lines for v in (PathVerb.MoveTo, *[PathVerb.LineTo] * (len(q) - 1), PathVerb.Close)], np.uint8)


def _covered(outlines, box, size) -> np.ndarray:
    from palladion.rig.light import covered

    return covered(outlines, box, size)


def _closed(cover: np.ndarray) -> np.ndarray:
    """It without slits thinner than two pixels, as two outlines leave that were drawn to one line."""
    from scipy import ndimage

    return np.maximum(cover, ndimage.grey_closing(cover, 3))


def _around(cover: np.ndarray) -> list[np.ndarray]:
    """The lines round what is more than half covered, in pixels, rows downward: outer ones one way about and holes the other."""
    from palladion.morph.as_one.contour import _needed
    from palladion.morph.laid.outline import lines

    return [q[_needed(q, .6, 1e9)] + .5 for q in lines(cover) if len(q) > 6 and abs(_area(q)) > 12]


def _runs(lines: list[np.ndarray], step: float = .06) -> list[np.ndarray]:
    """Closed lines with places no farther apart than `step`, so that each stretch may end as it lies there. The outer ones keep what they hold to their left."""
    out = []
    for q in lines:
        q = q[np.linalg.norm(q - np.roll(q, 1, 0), axis=1) > 1e-7]
        if len(q) > 2:
            b = np.roll(q, -1, 0)
            n = np.minimum(np.ceil(np.linalg.norm(b - q, axis=1) / step), 400).astype(int)
            out.append(np.concatenate([p + (r - p) * np.arange(k)[:, None] / k for p, r, k in zip(q, b, n)]))
    return [q[::-1] for q in out] if sum(map(_area, out)) < 0 else out


def _area(q: np.ndarray) -> float:
    r = np.roll(q, -1, 0)
    return .5 * float(np.sum(q[:, 0] * r[:, 1] - r[:, 0] * q[:, 1]))


def _out(q: np.ndarray) -> np.ndarray:
    """The way out over each side of a closed line, from a place of it to the next."""
    d = np.roll(q, -1, 0) - q
    return np.stack([d[:, 1], -d[:, 0]], 1) / np.linalg.norm(d, axis=1)[:, None]


def _wider(q: np.ndarray, over: np.ndarray) -> np.ndarray:
    """A closed line each of whose sides went out by `over`."""
    n, o = _out(q), over
    m, p = np.roll(n, 1, 0), np.roll(o, 1)
    turn = m[:, 0] * n[:, 1] - m[:, 1] * n[:, 0]
    sharp = np.abs(turn) > .1
    det = np.where(sharp, turn, 1.0)
    met = np.stack([(p * n[:, 1] - o * m[:, 1]) / det, (o * m[:, 0] - p * n[:, 0]) / det], 1)
    far = 4 * np.maximum(np.abs(o), np.abs(p))
    met *= np.minimum(1, far / np.maximum(np.linalg.norm(met, axis=1), 1e-12))[:, None]  # a thin tip stays one
    return q + np.where(sharp[:, None], met, (n + m) / 2 * ((o + p) / 2)[:, None])
