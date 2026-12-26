"""The default theme: what Manim CE 0.20.1 gives a scene and a shape it is not told (C3 AD1, AD4, AD6).

A `Theme` is plain values. `DEFAULT_THEME` is Manim's at its default configuration:
a black background; a frame 8 units high at 16:9, its width computed as Manim's
`config` computes it (from 1920 by 1080 pixels); white paint with no fill and strokes
of width 4 (`w · 0.01` units, AD4); Cairo's stroke defaults as Manim leaves them
(miter joins limited at 10, butt caps, which every path the vocabulary builds states;
the core's own default limit is SVG's 4).

A theme may also have names of its author's own, its tokens (`Theme`, `theme.tokens`), which an object says
where a colour, a number, a typeface, a shadow or a glow goes, and which a scene can go over from one theme into another.

The current theme is one source, as Manim's `config` is: placement reads its frame
(`to_edge`, `to_corner`, `align_on_border`), a new path and a new collection take
its paint when not told theirs, and a `Scene` takes its frame (and, when not told
another, its background). A `Scene` given a frame other than the theme's is refused
at the author's line, so what is rendered is the frame placement reads. Set the
theme before building the objects it should reach. `MathTex` and `Text` take their
sizes from their constructors (AD12), and the theme's colour where they are told none.

`font` is the family a `Text` (Manim's text set through Pango: `Text`, and the
`MarkupText` and `Paragraph` that set text the same way) is set in when its own `font`
is empty. Manim's is whatever the machine's Pango resolves an unnamed family to; the
owner's videos were rendered where that is Noto Serif (Debian's fonts-noto-core), so
that is the default, and translated scenes set their text as the videos do. A scene or a
film that wants another face states it once, `set_theme(font="fonts/Recoleta.otf")` (what
`Text` takes: `fonts.py`), before its texts are built; a text given `font=` keeps its own. Equations
(`MathTex`, `Tex`) are not Pango's text: they keep the LaTeX faces whatever this is, `\text{}` included.
Numbers (`DecimalNumber`, `Integer`, an axis's) are an equation's too, unless `number_font` gives them a face; in a line of
words (`Readout`) they have the words'.
"""

from __future__ import annotations

import types
from dataclasses import dataclass, field, fields, is_dataclass, replace

import numpy as np

from .colors import BLACK, WHITE, Color, LiveColor, ManimColor, _computed, color, is_color
from .fonts import Font, font_of


class _Tokens(dict):
    """A theme's tokens as they were given, and its own fields: as they were given, and as plain values."""

    given: dict = {}
    fields: dict = {}


