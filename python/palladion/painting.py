"""`P.Painting`: a painting whose space the camera travels through (C2, docs/doperpowers/specs/2026-12-28-c2-into-a-painting.md).

A picture made in perspective says of each of its places in which direction its painter saw it. Laid on the surfaces that are seen there it is a set.
What is here is the picture itself: it is cut along drawn outlines, each part a shape that shows the picture where it is painted, and what stands before
the rest is taken out of it, by what is painted behind. Where the surfaces are is `P.Ground`'s (palladion/ground.py), and that a drawing is laid on one as
its painter saw it, `x.at_distance(on=wall)`, is the layers' (mobject/planes.py).

**At an outline a pixel of a painting is a mixture**, C = a F + (1 - a) B in light, of a thing and of what is behind it. Laid back where they were, the
thing (F, a) and the rest give C again, whatever was found for a and F (`taken`); how well they are found is seen as they part.

**Nothing is worked out as the author says it.** A `Painting` stays the picture that it was given. `cut` and `take_out` write down what was said, `behind=` who
is behind whom, and a part has its place and its shape from its outline alone. Which colours a thing has, how much of each pixel, and what is left, is found
once for all that was said (`_solved`), from the nearest painting to the farthest, so that no order of the script's lines says another film. A look before the
end, for a colour that is faded, finds the same for what was said so far.

**A painting and those behind it are one stack**, the nearest first, and what shows is the nearest. `rest` begins as that. A thing of the first level is
taken from it, and where it was there is what it leaves over at its edge and what is painted behind it; the next level's things are taken from that, and so on.
Each has its whole share of what is there to be seen, so all of them laid back on what is left, the farthest first, are the nearest painting. Every cut of
any painting of the stack shows that one `rest`.

**What a part holds** is said by one thing, `Piece._holds`: the pixels of which it has a share, inside the part that it was cut from. The shape that shows
it goes round those, and what is told of a part (which one is hidden, where another goes on behind it) is told by them. Of a thing that was taken out these are
at first all pixels near enough to its outline, and once it is found those that are its."""

from __future__ import annotations

import weakref
from dataclasses import dataclass, field
from hashlib import blake2b

import numpy as np

from palladion.core.pictures import Later
from palladion.expr import call_site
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
#: And where it would lie before the other, as at the outer corner of a house: half of such a pixel, the least that leaves none between them half covered by each.
UNDER = .004
#: And where nothing is beside it, and what is painted past it would show against what is far behind.
ALONE = .0015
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

    gaps = np.zeros(cover.shape, bool)
    if band:  # a slit thinner than two pixels is what two outlines leave that were drawn to one line, or a gap that is painted: its colours say which
        whole = np.maximum(cover, ndimage.grey_closing(cover, 3))
        cover, gaps = whole, whole > cover + .02
    solid = (ndimage.minimum_filter(cover, 2 * band + 1) > .999 if band else cover > .999) & ~gaps
    if solid.any():
        near = (ndimage.maximum_filter(cover, 2 * band + 1) > .001 if band else cover > 0) & ~solid
    else:  # a hair: nothing in it is solid
        solid = (cover > .95) & ~gaps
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

    a = np.rint(a * 255) / 255  # as it is kept
    F, rest = split(a, 0.0)
    odd = near & (np.abs(_code(rest) - behind).max(-1) > .03)
    least = np.max(np.maximum(1 - C / np.maximum(B, 1e-6), 1 - (1 - C) / np.maximum(1 - B, 1e-6)), -1)
    a = np.where(odd, np.ceil(np.clip(np.maximum(a, least), 0, 1) * 255 - 1e-6) / 255, a)
    F, rest = (np.where(odd[..., None], new, was) for new, was in zip(split(a, 1.0), (F, rest)))
    return np.dstack([_code(F), a]), _code(rest)


