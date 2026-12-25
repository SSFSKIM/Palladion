"""`SampleSpace`: a rectangle of all that can happen, cut into parts as large as they are likely (C3 P1-S9; Manim's class of that name,
`manim/mobject/graphing/probability.py` of Manim CE 0.20.1; the licences are beside this file, NOTICE.md)."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.geometry import Brace, Polygon, Rectangle
from palladion.mobject import VGroup, at_line
from palladion.mobject.frame import add, mul
from palladion.mobject.handle import is_view
from palladion.theme.colors import BLUE_E, DARK_GREY, GREEN_E, LIGHT_GREY, MAROON_B, YELLOW, color_gradient
from palladion.theme.constants import DOWN, LEFT, MED_SMALL_BUFF, RIGHT, SMALL_BUFF, UP

_LEAST = .0001  # a rest smaller than this is no part (Manim's EPSILON)


class SampleSpace(Rectangle):
    """A rectangle of all that can happen, divided into parts by how likely each is.

        space = P.SampleSpace()
        space.divide_horizontally(.3)                       # from the top: .3, and the rest
        space[0].divide_vertically([.6, .3])                # of the first part: .6, .3 and the rest
        space.get_side_braces_and_labels(["P(A)", r"P(\\neg A)"])
        space[0].get_top_braces_and_labels(["P(B|A)"])
        space.add_braces_and_labels(), space[0].add_braces_and_labels()

    A probability can be the value of a tracker (`divide_horizontally(p.value)`): the parts, what they are divided into, their braces
    and labels go with it. Parts, braces and labels that were made of numbers stay as they were made, as a `Brace` does. To change them,
    make the new parts and their braces, and transform the old into the new:

        old = P.VGroup(space.horizontal_parts, space.get_side_braces_and_labels(["a", "b"]))      # both on screen
        parts = space.get_horizontal_division(.6)
        scene.play(P.Transform(old, P.VGroup(parts, space.get_subdivision_braces_and_labels(parts, ["a", "b"], P.LEFT))))

    `space[i]` is a part, a `SampleSpace` itself; `space.horizontal_parts` and `space.vertical_parts` hold them, and hold the braces
    and labels made last, `parts.braces` and `parts.labels`. A space that is turned is cut along its own sides."""

    def __init__(self, height: float = 3, width: float = 3, fill_color=DARK_GREY, fill_opacity: float = 1, stroke_width: float = .5,
                 stroke_color=LIGHT_GREY, default_label_scale_val: float = 1, **kwargs):
        super().__init__(height=height, width=width, fill_color=fill_color, fill_opacity=fill_opacity, stroke_width=stroke_width,
                         stroke_color=stroke_color, **kwargs)
        self.default_label_scale_val = default_label_scale_val

    # -- its name
    def add_title(self, title="Sample space", buff: float = MED_SMALL_BUFF) -> SampleSpace:
        """Writes `title`, words or an object, above it and what is on it, no wider than its rectangle."""
        mob = title
        if isinstance(title, str):
            from palladion.tex import Tex

            mob = Tex(title, key=self.child_key("title"))
        lone = Polygon(*self.get_vertices()[:4])
        if isinstance(fit := lone.width / mob.width, Expr):
            mob.scale(X.minimum(1.0, fit))
        elif fit < 1:
            mob.scale(fit)
        self.title = mob.next_to(self, UP, buff=buff)
        return self.add(mob)

    def add_label(self, label: str):
        raise NotImplementedError("add_label only keeps a word and shows nothing: write "
                                  "`space.add(P.Text(\"rain\").next_to(space, P.DOWN))`, or `space.add_title(\"rain\")`")

    # -- its parts
    def complete_p_list(self, p_list) -> list:
        """The probabilities with what is left to 1 as the last, where something is."""
        ps = [*p_list] if isinstance(p_list, (list, tuple, np.ndarray)) else [p_list]
        rest = _less(1.0, sum(ps[1:], ps[0])) if ps else 1.0
        if isinstance(rest, Expr):
            return [*ps, rest] if _ever(rest) else ps
        if rest < -_LEAST or any(not isinstance(p, Expr) and p < 0 for p in ps):
            raise ValueError(f"SampleSpace: the probabilities {', '.join(f'{p:g}' for p in ps)} are to be 0 or more and 1 together")
        return [*ps, rest] if rest > _LEAST else ps

    def get_division_along_dimension(self, p_list, dim: int, colors, vect) -> VGroup:
        """Its parts one after another towards `vect`, across it (`dim` 0) or up and down (1)."""
        towards = np.asarray(vect, dtype=float)
        if not towards[dim] or towards[1 - dim]:
            raise ValueError("SampleSpace: the parts of a horizontal division follow one another DOWN or UP, those of a vertical one "
                             "RIGHT or LEFT")
        ps = self.complete_p_list(p_list)
        corner, *sides = self._sides()
        parts, at = [], 0.0
        for p, color in zip(ps, color_gradient(colors, len(ps)), strict=True):
            to = add(at, p)
            ends = [(0.0, 1.0), (0.0, 1.0)]
            ends[dim] = (at, to) if towards[dim] > 0 else (_less(1.0, to), _less(1.0, at))
            (left, right), (low, high) = ends
            part = SampleSpace(fill_color=color)
            part.set_points_as_corners([_there(corner, sides, share) for share in (
                (right, high), (left, high), (left, low), (right, low), (right, high))])  # a rectangle's corners in their order
            parts.append(part)
            at = to
        return VGroup(*parts)

    def _sides(self) -> tuple:
        """Its lower left corner, and its sides from there to the right and up."""
        _, left_up, left_down, right_down = self.get_vertices()[:4]
        return left_down, _between(left_down, right_down), _between(left_down, left_up)

    def get_horizontal_division(self, p_list, colors=(GREEN_E, BLUE_E), vect=DOWN) -> VGroup:
        """Parts one below the other, `p_list` the height of each as a share of its own; the rest is the last."""
        return self.get_division_along_dimension(p_list, 1, colors, vect)

    def get_vertical_division(self, p_list, colors=(MAROON_B, YELLOW), vect=RIGHT) -> VGroup:
        """Parts beside one another, `p_list` the width of each as a share of its own; the rest is the last."""
        return self.get_division_along_dimension(p_list, 0, colors, vect)

    def divide_horizontally(self, p_list, colors=(GREEN_E, BLUE_E), vect=DOWN) -> SampleSpace:
        """Cuts it into the parts of `get_horizontal_division`, in place of those it was cut into before."""
        return self._divide("horizontal", p_list, colors, vect)

    def divide_vertically(self, p_list, colors=(MAROON_B, YELLOW), vect=RIGHT) -> SampleSpace:
        """Cuts it into the parts of `get_vertical_division`, in place of those it was cut into before."""
        return self._divide("vertical", p_list, colors, vect)

    def _divide(self, way: str, *how) -> SampleSpace:
        if is_view(self):
            raise NotImplementedError(
                f"space.animate.divide_{way}ly(...): make the new parts and transform the old ones into them, "
                f"scene.play(P.Transform(space.{way}_parts, space.get_{way}_division(...))), or give the probability a tracker, "
                f"space.divide_{way}ly(p.value), and animate that")
        parts = getattr(self, f"get_{way}_division")(*how)
        if (old := getattr(self, f"{way}_parts", None)) is not None:
            self.remove(old)
        for i, part in enumerate(parts):
            part.node.key = self.child_key(f"{way}{i}")
        setattr(self, f"{way}_parts", parts)
        return self.add(parts)

    # -- their braces and labels
    def get_subdivision_braces_and_labels(self, parts, labels, direction, buff: float = SMALL_BUFF) -> VGroup:
        """A brace on the `direction` side of each of `parts`, and beyond it its label: TeX, or an object."""
        from palladion.tex import MathTex

        if len(labels) > len(parts):
            raise ValueError(f"SampleSpace: {len(labels)} labels for {len(parts)} parts")
        side = self._side(direction)
        braces, words = VGroup(), VGroup()
        for label, part in zip(labels, parts):
            brace = Brace(part, side, buff=buff)
            word = label if not isinstance(label, str) else MathTex(label).scale(self.default_label_scale_val)
            brace.put_at_tip(word, buff=buff)
            braces.add(brace)
            words.add(word)
        parts.braces, parts.labels = braces, words
        return VGroup(braces, words)

    def _side(self, direction) -> np.ndarray:
        """Which way its own side `direction` looks."""
        direction = np.asarray(direction, dtype=float)
        dim = int(np.argmax(np.abs(direction[:2])))
        side = self._sides()[1 + dim]
        if any(isinstance(v, Expr) for v in side) or not any(side):
            return direction
        return np.sign(direction[dim]) * np.asarray(side, dtype=float) / np.linalg.norm(np.asarray(side, dtype=float))

    def _parts(self, way: str) -> VGroup:
        if (parts := getattr(self, f"{way}_parts", None)) is None:
            raise ValueError(f"SampleSpace: there are no parts to label: divide it first, space.divide_{way}ly(.3)")
        return parts

    def get_side_braces_and_labels(self, labels, direction=LEFT, buff: float = SMALL_BUFF) -> VGroup:
        """Those of its horizontal parts, on the left or, by `direction`, on the right."""
        return self.get_subdivision_braces_and_labels(self._parts("horizontal"), labels, direction, buff)

    def get_top_braces_and_labels(self, labels, buff: float = SMALL_BUFF) -> VGroup:
        """Those of its vertical parts, above it."""
        return self.get_subdivision_braces_and_labels(self._parts("vertical"), labels, UP, buff)

    def get_bottom_braces_and_labels(self, labels, buff: float = SMALL_BUFF) -> VGroup:
        """Those of its vertical parts, below it."""
        return self.get_subdivision_braces_and_labels(self._parts("vertical"), labels, DOWN, buff)

    def add_braces_and_labels(self) -> SampleSpace:
        """Adds the braces and labels made last of its parts, which are then the space's to move and to fade."""
        parts = [getattr(self, f"{way}_parts", None) for way in ("horizontal", "vertical")]
        with at_line.regrouping(self):
            return self.add(*(its for p in parts for name in ("braces", "labels") if (its := getattr(p, name, None)) is not None))

    add_braces_and_labels.plain_read = True  # it adds what the author has already

    def __getitem__(self, index):
        for way in ("horizontal", "vertical"):
            if (parts := getattr(self, f"{way}_parts", None)) is not None:
                return parts[index]
        return super().__getitem__(index)


def _ever(rest) -> bool:
    """Whether `rest`, a value, is ever other than 0: `1 - (p + (1 - p))` is not."""
    from palladion.timeline.mapped import _numbers, _Some

    return any(abs(_numbers([rest], _Some(seed).leaf)[0]) > 1e-9 for seed in range(3))


def _less(a, b):
    return add(a, mul(-1.0, b))


def _between(a, b) -> list:
    return [_less(y, x) for x, y in zip(a, b, strict=True)]


def _there(corner, sides, shares) -> list:
    out = [*corner]
    for share, side in zip(shares, sides, strict=True):
        out = [add(x, mul(share, s)) for x, s in zip(out, side, strict=True)]
    return out


__all__ = ["SampleSpace"]