@dataclass(frozen=True, eq=False, init=False)
class Theme:
    """What a scene looks like, apart from what is in it: the frame, what a shape has that is told nothing, and names of its
    author's own, its *tokens*.

        DAY = P.Theme(ink="#2b1d2f", coat="#d8573c", sky=("#8fd0ee", "#fdf3da"), line=3, corner=.12, title=P.Font("fonts/Fraunces.ttf"),
                      background="#fdf3da", color="ink", stroke_width="line", shadow=P.Shadow(color="#3b2a5e", opacity=.3))
        NIGHT = DAY.but(coat="#6a3357", sky=("#0b1030", "#3b2a5e"), background="#0b1030")

        scene = P.Scene(theme=DAY)
        card = P.RoundedRectangle(corner_radius="corner", fill_color="coat", stroke_width="line", shadow=True)
        scene.play(scene.animate.set_theme(NIGHT), run_time=4)

    A token is a colour, a number, several colours (a gradient where a colour goes, and `P.LinearGradient("sky", direction=...)`), a gradient
    or a picture, a typeface, a `P.Shadow` or a `P.Glow`, or another token's name. It stands wherever such a thing is given, and
    `P.token("line") * 2` is for arithmetic. One worked out of others is a function: `edge=lambda theme: theme["coat"].darker(.3)`.
    `shadow` and `glow` are what `shadow=True` and `glow=True` give. `theme["coat"]` is the plain value.

    In a scene whose theme has tokens, `background`, `color` and `stroke_width` are tokens too: what is given no colour follows the
    theme's. What is in the scene goes with `scene.animate.set_theme`, and `scene.set_theme` changes it from a line on."""

    background: Color = BLACK
    frame_height: float = 8.0
    pixel_width: int = 1920
    pixel_height: int = 1080
    color: Color = WHITE
    fill_opacity: float = 0.0
    stroke_width: float = 4.0
    stroke_opacity: float = 1.0
    line_join: str = "miter"
    miter_limit: float = 10.0
    line_cap: str = "butt"
    font: str | Font = "Noto Serif"
    number_font: str | Font | None = None
    tokens: dict = field(default_factory=_Tokens)

    def __init__(self, *args, tokens=None, **given) -> None:
        names = [f.name for f in fields(self) if f.name != "tokens"]
        if len(args) > len(names):
            raise TypeError(f"Theme takes {len(names)} values by place, not {len(args)}")
        given = dict(zip(names, args)) | given
        raw = getattr(tokens, "given", {})
        own = {n: v for n, v in given.items() if n not in names}
        put = lambda name, v: object.__setattr__(self, name, v)  # noqa: E731
        kept = _Tokens({**(tokens or {}), **own})
        for name in kept:
            _token_name(name)
        put("tokens", kept)
        kept.fields, kept.given = {}, {}
        for name in names:
            v = given.get(name, _DEFAULTS[name])
            if name in _LIVE and name in raw and (_reads_itself(v, name) or v == tokens.fields[name]):  # as `dataclasses.replace` hands it on
                v = raw[name]
            if name in ("font", "number_font"):  # found and read here, so that what is wrong with it is said at this line
                v = self._typeface(v)
            kept.fields[name] = kept.given[name] = v
        put("_values", {})
        for name in _LIVE:
            kept.fields[name] = v = self._value(name, kept.fields[name])
            if name == "stroke_width" and not isinstance(v, (int, float)) or name != "stroke_width" and not isinstance(v, ManimColor):
                raise TypeError(f"a theme's {name} is {'a number' if name == 'stroke_width' else 'one colour'}, not {v!r}")
        for name in kept:
            self[name]
        for name in names:
            if not kept or name not in _LIVE:
                put(name, kept.fields[name])

    def _typeface(self, v):
        if v is None:
            return v
        if isinstance(v, str) and v in self.tokens:
            v = self[v]
        font = font_of(v)
        return v if font.is_linked else font

    def __getattr__(self, name: str):
        if name in _LIVE and self.__dict__.get("tokens"):
            from .tokens import in_force, token

            return token(name) if self is _current or self is in_force().now else self[name]
        if "tokens" in self.__dict__ and name in self.tokens:
            raise AttributeError(f"{name!r} is a token of the theme: `theme[{name!r}]` is its value, and `P.token({name!r})` what follows the scene's theme")
        raise AttributeError(f"{type(self).__name__!r} object has no attribute {name!r}")

    # -- its tokens --------------------------------------------------------------------------
    def names(self) -> list[str]:
        """Every name that stands for something in it."""
        return [*_LIVE, *self.tokens] if self.tokens else []

    def __contains__(self, name) -> bool:
        return bool(self.tokens) and (name in self.tokens or name in _LIVE)

    def __getitem__(self, name: str):
        """A token's plain value: a `ManimColor`, a number, ..."""
        if name in self.tokens.fields and name not in self.tokens:
            return self.tokens.fields[name]
        if name not in self.tokens:
            raise KeyError(f"{name!r} is no token of the theme; it has {', '.join(map(repr, self.tokens)) or 'none'}")
        if name not in self._values:
            self._values[name] = None  # while it is being worked out
            self._values[name] = self._value(name, self.tokens[name])
        elif self._values[name] is None:
            raise ValueError(f"the token {name!r} is said to be itself")
        return self._values[name]

    def _value(self, name: str, v):
        """What a token was given, as a value: another token's, a colour, a number, a typeface."""
        from palladion.expr import Expr

        if isinstance(v, str):
            if v in self.tokens and v != name:
                return self[v]
            if is_color(v):
                return color(v)
            if name in _LIVE:
                raise ValueError(f"a theme's {name}: {v!r} is no colour and none of its tokens")
            try:
                return font_of(v)
            except (ValueError, OSError) as e:
                raise ValueError(f"the token {name!r}: {v!r} is no colour, no token of the theme and no typeface ({e})") from None
        if isinstance(v, (int, float, np.number)) and not isinstance(v, bool):
            return float(v)
        if isinstance(v, (Expr, LiveColor)):
            return self._plain(name, v)
        if isinstance(v, types.FunctionType):
            return self._value(name, v(self))
        if isinstance(v, Color):
            return color(v)
        if isinstance(v, (tuple, list)):
            if len(v) == 3 and all(isinstance(x, (int, float, np.number)) for x in v):
                return color(v)
            return tuple(x if isinstance(x, float) else self._value(name, x) for x in v)
        if is_dataclass(v):  # a shadow, a glow: in this theme's own colours and numbers
            new = {f.name: self._value(name, x) for f in fields(v) if isinstance(x := getattr(v, f.name), (Expr, LiveColor)) or
                   f.name == "color" and isinstance(x, str) or isinstance(x, tuple) and any(isinstance(y, Expr) for y in x)}
            return replace(v, **new) if new else v
        if getattr(v, "stops", None) is not None and any(isinstance(x, Expr) for x in v._numbers()):
            from palladion.paint.gradients import with_stops

            return with_stops(v, [s._replace(at=self._plain(name, s.at), color=self._plain(name, s.color), opacity=self._plain(name, s.opacity)) for s in v.stops])
        return v

    def _plain(self, name: str, v):
        """What reads tokens (`P.token("line") * 2`, a colour made while a theme is in force), in this theme's numbers."""
        from palladion import expr as X

        from .tokens import taken_apart

        def leaf(e):
            of = getattr(getattr(e.owner, "node", None), "swatch", None) if e.op == X.Op.Read else None
            if of is None or of[0] not in self:
                raise TypeError(f"the token {name!r} follows a value that is none of the theme's: a theme is made of colours and numbers")
            taken_apart(self[of[0]], numbers := [])
            return numbers[of[1]]

        out = [float(X.replace_leaves([x], leaf)[0]) if isinstance(x, X.Expr) else x for x in (v if isinstance(v, LiveColor) else [v])]
        return _computed(out) if isinstance(v, LiveColor) else out[0]

    def but(self, **changes) -> "Theme":
        """The theme with some of it otherwise: `NIGHT = DAY.but(coat="#6a3357")`. What is worked out of a changed token changes with it."""
        given = {**self.tokens.given, **changes}
        return type(self)(tokens=dict(self.tokens) | {n: v for n, v in changes.items() if n in self.tokens}, **{n: v for n, v in given.items() if n not in self.tokens})

    def _said(self) -> tuple:
        return tuple(self.tokens.fields.items()), tuple((n, self[n]) for n in self.tokens)

    def __eq__(self, other) -> bool:
        if not isinstance(other, Theme):
            return NotImplemented
        return self is other or self._said() == other._said()

    def __hash__(self) -> int:
        return hash(tuple(self.tokens.fields[n] for n in ("frame_height", "pixel_width", "stroke_width", *_LIVE)))

    def __repr__(self) -> str:
        said = [f"{n}={v!r}" for n, v in self.tokens.fields.items() if v != _DEFAULTS[n]]
        return f"Theme({', '.join([*said, *(f'{n}={self[n]!r}' for n in self.tokens)])})"

    # -- what the SDK asks of it ---------------------------------------------------------------
    def filled(self, fill_color) -> float:
        """The fill opacity of a shape that is given none: one given a colour for its fill is filled."""
        return self.fill_opacity if fill_color is None else self.fill_opacity or 1.0

    @property
    def frame_width(self) -> float:
        return self.frame_height * self.pixel_width / self.pixel_height

    @property
    def frame_x_radius(self) -> float:
        return self.frame_width / 2

    @property
    def frame_y_radius(self) -> float:
        return self.frame_height / 2


