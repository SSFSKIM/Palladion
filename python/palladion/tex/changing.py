"""`ChangingDecimal` and `ChangeDecimalToValue`: a number's value on the timeline (C3 AD5, AD7; V6 M2).

Ported from `manim/animation/numbers.py` of Manim CE 0.20.1 (MIT, licence in
MANIM-LICENSE.txt beside this file). Manim calls `decimal_mob.set_value(f(alpha))` at
every frame, which re-typesets the number and keeps the critical point of its
`edge_to_fix` where it was. Here the number is a following number (`numbers.py`,
`following.py`): its glyphs for every value are typeset once at build and its slots
follow its value tracker (`DecimalNumber.value_tracker`), and the animation is a change
of that tracker's `value`. A constant number becomes a following one at the author's
line, showing the same value until the animation starts (`DecimalNumber._animated`).

Named differences from Manim 0.20.1:
- `ChangeDecimalToValue` starts from the value the number has when the animation
  starts (AD7), as every change of the timeline does; Manim's takes `decimal_mob.number`
  when the animation is made. The two differ only for a scene that makes the animation,
  then changes the value, then plays it.
- the number shows the values its slots declare (`value_range`, default |v| < 10^6,
  widened to the ends of a `ChangeDecimalToValue` and of a `ChangingDecimal` whose ends
  are numbers); a value outside them shows a comparison sign with all nines (or the
  smallest value), never a wrong digit. Manim grows the string.
- `number_update_func` is called once, with the animation's progress as an expression
  (it is traced, AD7): a function that cannot take an expression (a `math.sin`, an
  `if` on the progress) is refused at the author's line, naming the rewrite.
"""

from __future__ import annotations

import math
import numbers

from palladion.animation._base import ManimAnimation
import numpy as np

from palladion.expr import Expr, Type, call_site, param, substitute
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline.animation import Change

from .numbers import DecimalNumber


def _number(v, what: str):
    """`v` as a value a tracker takes: a finite number (a constant expression folded to
    one, root I1's concrete read) or an F64 expression that varies."""
    if isinstance(v, Expr):
        if v.type != Type.F64:
            raise TypeError(f"{what} gave a boolean expression ({v!r}), not a number: give where(condition, a, b)")
        if v.has_time or v.has_runtime_input or v.has_param or v.has_loop:
            return v
        v = float(v)
    elif isinstance(v, (numbers.Real, np.floating, np.integer)) and not isinstance(v, (bool, np.bool_)):
        v = float(v)
    else:
        raise TypeError(f"{what} gave {v!r}, not a real number")
    if not math.isfinite(v):
        raise ValueError(f"{what} gave {v!r}: a number shows a finite value")
    return v


def _ends(values) -> tuple:
    """The numbers among `values` (an animation's ends, for the number's slots)."""
    return tuple(v for v in values if isinstance(v, float))


class _ValueChange(ManimAnimation):
    """What the two classes share: a change of the number's value tracker, and the
    compile hooks that keep its slots following it while the change plays."""

    def _plan(self, compiler) -> None:
        """The slots' `Choice` and `Translation` are how the number shows its value, not an
        author's updater: no animation that may play while the value changes holds them
        (Manim's suspension freezes updaters, and its `set_value` here is no updater)."""
        super()._plan(compiler)
        number = self.mobjects[0]
        self._refuse_lost_write(number)
        for g in number._glyphs or ():
            for prop in ("choice", "translation"):
                compiler.live(g.node, prop, self)
                for x, _ in compiler.suspenders(g.node, prop):
                    if x is not self and not (compiler.before(x, self) or compiler.before(self, x)):
                        compiler.live(g.node, prop, x)


    def _refuse_lost_write(self, number) -> None:
        """Refuses, before the change is emitted, what would make its write of the value
        show nothing: the number following another tracker than the one the animation
        writes, or its tracker's base made a live expression after the animation was made
        (`number.set_value(time())`, `number.value_tracker.set_value(...)`), which holds
        over any change."""
        from palladion.timeline.composition import _reads_live

        where = f"{_at(self)}: {type(self).__name__} of {number!r}"
        tracker = number.value_tracker
        if tracker is not self.tracker:
            raise NotImplementedError(f"{where} writes {self.tracker!r}, and the number follows {tracker!r} now: make "
                                      "the animation after the number takes its value tracker")
        base = tracker.node.base("value")[0]
        if isinstance(base, Expr) and (_reads_live([base]) or base.has_runtime_input):
            raise NotImplementedError(
                f"{where}: its value was set to follow {base!r} after the animation was made, and a value that "
                "follows an expression at every frame holds over the change: animate the tracker the expression "
                "reads, or set a number")


