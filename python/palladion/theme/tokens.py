"""Tokens: the names a theme gives colours, line widths, corners, typefaces, shadows and glows (C2, Themes).

`color="coat"` says what a thing is and leaves how that looks to the scene's theme. A token's colour and number are values
of the scene, as a tracker's are: while the theme stays they are written into the package as the numbers they are, so a token
costs a frame nothing; once `scene.animate.set_theme(NIGHT)` changes them, all that names them follows.

`InForce` holds what the script being written has: its theme and a `Swatch` for each token read so far, the trackers that carry
its numbers. A scene takes the one in force when it is made, and the next scene gets one of its own. What is made for one scene
and copied to another reads the other's by the token's name (`settle`), so one figure may stand in many scenes, each with a
theme of its own."""

from __future__ import annotations

import difflib
import weakref
from dataclasses import fields, is_dataclass, replace
from typing import NamedTuple

import numpy as np

from palladion.expr import Expr, call_site

from .colors import COLORS, Color, LiveColor, color


class _Kept:
    """What a token says that is no number and goes over into nothing else: a picture, a typeface, a word."""

    def __init__(self, value):
        self.value = value

    def __eq__(self, other) -> bool:
        return isinstance(other, _Kept) and (self.value is other.value or type(self.value) is type(other.value) and bool(self.value == other.value))

    __hash__ = None


def taken_apart(value, out: list):
    """The form of a token's value, its numbers put into `out` in order: what two values must share for one to become the other."""
    if isinstance(value, (Color, LiveColor)):
        out.extend(value)
        return "colour"
    if isinstance(value, Expr) or isinstance(value, (int, float, np.integer, np.floating)) and not isinstance(value, bool):
        out.append(value if isinstance(value, Expr) else float(value))
        return "number"
    if isinstance(value, (tuple, list)):
        return "several", tuple(taken_apart(v, out) for v in value)
    if getattr(value, "stops", None) is not None:
        stops = tuple((taken_apart(s.at, out), taken_apart(s.color, out), taken_apart(s.opacity, out)) for s in value.stops)
        return "gradient", type(value), stops, _Kept(value.ends), value.mix, value.spread, taken_apart(value.grain, out) if value.grained() else None
    if is_dataclass(value):
        return "effect", type(value), tuple((f.name, taken_apart(getattr(value, f.name), out)) for f in fields(value))
    return _Kept(value)


def put_together(form, value, numbers):
    """The value of that form with other numbers, an iterator; `value` gives what is no number."""
    if form == "colour":
        rgb = next(numbers), next(numbers), next(numbers)
        return color(rgb) if any(isinstance(c, Expr) for c in rgb) else Color(rgb)
    if form == "number":
        return next(numbers)
    if isinstance(form, _Kept):
        return value
    if form[0] == "several":
        return tuple(put_together(f, v, numbers) for f, v in zip(form[1], value, strict=True))
    if form[0] == "gradient":
        from palladion.paint.gradients import with_stops

        out = with_stops(value, [s._replace(at=next(numbers), color=put_together("colour", None, numbers), opacity=next(numbers)) for s in value.stops])
        out.grain = value.grain if form[-1] is None else next(numbers)
        return out
    return replace(value, **{name: put_together(f, getattr(value, name), numbers) for name, f in form[2]})


def said(form) -> str:
    """A form in an author's words."""
    if isinstance(form, _Kept):
        return f"a {type(form.value).__name__}"
    if form in ("colour", "number"):
        return f"a {form}"
    if form[0] == "several":
        return f"{len(form[1])} values" if any(f != "colour" for f in form[1]) else f"{len(form[1])} colours"
    return f"a {form[1].__name__}" + (f" of {len(form[2])} colours" if form[0] == "gradient" else "")


_ANY = False  # whether a token's name was ever read here


class Swatch:
    """A token as one script's values hold it: a tracker for each of its numbers, and the value that reads them."""

    def __init__(self, name: str, value):
        from palladion.mobject.tracker import ValueTracker

        global _ANY
        _ANY = True
        numbers: list = []
        self.name, self.form = name, taken_apart(value, numbers)
        self.trackers = tuple(ValueTracker(v) for v in numbers)
        for k, t in enumerate(self.trackers):
            t.node.swatch = name, k
            t.node.found_at_build = True  # an animation of what reads it stays where it ends
            t.node._called = "the theme", name
        self.live = put_together(self.form, value, (t.get_value() for t in self.trackers))
        self.fixed = None  # the line that took its number for what can't change over time