@dataclass(eq=False)
class _Thing:
    """Something that is taken out: how much of each pixel its outline says it has, in the window `about` of the painting, `edge` pixels within which its own is
    looked for, and the line that said it."""

    of: Painting
    about: tuple
    cover: np.ndarray
    edge: int
    site: tuple
    #: Where it may have a share of a pixel.
    near: np.ndarray = field(init=False)

    def __post_init__(self) -> None:
        from scipy import ndimage

        self.near = ndimage.maximum_filter(self.cover, 2 * self.edge + 1) > .001 if self.edge else self.cover > .001

    def goes(self) -> tuple:
        """Where it comes among those of its painting: what stands lower in the picture is nearer, and has the pixels that two are said to have."""
        (rows, cols), its = self.about, np.nonzero(self.cover > .5 * self.cover.max())
        return -(rows.start + int(its[0].max())), cols.start + int(its[1].min()), -float(self.cover.sum()), self.edge, blake2b(self.cover.tobytes()).digest()


@dataclass
class _Solved:
    """What there is of a stack of paintings by all that was taken out of it: what is left, the pixels of each thing by its id, and what cannot be: the words and
    the line."""

    rest: np.ndarray
    things: dict
    refused: list


def _solve(stack: list[Painting]) -> _Solved:
    rest, things, refused = stack[0].picture.copy(), {}, []
    for level, painting in enumerate(stack):
        went, left = np.zeros(rest.shape[:2], bool), []
        for t in sorted(painting._things, key=_Thing.goes):
            now, back = rest[t.about][..., :3], painting.behind.picture[t.about][..., :3]
            thing, under = taken(now / 255, back / 255, t.cover, t.edge)
            own = things[id(t)] = _bytes(thing)
            own[went[t.about], 3] = 0  # which is nearer things'
            its, whole = own[..., 3] > 0, own[..., 3] == 255
            if not its.any():
                refused.append((f"{painting!r}.take_out(...): nothing of it is seen there: " + (
                    "what stands lower in the picture and was taken out too has all of it" if went[t.about][t.cover > .001].any() else "the painting shows what is behind it"), t.site))
                continue
            solid = its & (t.cover > .5)
            odd = (np.abs(now.astype(int) - painting.picture[t.about][..., :3]).max(-1) > 80) & solid
            if odd.sum() > .03 * max(solid.sum(), 1):
                y, x = (v[len(v) // 2] for v in np.nonzero(odd))
                at = painting.at_pixel(t.about[1].start + x, t.about[0].start + y)
                refused.append((f"{painting!r}.take_out(...): the painting before this one shows something else at ({at[0]:.3g}, {at[1]:.3g}). Take out what stands before it there as "
                                "well, or, if that is the same thing, paint it alike in both", t.site))
            went[t.about] |= its
            left.append((t.about, its, np.where(whole[..., None], back, _bytes(under))))
        for about, its, now in left:
            rest[about][its, :3] = now[its]
    for v in (rest, *things.values()):
        v.flags.writeable = False
    return _Solved(rest, things, refused)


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
    as large, or a `P.Painting` from which more is taken. In which order these lines are written makes no difference. A thing that has more than one side is cut again, `house.cut(front)`.

    A drawing whose parts are whole shapes needs none of this: give each part its surface."""

    def __init__(self, picture, *, horizon=None, below=None, eye=None, height=None, width=None, at=(0, 0), behind=None):
        self.art = picture if isinstance(picture, Mobject) else None
        self._ground = None
        if horizon is not None or below is not None or eye is not None:
            if horizon is None or below is None:
                raise ValueError(f"P.Painting: {_GROUND}")
            self._ground = Ground(below=below, horizon=horizon, eye=eye)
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
        size = None if height is None and width is None else float(height if width is None else width * high / wide)
        if size is not None and not size > 0:
            raise ValueError(f"P.Painting: a painting is larger than 0, not {size:g} high")
        #: How high it is and where its middle is, where that was said; and all that was taken out of it.
        self._said, self._things = None if size is None and tuple(at)[:2] == (0, 0) else (size or 8.0, tuple(map(float, tuple(at)[:2]))), []
        #: The picture as it was given.
        self.picture = np.array(self.paint.pixels)
        self.picture.flags.writeable = False
        self._known = None  # what `_solved` found last, and for what
        self._shows = Later(self.picture.shape, lambda: self.rest, self._refuse_unsolved, self.picture[::8, ::8])
        if behind is not None:
            behind = behind if isinstance(behind, Painting) else Painting(behind)
            self._check_behind(behind)
            self.behind = behind
            behind._fronts.append(self)
            self._laid()

    def _check_behind(self, behind: Painting) -> None:
        """Refuses what isn't the same painting without what stands in front: as large, where it is, and by the same eye."""
        (high, wide), word = self.picture.shape[:2], "P.Painting(behind=...)"
        if behind.art is not None or behind.picture.shape != self.picture.shape:
            there = "a drawing" if behind.art is not None else f"{behind.picture.shape[1]} by {behind.picture.shape[0]}"
            raise ValueError(f"{word}: the same painting without what is taken out of it, as large to the pixel: this one is {wide} by {high}, that is {there}")
        if behind._fronts:
            raise ValueError(f"{word}: {behind!r} is behind {behind._fronts[0]!r} already, and what is taken out of either is taken out of one picture. Give each painting one of its own")
        for it in (self, *behind._stack()):
            if (least := int(it.picture[..., 3].min())) < 255:
                raise ValueError(f"{word}: {it!r} is see-through in places ({least} of 255), and by its colours nobody can tell what is a thing's and what is behind it. Paint "
                                 "what is seen there into both, the sky too, and cut that off: `street.cut(sky)`")
        for it in behind._stack():
            if it._lies != self._lies and (it._said or it._cuts or it._things):
                (a, m), (b, n) = it._lies, self._lies
                raise ValueError(f"{word}: {it!r} is {a:g} high at ({m[0]:g}, {m[1]:g}), and the painting before it {b:g} high at ({n[0]:g}, {n[1]:g}). They are one picture: "
                                 "say height= and at= of the first alone")
        if (mine := self.ground) is not None and (its := behind.ground) is not None:
            if not np.allclose(*((*g.space().eye.stands, g.below) for g in (mine, its)), rtol=1e-6):
                raise ValueError(f"{word}: {behind!r} has another horizon=, below= or eye= than the painting before it. One eye saw both: say these of the first alone")

    @property
    def _lies(self) -> tuple[float, tuple]:
        """How high it is and where its middle is: as was said of it, or of the painting before it."""
        return self._said or (self._fronts[0]._lies if self._fronts else (8.0, (0.0, 0.0)))

    @property
    def height(self) -> float:
        return self._lies[0]

    @property
    def width(self) -> float:
        return self.height * self.picture.shape[1] / self.picture.shape[0]

    @property
    def middle(self) -> tuple[float, float]:
        return self._lies[1]

    @property
    def ground(self) -> Ground | None:
        """The ground that is seen in it, as was said of it or of another painting of its stack."""
        return next((it._ground for it in (self, *self._nearest()._stack()) if it._ground is not None), None)

    def _solved(self) -> _Solved:
        """What there is of its stack by all that was said so far."""
        stack = self._nearest()._stack()
        first, now = stack[0], (len(stack), *(len(it._things) for it in stack))
        if first._known is None or first._known[0] != now:
            first._known = now, _solve(stack)
        return first._known[1]

    @property
    def rest(self) -> np.ndarray:
        """What is left once all is taken out that was said: what every cut shows."""
        return self._solved().rest

    def _refuse_unsolved(self) -> None:
        from palladion.mobject.world import _refuse

        for message, site in self._solved().refused:
            _refuse(message, site)

    def _stack(self) -> list[Painting]:
        """It and all that is behind it, the nearest first."""
        out = [self]
        while out[-1].behind is not None:
            out.append(out[-1].behind)
        return out

    def _nearest(self) -> Painting:
        while self._fronts:
            self = self._fronts[0]
        return self

    def __repr__(self) -> str:
        return f"P.Painting({self.art if self.art is not None else self.paint.name!r})"

    def __deepcopy__(self, memo) -> Painting:  # a copy of a part is a part of the same
        return self

    def at_pixel(self, x: float, y: float) -> tuple[float, float]:
        """Where a pixel of the picture is in the scene: `x` to the right and `y` down from its upper left corner."""
        self._is_picture("at_pixel(x, y)")
        high, wide = self.picture.shape[:2]
        return self.middle[0] + (x / wide - .5) * self.width, self.middle[1] + (.5 - y / high) * self.height

    def _pixel(self, at: np.ndarray) -> tuple:
        """The rows and columns of places of the scene."""
        high, wide = self.picture.shape[:2]
        x, y = np.asarray(at, float).T[:2]
        return (np.floor((.5 - (y - self.middle[1]) / self.height) * high).astype(int), np.floor(((x - self.middle[0]) / self.width + .5) * wide).astype(int))

    def _places(self, about: tuple, its: np.ndarray) -> np.ndarray:
        """The middles of the pixels of a window that `its` marks."""
        y, x = np.nonzero(its)
        return np.stack(self.at_pixel(x + about[1].start + .5, y + about[0].start + .5), 1)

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
        return self._piece((self._shows, self.middle, (self.width, self.height)), None if outline is None else self._inside(outline, [self._frame()]), over)

    def _piece(self, picture: tuple, lines: list[np.ndarray] | None, over: float, within: Piece | None = None, thing: _Thing | None = None) -> Piece:
        """A shape that shows `picture`: pixels, where their middle is and how large they are."""
        pixels, middle, (width, height) = picture
        paint = ImagePaint(np.zeros((1, 1, 4), np.uint8), width=width, height=height, at=(*middle, 0), spread="pad")
        paint.pixels, paint.name, paint.ratio = pixels, self.paint.name, width / height
        if lines is None:
            lines, over = [self._frame()], 0.0
        return Piece(self, picture, lines, paint, over, within, thing)

    def _frame(self) -> np.ndarray:
        (x, y), w, h = self.middle, self.width / 2, self.height / 2
        return np.array([(x - w, y - h), (x + w, y - h), (x + w, y + h), (x - w, y + h)])

    def _inside(self, outline, within: list[np.ndarray]) -> list[np.ndarray]:
        """The lines of an outline as far as the painting goes, or a part of it: past its edge nothing is painted."""
        if not (lines := _lines(_shape(outline, within))):
            raise ValueError(f"{self!r}.cut(...): that lies outside {'the painting' if within[0].shape == (4, 2) and np.array_equal(within[0], self._frame()) else 'the part that it is cut from'}")
        return lines

    def take_out(self, outline, edge: int = BAND) -> Piece:
        """Lifts out what stands inside `outline` before all the rest, and gives it: `cart.stand_on(street.ground)`. Where it was, all that is cut shows what is behind.

        Of two things of one painting that are said to have a pixel, that has it which stands lower in the picture. Where one hid another, a painting behind this
        one shows the other whole, and that is taken out of it. `outline` is a shape or corners in the scene's places, or a picture as large as the painting, light
        where the thing is. It needn't be right to the pixel: within `edge` pixels of it the thing's own edge is found, by its colours and those behind it.
        0 takes the outline as it is, for one whose edge is soft or hair-thin."""
        self._is_picture("take_out(...)")
        if self.behind is None:
            raise ValueError(f"{self!r}.take_out(...): nothing is painted behind it, and the camera will see there. Give the same painting without what is taken out, "
                             "`P.Painting(picture, behind=\"empty.png\")`")
        high, wide = self.picture.shape[:2]
        if isinstance(outline, Mobject) or isinstance(outline, (list, tuple, np.ndarray)) and np.ndim(outline) == 2 and np.shape(outline)[1] in (2, 3):
            shape, frame = _shape(outline), self._frame()
            cover = _covered([(shape.node.verbs, shape.node.points)], (*frame[0], *frame[2]), (high, wide))
        else:
            mask = ImagePaint(outline).pixels
            if mask.shape[:2] != (high, wide):
                raise ValueError(f"take_out(picture): light where the thing is, and as large as the painting to the pixel: that is {wide} by {high}, this {mask.shape[1]} by {mask.shape[0]}")
            cover = np.rint(mask[..., :3].astype(float) @ (.2126, .7152, .0722)) / 255 * (mask[..., 3] / 255)
        rows, cols = (np.flatnonzero((cover > .002).any(k)) for k in (1, 0))
        if not len(rows):
            raise ValueError(f"{self!r}.take_out(...): that lies outside the painting")
        more = edge + 8
        about = slice(max(rows[0] - more, 0), min(rows[-1] + more + 1, high)), slice(max(cols[0] - more, 0), min(cols[-1] + more + 1, wide))
        thing = _Thing(self, about, cover[about], int(edge), call_site())
        (x, y), (X, Y) = self.at_pixel(about[1].start, about[0].stop), self.at_pixel(about[1].stop, about[0].start)
        lines = [np.stack(self.at_pixel(q[:, 0] + about[1].start, q[:, 1] + about[0].start), 1) for q in _round(thing.near)]
        corner, across = self._frame()[[0, 2]]
        if min((q - corner).min() for q in lines) < 0 or max((q - across).max() for q in lines) > 0:
            lines = _lines(_meet(lines, [self._frame()]))
        like = np.dstack([self.picture[about][..., :3], np.rint(255 * thing.cover).astype(np.uint8)])
        shows = Later((*thing.near.shape, 4), lambda: self._solved().things[id(thing)], self._refuse_unsolved, like)
        out = self._piece((shows, ((x + X) / 2, (y + Y) / 2), (X - x, Y - y)), lines, 0.0, None, thing)
        self._things.append(thing)
        return out

    def _laid(self) -> None:
        """A part was given its place, or the stack another painting. Each part goes a little farther than its outline where the one beside it is nearer, so that nothing shows between the two, a floor
        under a wall; and ends there where it would itself lie before that, or nothing is. What was taken out from before it is not beside it. Where a side of a
        thing has no other side beside it, it ends with the thing, whose edge is in its pixels, and leaves them whole."""
        parts = [(p, ahead) for it in self._nearest()._stack() for p in it._cuts if (ahead := p._ahead()) is not None]
        for p, ahead in parts:
            if p._over and p._is_as_cut():
                lines, root, thing = [], p._root(), p._root()._thing is not None
                rim = max(p._over, (BAND + 2) * p._of_painting.height / len(p._of_painting.picture)) if thing else ALONE
                for q in p._home:
                    past = (q + np.roll(q, -1, 0)) / 2 + _out(q) * p._over
                    beside = np.full(len(q), np.inf)
                    for other, there in parts:
                        if other is not p and (other._root() is root if thing else other._root()._thing is None):
                            beside = np.where(other._holds(past), np.minimum(beside, there(past)), beside)
                    lines.append(_wider(q, np.where(ahead(past) > beside * (1 - 1e-6), p._over, np.where(np.isfinite(beside), UNDER, rim))))
                p._draw(lines)


def check(layers: list) -> None:
    """Refuses, as a film is compiled, what is no longer the painting from where it was painted: a part that lies before what was taken out in front of it, and one that is
    seen where its surface isn't."""
    from palladion.mobject.world import _refuse

    for x in layers:
        if isinstance(p := x.handle, Piece):
            p._of_painting._refuse_unsolved()
    parts = [(p, ahead, x.site) for x in layers if isinstance(p := x.handle, Piece) and (ahead := p._ahead()) is not None]
    for p, ahead, site in parts:
        if (said := planes.of(p)) is None or said.how != "seen":
            continue
        if (thing := p._root()._thing) is None:
            past = [at for q in p._home for at in q[~np.isfinite(ahead(q)) & ~np.isfinite(ahead(_wider(q, np.full(len(q), -.02))))]]
        else:
            its = p._of_painting._places(thing.about, p._held(thing.about))
            past = its[~np.isfinite(ahead(its))]
        if len(past):
            _refuse(f"{p!r} is laid on {said.on!r}, which is not seen at ({past[0][0]:.3g}, {past[0][1]:.3g}): it is past its horizon there. Cut it short of that, or lay what is "
                    "farther on another surface, `sky.at_distance(on=ground.backdrop())`", site)
    for front, near, site in parts:
        if (thing := front._root()._thing) is None:
            continue
        holds = front._held(thing.about)
        steps = np.array([(0, 0), (OVER, 0), (-OVER, 0), (0, OVER), (0, -OVER)])  # where two planes meet, a seam's width of the one is behind the other
        for back, there, _ in parts:
            if back is front or not front._before(back) or _on_one(front, back):
                continue
            hidden = front._of_painting._places(thing.about, holds & back._held(thing.about))
            for d in steps:
                hidden = hidden[near(hidden + d) > there(hidden + d) * (1 + 1e-6)]
            if len(hidden) > 3:
                it = hidden[len(hidden) // 2][None]
                _refuse(f"{front!r} was taken out from before {back!r}, and as they are laid it is behind that: {near(it)[0]:.3g} from the painter's eye against {there(it)[0]:.3g}, at "
                        f"({it[0, 0]:.3g}, {it[0, 1]:.3g}). From there it would be hidden. Lay it nearer, or that farther", site)


def _on_one(front: Piece, back: Piece) -> bool:
    """Whether the one stands on what the other is laid on: a floor never cuts what stands there."""
    a, b = planes.of(front), planes.of(back)
    if a is None or b is None or a.how != "stands" or a.on is not b.on and not all(isinstance(v.on, planes._Level) for v in (a, b)):
        return False
    return a.on is b.on or np.allclose(*(v.on.ground.plane_of(front._of_painting.ground.space()).row for v in (a, b)), atol=1e-9)


class Piece(VMobject):
    """A part of a painting: a shape that shows the painting where it was painted. `piece.cut(front)` is a part of it."""

    def __init__(self, of: Painting, picture: tuple, lines: list[np.ndarray], paint: ImagePaint, over: float, within: Piece | None = None, thing: _Thing | None = None):
        super().__init__(fill_opacity=1, stroke_width=0)
        #: The part that it was cut from; and what was taken out, where it is that.
        self._of_painting, self._picture, self._within, self._thing = of, picture, within, thing
        #: How far it goes past what it was said to be; and that, its outline.
        self._over, self._home = over, _runs(lines)
        if not self._home:
            raise ValueError("an outline without an inside, along which a painting is cut")
        self._draw([_wider(q, np.full(len(q), over)) for q in self._home])
        self.set_fill(paint, 1)
        of._cuts.add(self)

    def __repr__(self) -> str:
        low, high = (f([f(q, 0) for q in self._home], 0) for f in (np.min, np.max))
        return f"<{'the part' if self._thing is None else 'what was taken out'} of {self._of_painting!r} from ({low[0]:.3g}, {low[1]:.3g}) to ({high[0]:.3g}, {high[1]:.3g})>"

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
        return self._of_painting._piece(self._picture, self._of_painting._inside(outline, self._home), over, self)

    def _root(self) -> Piece:
        while self._within is not None:
            self = self._within
        return self

    def _before(self, back: Piece) -> bool:
        """Whether it is of what was taken out from before `back`, or from before what that is of."""
        mine, its = self._root(), back._root()
        if mine is its or mine._thing is None:
            return False
        a, b = mine._of_painting, its._of_painting
        return b in (a._nearest() if its._thing is None else a)._stack() and (its._thing is None or a is not b)

    def _holds(self, at: np.ndarray) -> np.ndarray:
        """Which of some places it holds: of a thing that is taken out, those where it may have a share of the pixel."""
        if (thing := self._thing) is not None:
            (rows, cols), (y, x) = thing.about, self._of_painting._pixel(at)
            y, x = y - rows.start, x - cols.start
            there = (y >= 0) & (x >= 0) & (y < thing.near.shape[0]) & (x < thing.near.shape[1])
            out = np.zeros(len(at), bool)
            out[there] = thing.near[y[there], x[there]]
            return out
        ways = np.zeros(len(at), int)
        for q in self._home:
            for (x, y), (X, Y) in zip(q, np.roll(q, -1, 0)):
                if y != Y:
                    ways += np.where((at[:, 1] >= min(y, Y)) & (at[:, 1] < max(y, Y)) & (at[:, 0] < x + (at[:, 1] - y) / (Y - y) * (X - x)), 1 if Y > y else -1, 0)
        return (ways != 0) if self._within is None else (ways != 0) & self._within._holds(at)

    def _held(self, about: tuple) -> np.ndarray:
        """Which pixels of a window of the painting it has a share of, of a thing by what was found."""
        rows, cols = about
        out = np.zeros((rows.stop - rows.start, cols.stop - cols.start), bool)
        if self._thing is not None:
            (r, c), share = self._thing.about, self._picture[0].pixels[..., 3]
            y, Y, x, X = max(r.start, rows.start), min(r.stop, rows.stop), max(c.start, cols.start), min(c.stop, cols.stop)
            if y < Y and x < X:
                out[y - rows.start:Y - rows.start, x - cols.start:X - cols.start] = share[y - r.start:Y - r.start, x - c.start:X - c.start] > 0
            return out
        (x, y), (X, Y) = self._of_painting.at_pixel(cols.start, rows.stop), self._of_painting.at_pixel(cols.stop, rows.start)
        inside = _covered([(_verbs([q]), q) for q in self._home], (x, y, X, Y), out.shape) > 1e-3
        return inside if self._within is None else inside & self._within._held(about)

    def _sides(self, sides) -> list:
        """The middles of these sides of the box of what it shows, as it is on the first frame: of a thing, of all that it has more than half of."""
        from palladion.three_d.facing import starts

        low, high = np.min([q.min(0) for q in self._home], 0), np.max([q.max(0) for q in self._home], 0)
        if (thing := self._thing) is not None:
            (y, x), (r, c) = np.nonzero(thing.cover > .5 * thing.cover.max()), thing.about
            low, high = np.array([self._of_painting.at_pixel(c.start + i, r.start + j) for i, j in ((x.min(), y.max() + 1), (x.max() + 1, y.min()))])
        drawn = np.asarray(self._drawn, float).reshape(-1, np.shape(self._drawn)[-1])[:, :2]
        least, most = drawn.min(0), drawn.max(0)
        a, b = (starts(self.get_critical_point(np.array([*d, 0.0]))[:2]) for d in ((-1, -1), (1, 1)))
        if a is None or b is None or not np.isfinite((a, b)).all():
            raise ValueError(f"{self!r} is put there by the edges of its drawing, and the script does not know where they are on the first frame: place it by numbers before this")
        # As its box lies now, so what it shows in that.
        now = [np.asarray(a) + (v - least) / (most - least) * (np.asarray(b) - np.asarray(a)) for v in (low, high)]
        return [tuple(float((p + q) / 2 + w * (q - p) / 2) for p, q, w in zip(*now, d)) for d in sides]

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
def _shape(outline, within: list[np.ndarray] | None = None):
    """What an outline fills, of what is `within` closed lines where they are given, in the scene's places: outer lines one way about and holes the other."""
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
    made._draw(measure_provider().shape("union" if within is None else "intersection", [Path(path.verbs, path.points, path.even_odd), *(() if within is None else [_path(within)])]).outline)
    return made


def _path(lines: list[np.ndarray]):
    from palladion.client.vector import Path

    return Path(_verbs(lines), np.concatenate(lines))


def _meet(lines: list[np.ndarray], within: list[np.ndarray]):
    """What two sets of closed lines hold both."""
    from palladion.geometry.shapes import _Made
    from palladion.mobject.typeset import measure_provider

    made = _Made()
    made._draw(measure_provider().shape("intersection", [_path(lines), _path(within)]).outline)
    return made


def _lines(shape) -> list[np.ndarray]:
    """The closed lines of a shape, its curves in short straight pieces, and what is straight in one."""
    from palladion.light.form import flattened
    from palladion.morph.as_one.contour import _needed

    return [q[_needed(q, 1e-4, 1e9)] for q in (q[:, :2] for q in flattened(shape.node.verbs, shape.node.points))]


def _verbs(lines: list[np.ndarray]) -> np.ndarray:
    return np.array([v for q in lines for v in (PathVerb.MoveTo, *[PathVerb.LineTo] * (len(q) - 1), PathVerb.Close)], np.uint8)


def _covered(outlines, box, size) -> np.ndarray:
    from palladion.rig.light import covered

    return covered(outlines, box, size)


def _round(its: np.ndarray) -> list[np.ndarray]:
    """The lines two pixels round what is marked, in pixels, rows downward: outer ones one way about and holes the other. No marked pixel is outside, nor is
    one beside it, which it is mixed with where the picture is drawn larger."""
    from scipy import ndimage

    from palladion.morph.as_one.contour import _needed
    from palladion.morph.laid.outline import lines

    far = ndimage.distance_transform_edt(~np.pad(its, 4))
    return [q[_needed(q, .4, 1e9)] + .5 - 4 for q in lines(np.clip(2.5 - far, 0, 1)) if len(q) > 3]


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