def check_following(compiler) -> None:
    """The compile's check of the following numbers the scene reaches (`Compiler`'s fixed
    call after every animation's `_check`, when every clip is written and `writers` is
    known). Each refusal names the animation, at its line, and the number:
    - an animation whose subject holds a slot of a following number but not the number
      (`number[i]`, a group of slots, a `LaggedStartMap` over it), whatever it writes: a
      following number's members are its slots, every glyph some value may show, not the
      characters of Manim's number, so an index or a lag over them is not Manim's;
    - once anything writes the value tracker, an edit Manim's `set_value` would undo: a
      slot painted or placed apart from the number, a member added to it (Manim rebuilds
      the characters from the number's paint and drops what was added);
    - while the value may change (a write of the tracker anywhere, or a base that follows
      an expression), anything that writes the slots but a whole-number animation of the
      allow-list (`_check_number`): lagged animations, walks over the drawn glyphs
      (`fade_to`), chains mixing them; and of the allow-list, a paint that does not end
      alike on every slot, a reveal at a value showing other slots than the base, or one
      that leaves the slots it draws unlike the others with a change after it."""
    from palladion.mobject.membership import reachable

    from .numbers import _SlotGlyph

    handles = compiler.__dict__.get("_reached")
    if handles is None:
        handles = reachable(list(compiler.s._handles) + compiler.s._timeline_handles())
    found = {}
    for h in handles:
        n = h._equation if isinstance(h, _SlotGlyph) else h
        if isinstance(n, DecimalNumber) and n._follow is not None and n._glyphs:
            found.setdefault(id(n), n)
    if not found:
        return
    _check_subjects(compiler)
    for n in found.values():
        _check_number(compiler, n)


def _at(w) -> str:
    site = getattr(w, "site", None)
    return f"{site[0]}:{site[1]}" if site else type(w).__name__


def _name(w) -> str:
    """How the author wrote animation `w`: a `.animate` chain by its object's class."""
    from palladion.mobject.animate import AnimationBuilder

    if isinstance(w, AnimationBuilder) and w.mobjects:
        return f"{type(w.mobjects[0]).__name__}.animate"
    return type(w).__name__


def _apart(w, slot) -> NotImplementedError:
    return NotImplementedError(
        f"{_at(w)}: {_name(w)} animates {slot!r} apart from the number: a number whose value changes or follows an "
        "expression has a slot for every glyph some value may show, not Manim's characters, so a slot named alone "
        "(an index, a group of slots, a LaggedStartMap over it) is not the glyph Manim's would be: animate the "
        "whole number")


def _check_subjects(compiler) -> None:
    """Every animation of the tree, each lagged group's member alone: a slot of a following
    number in its subject's family without the number is refused, written or not (a slot
    showing nothing at the base value writes nothing a `Write` of it could be caught by)."""
    from palladion.timeline.animation import Animation
    from palladion.timeline.composition import AnimationGroup

    from .numbers import _SlotGlyph

    for w in compiler.items:
        if not isinstance(w, Animation) or isinstance(w, AnimationGroup):
            continue  # a group's members are asked each
        for m in getattr(w, "mobjects", None) or ():
            family = m.get_family()
            ids = {id(f) for f in family}
            for f in family:
                if isinstance(f, _SlotGlyph) and id(f._equation) not in ids:
                    raise _apart(w, f)


def _names_number(w, number) -> bool:
    """Whether animation `w` animates `number` whole (it, or a group holding it)."""
    return any(m is number or any(f is number for f in m.get_family()) for m in getattr(w, "mobjects", None) or ())


_SERVED = ("only whole-number animations are served, each of the SDK's own classes on the SDK's own handles: a "
           "change of the value, FadeIn or FadeOut without lag_ratio, Indicate, one .animate.set_color or "
           ".animate.set_opacity without lag_ratio, and Write, Create, Unwrite, Uncreate or DrawBorderThenFill at a "
           "value showing the base value's slots")