class InForce:
    """The theme of the script being written, and its swatches."""

    def __init__(self, theme):
        self.theme = self.now = theme  # as its scene begins, and at the script's line
        self.scene, self.given = None, False  # the scene (a weak reference), and whether the scene was given its theme by name
        self.swatches: dict[str, Swatch] = {}
        self.moved: set[str] = set()  # the tokens an animation has changed

    def swatch(self, name: str, theme) -> Swatch:
        got = self.swatches.get(name)
        if got is None:
            got = self.swatches[name] = Swatch(name, theme[name])
        return got

    def begins_with(self, theme) -> None:
        """Another theme for the scene from its first frame on."""
        self.theme = self.now = theme
        for name, s in self.swatches.items():
            if name in theme:
                for t, v in zip(s.trackers, numbers_of(theme, name, s.form), strict=True):
                    t.node.value = v, 0.0


    def turned_into(self, theme, changes: dict):
        """The theme that `set_theme(theme, **changes)` means here, which this script's scene can go over into."""
        from .default import _LIVE, Theme

        if theme is not None and not isinstance(theme, Theme):
            raise TypeError(f"set_theme takes a P.Theme, or what to change of the scene's, coat=\"#6a3357\", not {type(theme).__name__}")
        now = self.now
        if theme is None:
            if odd := [n for n in changes if n not in now and n not in now.tokens.fields]:
                raise ValueError(f"set_theme({odd[0]}=...): {unknown(odd[0])}")
        theme = (theme or now).but(**changes) if changes else theme or now
        for name, v in now.tokens.fields.items():
            if name in _LIVE and (now.tokens or name == "background"):
                continue
            if not v == theme.tokens.fields[name]:
                how = (f"what was given none has it as a number: give the first theme tokens, `P.Theme({name}=\"ink\", ink=...)`" if name in _LIVE else
                       "text is set once: give both themes one, and turn one text into another with a Transform" if "font" in name else "it is one for a scene")
                raise ValueError(f"the scene can't go over into a theme with another {name}: {how}")
        for name, s in self.swatches.items():
            if name in now and name not in theme:
                raise ValueError(f"the scene has the token {name!r}, which the other theme lacks: `DAY.but(...)` makes one with all of DAY's")
            if s.fixed and name in theme and theme[name] != now[name]:
                raise ValueError(f"{name!r} is {s.fixed[0]} (at {s.fixed[1][0]}:{s.fixed[1][1]}), which is set once and can't change with the theme: "
                                 "give the text one size and scale it")
        return theme

    def steps(self, theme) -> list[tuple]:
        """The trackers that go somewhere on the way to a theme, and where: those of all tokens that differ, or did before."""
        out = []
        for name in dict.fromkeys((*self.now.names(), *theme.names(), "background")):
            if name not in theme and name != "background":
                continue
            old = self.now if name in self.now or name == "background" else theme
            if name not in self.swatches and _same(old, theme, name):
                continue
            s = self.swatch(name, old)
            to = numbers_of(theme, name, s.form)
            if name in self.moved or not _same(old, theme, name):
                self.moved.add(name)
                out += zip(s.trackers, to, strict=True)
        return out


def _same(a, b, name: str) -> bool:
    x, y = [], []
    return taken_apart(a[name], x) == taken_apart(b[name], y) and x == y


_in_force: InForce | None = None


def in_force() -> InForce:
    global _in_force
    if _in_force is None:
        from .default import current_theme

        _in_force = InForce(current_theme())
    return _in_force


