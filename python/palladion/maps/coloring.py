"""Lands coloured by a number each: what an author gives (`color_by`), and the colour it stands for."""

from __future__ import annotations

from palladion.expr import Expr
from palladion.mobject.values import fold
from palladion.theme.colors import linear_to_srgb, srgb_to_linear
from palladion.theme.palettes import DEFAULT_PALETTE, mixed, palette_stops

from . import projection as pr


class Data:
    """The numbers that lands are coloured by."""

    def __init__(self):
        self.by, self.palette, self.range, self.painted = None, DEFAULT_PALETTE, None, set()

    def take(self, said: dict) -> bool:
        """Takes what a `set` says of them."""
        new = {k: said.pop(k) for k in ("color_by", "palette", "color_range") if k in said}
        if "color_by" in new:
            self.by = new["color_by"]
        self.palette = new.get("palette", self.palette)
        self.range = new.get("color_range", self.range)
        return bool(new)

    def colors(self, codes) -> dict[str, object]:
        """Each land's colour. The range is what was said, or what the first numbers reach over, and stays: a colour means the
        same number all through a film."""
        if self.by is None:
            return {}
        if not hasattr(self.by, "items"):
            raise TypeError(f"color_by takes numbers by land, {{\"Korea\": 3.2, \"Japan\": 1.1}}, not {type(self.by).__name__}")
        values = {}
        for name, v in self.by.items():
            found = codes(name)
            if v is None or not isinstance(v, Expr) and float(v) != float(v):
                continue
            values |= dict.fromkeys(found, fold(v))
        stops, pairs = palette_stops(self.palette)
        lo, hi = 0.0, 1.0
        if not pairs:
            if self.range is None:
                known = [v for v in values.values() if not isinstance(v, Expr)]
                if not known:
                    raise ValueError("color_by of numbers that move needs color_range=(least, most)")
                self.range = min(known), max(known)
            lo, hi = map(float, self.range)
        return {code: shade((v - lo) / ((hi - lo) or 1.0), stops) for code, v in values.items()}


def shade(t, stops):
    """The colour at a place of a palette, mixed in OKLab."""
    if not isinstance(t, Expr):
        return mixed(t, stops)
    lo, hi = stops[0][1], stops[-1][1]
    at_, n = [lo + (hi - lo) * i / 24 for i in range(25)], (t - lo) / ((hi - lo) or 1.0) * 24
    shades = [srgb_to_linear(mixed(a, stops)) for a in at_]
    out = []
    for c in range(3):  # straight ways between 25 of its colours
        v = shades[0][c]
        for i in range(24):
            v = v + (shades[i + 1][c] - shades[i][c]) * pr.held(n - i, 0.0, 1.0)
        out.append(pr.where(v > .0031308, 1.055 * pr.most(v, 1e-9) ** (1 / 2.4) - .055, 12.92 * v))
    return tuple(out)