def _check_number(compiler, number) -> None:
    """A number whose value may change (a write of its tracker anywhere on the timeline, or
    a base that follows an expression) has slots that show and hide with the value, and an
    animation that walks or staggers the glyphs its base value shows is wrong at any other
    value. So what writes its slots is served by kind, never by inspecting the walk: an
    allow-list of whole-number animations (`_served`), each checked for what its kind
    can still get wrong; anything else is refused by name."""
    slots = {id(g.node): g for g in number._glyphs}
    tracker = number.value_tracker
    follow = number._follow
    changes = compiler.writers(tracker.node, "value")
    unwritten = len(tracker.node.clips("value")) != len(compiler.written.get((id(tracker.node), "value"), ()))
    step = "a clip on its value tracker that no animation of the timeline wrote (a step)"
    base = tracker.node.base("value")[0]
    if changes or unwritten:
        number._refuse_visible_change(f"{_name(changes[0])} at {_at(changes[0])}" if changes else step)
    wrote: dict = {}  # animation -> {property: the slot nodes it writes}
    for (nid, prop), authors in compiler.authors.items():
        if nid not in slots:
            continue
        for w in dict.fromkeys(authors):
            if not _names_number(w, number):
                raise _apart(w, slots[nid])
            wrote.setdefault(w, {}).setdefault(prop, set()).add(nid)
    if not (changes or unwritten or not isinstance(base, float)):
        return  # a constant value: the glyphs its base shows are the glyphs it shows
    shown = _shown_slots(follow, base)
    for w, props in wrote.items():
        kind = _served(w)
        where = f"{_at(w)}: {_name(w)} animates the glyphs of {number!r}, whose value changes on the timeline"
        if w in changes:
            raise NotImplementedError(
                f"{where} and writes its value tracker itself, so the value may show other slots while it plays: "
                "change the value in an animation of its own (ChangeDecimalToValue), before or after it")
        if kind is None or "choice" in props or "translation" in props:
            raise NotImplementedError(
                f"{where} (or follows an expression): its glyphs are slots that show and hide with the value, so "
                f"{_SERVED}. Animate the whole number, or a constant DecimalNumber")
        if kind == "whole":
            apart, unknown = _ends_apart(compiler, w, props, slots)
            if apart or unknown:
                site = getattr(w, "site", None) or (None, None)
                said = [f"its {', '.join(apart)} apart"] if apart else []
                said += [f"where its {', '.join(unknown)} end is not known at compile"] if unknown else []
                fixes = [_one_paint(apart)] if apart else []
                fixes += [_known_end(compiler, w, unknown, slots, props)] if unknown else []
                raise NumberAnimationRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{_name(w)} animates the glyphs of {number!r}, whose value changes on the timeline, and does not "
                    f"end alike on every slot (a slot is a glyph some value shows), {' and '.join(said)}: "
                    f"{_SERVED}. {'. '.join(fixes)}", *site)
            continue
        first = next((c for c in changes if not compiler.before(w, c)), None)
        if first is not None or unwritten or shown is None:
            held = compiler.held(tracker.node, "value", at=w)
            if held is None or shown is None or _shown_slots(follow, held[0]) != shown:
                earlier = f"{_name(first)} at {_at(first)}" if first is not None else step
                raise NotImplementedError(
                    f"{where}, and {earlier} may change its value before: the reveal draws the slots the base value "
                    "shows, not those of the value it plays at. Reveal the number first, then change its value "
                    "(ChangeDecimalToValue), or bring it in whole (FadeIn)")
        if not _ends_as_found(compiler, w, props, slots):
            later = next((c for c in changes if not compiler.before(c, w)), None)
            if later is not None or unwritten:
                after = f"{_name(later)} at {_at(later)}" if later is not None else step
                raise NotImplementedError(
                    f"{where}, and leaves the glyphs it draws unlike the other slots while {after} may change its "
                    "value after: the glyphs other values show would not have its change. Change its value first, "
                    "or animate the whole number")


class NumberAnimationRefused(DiagnosticError, NotImplementedError):
    """A whole-number animation of a number whose value changes, refused by name
    (MANIM_FORM_UNSUPPORTED); a NotImplementedError as the refusal always was."""