def asked_for(theme):
    """The theme a script gives, or the one its command line names in its place (`python3 scene.py --theme NIGHT`)."""
    import sys

    if "--theme" not in " ".join(sys.argv[1:]):
        return theme
    from palladion.core.invocation import scene_script
    from palladion.runner import FlagError, main_flags

    from .default import Theme

    try:
        name = main_flags(strict=False).theme if scene_script() is not None else None
    except FlagError:  # the run reports it
        return theme
    if name is None:
        return theme
    there = vars(sys.modules["__main__"])
    if not isinstance(there.get(name), Theme):
        names = [n for n, v in there.items() if isinstance(v, Theme)]
        raise ValueError(f"--theme {name}: the script has no theme of that name" + (f"; it has {', '.join(names)}" if names else ", nor any, where it makes its scene"))
    return there[name]


def for_scene(scene, theme, given: bool) -> InForce:
    """What is in force for a scene that is being made: what its script has so far, or, where that is another scene's, its own."""
    global _in_force
    here = in_force()
    if here.scene is not None:
        here = _in_force = InForce(theme)
    elif here.theme is not theme:
        here.begins_with(theme)
    here.scene, here.given = weakref.ref(scene), given
    return here


def theme_set(theme) -> None:
    """`set_theme` made another theme the current one: the script's scene has it too, unless it was given its own or has begun to play."""
    global _in_force
    here = in_force()
    if here.scene is None:
        here.begins_with(theme)
    elif (scene := here.scene()) is None:  # it is gone, and its script with it
        _in_force = InForce(theme)
    elif not here.given and not scene._plays and scene._timeline is None:
        scene._begins_with(theme)


def numbers_of(theme, name: str, form) -> list:
    """The numbers of a token in a theme, whose value has the form `form`."""
    numbers: list = []
    has = taken_apart(theme[name], numbers)
    if has != form:
        a, b = said(form), said(has)
        raise ValueError(f"the token {name!r} is {a} in one theme and {b if a != b else 'another'} in the other, and one can't become the other")
    return numbers


# -- what an author's word stands for ---------------------------------------------------------------------------------------------
def _theme_with(name: str):
    here = in_force()
    if name in here.now:
        return here.now
    from .default import current_theme

    return current_theme() if name in current_theme() else None


def has(name) -> bool:
    return isinstance(name, str) and _theme_with(name) is not None


def token(name: str):
    """What the scene's theme says of `name`, for arithmetic and for what takes no name: `P.token("line") * 2`. A colour, a number, a
    gradient, a shadow or a glow follows the theme when that changes; a typeface or a picture is the one the theme has now."""
    theme = _theme_with(name)
    if theme is None:
        raise ValueError(unknown(name))
    return in_force().swatch(name, theme).live


def unknown(name: str, *, colors: bool = False) -> str:
    """The message for a word that names nothing."""
    from .default import current_theme

    there = list(dict.fromkeys((*in_force().now.names(), *current_theme().names())))
    near = difflib.get_close_matches(name.casefold(), [*there, *(map(str.lower, COLORS) if colors else ())], 3, .5)
    own = [n for n in there if n not in ("background", "color", "stroke_width")]
    return (f"{name!r} is {'no colour and ' if colors else ''}no token of the theme: "
            + (f"is it {' or '.join(map(repr, near))}?" if near else f"its tokens are {', '.join(map(repr, own))}" if own else "it has none, `P.Theme(ink=\"#2b1d2f\", ...)` gives them"))


def named(value, what: str, form: str | None = None):
    """`value`, or what it names where it is a token's name; `form` is what is needed there."""
    if not isinstance(value, str):
        return value
    if form == "number" and not has(value):
        raise TypeError(f"{what} is a number, not {value!r}: {unknown(value)}")
    got = token(value)
    if form is not None and in_force().swatches[value].form != form:
        raise TypeError(f"{what} is a {form}, and the token {value!r} is {said(in_force().swatches[value].form)}")
    return got


def number_now(value, what: str):
    """The number a token has at this line, for what is made once and can't change over time (`what`): the size of a text."""
    if not isinstance(value, str):
        return value
    named(value, what, "number")
    in_force().swatches[value].fixed = what, call_site()[:2]
    return in_force().now[value]