#: The fields that are tokens too, where a theme has some.
_LIVE = ("background", "color", "stroke_width")


def _reads_itself(v, name: str) -> bool:
    of = v[0] if isinstance(v, LiveColor) else v
    return getattr(getattr(getattr(of, "owner", None), "node", None), "swatch", None) == (name, 0)


def _token_name(name) -> None:
    if not isinstance(name, str) or not name:
        raise TypeError(f"a token's name is a word, not {name!r}")
    if is_color(name):
        raise ValueError(f"a theme can't call a token {name!r}, which is a colour's name: `color={name!r}` would mean either")


_FIELDS = tuple(f.name for f in fields(Theme) if f.name != "tokens")
_DEFAULTS = {f.name: f.default for f in fields(Theme)}
for _name in _LIVE:
    delattr(Theme, _name)  # asked of the theme itself (`__getattr__`), which says a token's value where it has tokens
DEFAULT_THEME = Theme()
_current = DEFAULT_THEME


def current_theme() -> Theme:
    return _current


def set_theme(theme: Theme | None = None, **changes) -> Theme:
    """Makes `theme` the one placement, new paths and collections, and new scenes read;
    returns the previous one. Objects already built keep what they took, but for what they named
    by a token (`Theme`), which is the scene's: a scene that was given no theme of its own and has not
    begun to play has this one. Without a theme it is the current one with what is named changed:

        P.set_theme(font="fonts/Recoleta.otf", background="#101418")"""
    if theme is None and changes:
        theme = _current
        if odd := [n for n in changes if n not in _FIELDS and n not in theme.tokens]:
            from .tokens import unknown

            raise TypeError(f"set_theme({odd[0]}=...): a theme has no {odd[0]!r}; " + (unknown(odd[0]) if theme.tokens else
                            f"it has {', '.join(_FIELDS)}, and names of its author's own where one is made with them, `P.Theme({odd[0]}=...)`"))
    if not isinstance(theme, Theme):
        raise TypeError(f"set_theme takes a Theme, or what to change of the current one, font=\"sans-serif\", not "
                        f"{type(theme).__name__}")
    if changes:
        theme = theme.but(**changes)
    previous = make_current(theme)
    from .tokens import theme_set

    theme_set(theme)
    return previous


def make_current(theme: Theme) -> Theme:
    """`set_theme` for a scene that is being made: no scene that there is takes it."""
    global _current
    from palladion.mobject.stepping import guard_score

    guard_score("set_theme")
    if not isinstance(theme, Theme):
        raise TypeError(f"a scene's theme is a Theme, not {type(theme).__name__}")
    previous, _current = _current, theme
    return previous


__all__ = ["Theme", "DEFAULT_THEME", "current_theme", "set_theme"]