def _served(w):
    """The kind of a whole-number animation a number whose value changes is served, matched
    by exact type, never by what a subclass might do: `"whole"` (FadeIn or FadeOut without
    lag_ratio, Indicate, one non-lagged `.animate.set_color` or `.animate.set_opacity`),
    `"reveal"` (Create, Uncreate, Write, Unwrite, DrawBorderThenFill, which draw the base
    value's slots), or None for anything else. Each subject's family must be the SDK's own
    classes (`_sdk_class`): an author's class reached by the animation (a `set_color`,
    `shift` or `move_to` of its own) can add writes the kind does not make."""
    from palladion.animation.creation import Create, DrawBorderThenFill, Uncreate, Unwrite, Write
    from palladion.animation.fading import FadeIn, FadeOut
    from palladion.animation.indication import Indicate
    from palladion.mobject.animate import AnimationBuilder

    if type(w) in (Create, Uncreate, Write, Unwrite, DrawBorderThenFill):
        kind = "reveal"
    elif getattr(w, "lag_ratio", 0):
        return None
    elif type(w) in (FadeIn, FadeOut, Indicate) or (
            type(w) is AnimationBuilder and [n for n, _, _ in w._calls] in (["set_color"], ["set_opacity"])):
        kind = "whole"
    else:
        return None
    return kind if _sdk_built(w) else None


def _sdk_built(w) -> bool:
    """Whether animation `w` and everything it acts on are the SDK's own: no method shadowed
    on the animation or on a handle (an instance's own `changes`, `set_color`, ...), and
    every handle reached from its subjects an SDK class, each checked before any method of
    it is called (an author's `get_family` could hide itself), descending through the SDK's
    own member lists. An author's easing is served: a pure one is traced alike for every
    slot (an impure one, traced once per slot and property, is outside I1)."""
    if _shadowed(w):
        return False
    stack, seen = list(getattr(w, "mobjects", None) or ()), set()
    while stack:
        h = stack.pop()
        if id(h) in seen:
            continue
        seen.add(id(h))
        if not _sdk_class(type(h)) or _shadowed(h):
            return False
        stack.extend(h._submobjects)  # as the SDK's get_family walks it, declaring nothing
    return True


def _shadowed(obj) -> bool:
    """Whether an instance attribute of `obj` shadows a function its class defines (a method
    replaced on one object). The animation arguments (`rate_func`) are values, not methods."""
    import inspect
    import types

    for k, v in vars(obj).items():
        if k == "rate_func" or not callable(v):
            continue
        if isinstance(inspect.getattr_static(type(obj), k, None), (types.FunctionType, staticmethod, classmethod)):
            return True
    return False


def _sdk_object(obj) -> bool:
    """Whether `obj` (a function or class) is the SDK's own, by identity in its module."""
    import sys

    mod = getattr(obj, "__module__", "") or ""
    if not mod.startswith("palladion.") or ".tests" in mod or mod not in sys.modules:
        return False
    found = sys.modules[mod]
    for part in (getattr(obj, "__qualname__", "") or "<none>").split("."):
        found = getattr(found, part, None)
    return found is obj


def _sdk_class(cls) -> bool:
    """Whether `cls` is a class of the SDK's own modules, checked by identity: the module it
    names is a `palladion.` module (not a test's), and that module's attribute at its
    qualified name is `cls` itself."""
    return isinstance(cls, type) and _sdk_object(cls)


def _end_of(compiler, w, node, prop, exprs: bool = False):
    """The components `node.prop` holds once `w` ends, from those it finds (`held`) through
    `w`'s own clips, with those it finds; None for either where not known at compile. With
    `exprs`, a component may be an expression (`held`'s), and a released clip of `w`'s (one
    that suspends a paint that follows a value) leaves what it found."""
    from palladion.timeline.compile import _components, _numbers

    components = _components if exprs else _numbers
    k = getattr(type(node), prop).components
    found = compiler.held(node, prop, at=w, exprs=exprs)
    written = compiler.written.get((id(node), prop), ())
    recs = [(i, r) for i, r in enumerate(written) if r[0] is w or w in r[1]]
    if found is None or not recs:
        return None, found
    clips = node.clips(prop)
    value = found
    for i, (_, _, end, _) in recs:
        if end is None:
            if exprs and len(clips) == len(written) and clips[i].release:
                continue  # absent from its end (it suspends a followed paint): what it found holds
            return None, found
        try:
            value = components((getattr(end, "symbolic", end) if exprs else end)(value), k)
        except (TypeError, ValueError, AttributeError, ArithmeticError):
            return None, found
        except DiagnosticError:
            if not exprs:
                raise
            return None, found  # an end that reads an expression it was given as a number
        if value is None:
            return None, found
    return value, found


def _close(a, b) -> bool:
    return a is not None and b is not None and all(abs(x - y) <= 1e-9 for x, y in zip(a, b, strict=True))