# -- in a scene's package ---------------------------------------------------------------------------------------------------------
class Writing(NamedTuple):
    """A scene's tokens as its package has them."""

    here: InForce

    def own(self, node):
        """The tracker of this scene that a token's tracker, maybe another scene's, stands for; None where its number is the same all along."""
        name, k = node.swatch
        s = self.here.swatches.get(name) if name in self.here.moved else None
        return None if s is None or k >= len(s.trackers) else s.trackers[k].node

    def trackers(self) -> dict[str, list]:
        """The trackers of this scene that an animation of its theme changes, by their token's name."""
        return {name: [t.node for t in s.trackers] for name, s in self.here.swatches.items() if name in self.here.moved}

    def number(self, node) -> float:
        name, k = node.swatch
        theme, own = self.here.theme, self.here.swatches.get(name)
        if name in theme:
            numbers: list = []
            taken_apart(theme[name], numbers)
            if k < len(numbers):
                return numbers[k]
        elif own is not None and k < len(own.trackers):
            node = own.trackers[k].node
        return float(node.base("value")[0])


def place(scene) -> None:
    """A background that the theme changes is the colour of a node that draws nothing (`Composition.background_of`)."""
    here = scene._tokens
    if scene._own_background or "background" not in here.moved:
        return
    from palladion.core import Path

    painted = Path([], [], type_name="Background")
    painted.visible = 0.0
    painted.fill_color = here.swatches["background"].live
    scene.core.root.add(painted)
    scene.core.background_of = painted


def settle(scene, compiler) -> None:
    """Writes the numbers of the tokens that no animation changes into all that reads them, and has what was played on what names
    another go on with it."""
    from palladion.mobject import effects

    if _ANY:
        if scene.core.background_of is not None:
            _hazes(scene)
        _settle_reads(scene, compiler)
    if effects.glows_made:
        _without_spare(scene.core.root)


def _hazes(scene) -> None:
    """A haze that has the scene's background as its colour goes over with it."""
    from palladion.core import Density
    from palladion.ir import schema_fb as fb
    from palladion.timeline.presence import _subtree

    for n in _subtree(scene.core.root):
        if isinstance(n, Density) and n.of_background:
            n.base_color = scene._tokens.swatches["background"].live
            if n.domain == fb.RadiometricDomain.Inherit:
                n.domain = fb.RadiometricDomain.DisplayReferred


def _settle_reads(scene, compiler) -> None:
    from palladion.core import Tracker
    from palladion import expr as X
    from palladion.timeline.view import replace_reads

    writing, known, within = Writing(scene._tokens), {}, None  # what says a token's numbers in layers with time of their own
    if (trackers := writing.trackers()) and scene.timeline is not None:
        from palladion.timeline.themed import go_on

        within = go_on(compiler, trackers)

    def leaf(e, by=None):
        if e.op != X.Op.Read:
            return None
        if type(e.owner.node) is not Tracker or not hasattr(e.owner.node, "swatch"):
            return None if by is None else within.check(by, e.owner)
        node = e.owner.node
        if id(node) not in known:
            known[id(node)] = writing.own(node) or X.const(writing.number(node))
        to = known[id(node)]
        if isinstance(to, Expr):
            return to
        to = to if by is None else within.within(by, to)
        return None if to is node else X.read(replace(e.owner, node=to))

    if within is None:
        replace_reads(scene.core.root, leaf, numbers=True)
    else:
        replace_reads(scene.core.root, of_node=lambda n: lambda e: leaf(e, n), numbers=True)


def _without_spare(root) -> None:
    """Takes out the draws of a glow that a strength of the theme's never needs (`effects._draws`): one whose strength may change has them all."""
    from palladion.core import Tracker
    from palladion import expr as X
    from palladion.timeline.mapped import _numbers

    def leaf(e):
        n = e.owner.node if e.op == X.Op.Read and e.owner.channel == "property" else None
        if type(n) is not Tracker or n.clips():
            raise LookupError
        v = n.base("value")[e.owner.component]
        return v if isinstance(v, float) else _numbers([v], leaf)[0]

    stack = [root]
    while stack:
        n = stack.pop()
        spare = []
        for c in n.children:
            if c.type_name == "Cast" and getattr(c, "casts", None) == "glow" and not c.clips():
                try:
                    if _numbers([c.base("fill_opacity")], leaf)[0] <= 0:
                        spare.append(c)
                except LookupError:
                    pass
        for c in spare:
            n.children.remove(c)
            c.parent = None
        stack.extend(n.children)