def _same(a, b) -> bool:
    """Whether two ends are one value: each component two numbers within rounding, or one
    expression (equal expressions are one object)."""
    from palladion.expr import Expr

    if a is None or b is None or len(a) != len(b):
        return False
    return all(x is y if isinstance(x, Expr) or isinstance(y, Expr) else abs(x - y) <= 1e-9
               for x, y in zip(a, b, strict=True))


def _ends_apart(compiler, w, props, slots) -> tuple[list, list]:
    """`(apart, unknown)`: the properties `w` does not end alike on every slot, in order (one
    it writes on some slots only, or one whose ends differ), and those whose end on some slot
    the compile cannot read. Alike is one value known at compile: numbers, or one expression
    on every slot (a paint that follows a value, or a rate that does, the same on each glyph,
    ends alike on every slot whatever value it takes)."""
    apart, unknown = [], []
    for prop, nids in props.items():
        if len(nids) != len(slots):
            apart.append(prop)
            continue
        ends = [_end_of(compiler, w, slots[nid].node, prop)[0] for nid in nids]
        if all(_close(e, ends[0]) for e in ends):
            continue
        ends = [_end_of(compiler, w, slots[nid].node, prop, exprs=True)[0] for nid in nids]
        if any(e is None for e in ends):
            unknown.append(prop)
        elif not all(_same(e, ends[0]) for e in ends):
            apart.append(prop)
    return apart, unknown


def _known_end(compiler, w, unknown, slots, props) -> str:
    """What makes the end of `w` on the slots known at compile, for the properties `unknown`
    (its first cause, in this order): another animation writing them that the timeline does
    not order against `w`, which a `Sequential` orders; an earlier animation of them whose end
    the compile cannot read; a base it cannot read, which a setter on the whole number gives
    (`_SETTERS`, for a property that has one); else `w`'s own end, which its rate decides."""
    pairs = [(prop, slots[nid].node) for prop in unknown for nid in props[prop]]
    beside = [a for prop, node in pairs for by, _s, _e in compiler.beside(node, prop, at=w) for a in by]
    if beside:
        other = beside[0]
        return (f"{_name(w)} at {_at(w)} and {_name(other)} at {_at(other)} both write its "
                f"{', '.join(unknown)} at times the timeline does not order against each other (beside each "
                "other in a `Parallel`, however they are pinned): play them one after the other in a "
                "`Sequential`, in the order they run, with a `Wait` for any gap between them")
    starts = [(prop, node) for prop, node in pairs if compiler.held(node, prop, at=w, exprs=True) is None]
    if starts:
        earlier = [r for prop, node in starts for r in compiler.written.get((id(node), prop), ())
                   if r[0] is not w and w not in r[1]]
        if earlier:
            return (f"What each glyph holds before it is not known at compile: an earlier animation of its "
                    f"{', '.join(dict.fromkeys(p for p, _ in starts))} ends where the build cannot read it. Give "
                    "that animation a rate whose value at its end is a number, `rate_func=linear` or one of "
                    "`palladion.rate`'s")
        setters = [_SETTERS[p] for p in dict.fromkeys(p for p, _ in starts) if p in _SETTERS]
        return ("What each glyph holds before it is not known at compile: give the number its "
                f"{', '.join(dict.fromkeys(p for p, _ in starts))} before this animation with a number or one "
                "expression for every glyph" + (f", as {' and '.join(dict.fromkeys(setters))} does" if setters else ""))
    return ("Its own end is not known at compile: give it a rate whose value at its end is a number, "
            "`rate_func=linear` or one of `palladion.rate`'s")


# The setter on a whole number that gives every glyph one base value of a paint property.
_SETTERS = {"fill_opacity": "`num.set_opacity(a)`", "stroke_opacity": "`num.set_opacity(a)`",
            "opacity": "`num.set_opacity(a)`", "fill_color": "`num.set_color(c)`",
            "stroke_color": "`num.set_color(c)`"}


_COLOURS = ("fill_color", "stroke_color")
_OPACITIES = ("fill_opacity", "stroke_opacity", "opacity")


def _one_paint(apart) -> str:
    """The form that gives every glyph of a number one paint, for what ends apart (`apart`,
    property names): the colour forms for a colour, `set_opacity` for an opacity, both where
    both differ, and the property itself named for anything else."""
    forms = []
    if any(p in _COLOURS for p in apart):
        forms.append("one colour, as `num.set_color(c)` paints the whole number, or for a colour that follows "
                     "values `num.set_color((r, g, b))`, its three sRGB channels in [0, 1], each a number or an "
                     "expression")
    if any(p in _OPACITIES for p in apart):
        forms.append("one opacity, as `num.set_opacity(a)` gives every glyph the opacity `a` (a number, or one "
                     "expression for all)")
    rest = [p for p in apart if p not in _COLOURS and p not in _OPACITIES]
    if rest:
        forms.append(f"one {', '.join(rest)} on every glyph, set on the whole number (a number, or one expression "
                     "for all)")
    return f"Before it plays, give every glyph of the number {'; and '.join(forms)}"


def _ends_as_found(compiler, w, props, slots) -> bool:
    """Whether each slot property reveal `w` writes ends on the value it found there (the
    incoming paint, not the base): the slots it does not draw then match those it does."""
    for prop, nids in props.items():
        for nid in nids:
            end, found = _end_of(compiler, w, slots[nid].node, prop)
            if not _close(end, found):
                return False
    return True


def _shown_slots(follow, value):
    """The slots a number of `follow`'s format shows at `value`, or None for a value that
    is not a number."""
    if not isinstance(value, float):
        return None
    from .arrangement import GLYPHS, lay_out
    from .digits import NUMBERS

    layout = lay_out(NUMBERS, value, follow.fmt, dict.fromkeys(GLYPHS, (0.0, 0.0)), buff=0.0)
    return frozenset((p.role, p.slot) for p in layout.placed if p.shown)


class ChangingDecimal(_ValueChange):
    """Manim's `ChangingDecimal`: the number shows `number_update_func(alpha)` as the
    animation plays, `alpha` its progress under the rate function. The function is
    traced once, on the progress as an expression, before the number changes form."""

    def __init__(self, decimal_mob, number_update_func, suspend_mobject_updating: bool = False, **kwargs):
        if not isinstance(decimal_mob, DecimalNumber):
            raise TypeError("ChangingDecimal can only take in a DecimalNumber")
        super().__init__(decimal_mob, suspend_mobject_updating=suspend_mobject_updating, **kwargs)
        self.number_update_func = number_update_func
        file, line = self.site if self.site else call_site()
        what = f"{file}:{line}: ChangingDecimal's number_update_func"
        try:
            self._traced = _number(number_update_func(param(0)), what)
        except (TypeError, ValueError, ArithmeticError) as e:
            raise TypeError(f"{what} is called once with the animation's progress as an expression (it is traced: "
                            f"the engine evaluates it at every frame), and it raised {type(e).__name__}: {e}. Write "
                            "it with palladion.expr's functions (sin, where, ...) in place of math's, and with no "
                            "if/else on the progress") from e
        ends = [self._value_at(self.alpha(p), what) for p in (0.0, 1.0)]
        self.tracker = decimal_mob._animated("ChangingDecimal", _ends(ends))

    def _value_at(self, alpha, what: str = "ChangingDecimal's number_update_func"):
        """The traced function at `alpha`: an expression, or its number where it folds."""
        if not isinstance(self._traced, Expr):
            return self._traced
        v, = substitute([self._traced], {0: alpha})
        try:
            return _number(v, what)
        except ValueError:
            raise
        except TypeError:
            return v

    def changes(self) -> list[Change]:
        return [Change(self.tracker.node, "value", lambda p, cur: (self._value_at(self.alpha(p)), cur[1]))]


class ChangeDecimalToValue(_ValueChange):
    """Manim's `ChangeDecimalToValue`: the number's value goes from what it is when the
    animation starts to `target_number`, `(1 - alpha) · start + alpha · target`."""

    def __init__(self, decimal_mob, target_number, **kwargs):
        if not isinstance(decimal_mob, DecimalNumber):  # Manim reads `decimal_mob.number` first
            raise AttributeError(f"'{type(decimal_mob).__name__}' object has no attribute 'number'")
        target = _number(target_number, "ChangeDecimalToValue's target_number")
        self.target_number = target_number
        super().__init__(decimal_mob, suspend_mobject_updating=kwargs.pop("suspend_mobject_updating", False),
                         **kwargs)
        self.tracker = decimal_mob._animated("ChangeDecimalToValue", _ends([target]))
        self._target = target

    def changes(self) -> list[Change]:
        t = self._target

        def value(p, cur):
            a = self.alpha(p)
            return ((1 - a) * cur[0] + a * t, cur[1])

        return [Change(self.tracker.node, "value", value)]


__all__ = ["ChangingDecimal", "ChangeDecimalToValue"]
