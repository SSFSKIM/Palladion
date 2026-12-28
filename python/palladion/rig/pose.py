"""Poses as values, and an act: poses at their moments, gone through smoothly.

A `Pose` says of some controls what they are and of the rest nothing, so two poses for two arms are one pose, `A | B`. The
controls of a joint are its `turn`, the `swing` of the bone to it, that bone's `stretch` and how far the joint is out of its place, `x`
and `y` (`skeleton`); those of a part made of several drawings are the drawings' weights (`drawings`)."""

from __future__ import annotations

import math
from collections.abc import Mapping as _Mapping
from dataclasses import dataclass
from typing import Callable, Mapping, Sequence

import numpy as np

from palladion import expr as X

from . import against, breath, gaze, waiting
from .forces import ANSWERS, FORCES, GIVES, LEFT, MUCH, WORKS, works
from .places import AT_ONCE, GROUND, STEP, Round, is_amount, is_place, is_rest, shared, stepping, through
from .places import told as _place
from .points import Joint
from .setting_out import BY_HOW_FAR, takes
from .skeleton import SIDES, Reach, Skeleton, _list, _near

#: What a pose calls the side from which a figure is seen that is drawn from several.
TURN = "turn"
#: A control's value where nothing says otherwise.
_REST = {"turn": 0.0, "swing": 0.0, "stretch": 1.0, "x": 0.0, "y": 0.0, "twist": 0.0}
#: What a pose says of a hand besides its place and its drawing (`Controls._held`).
HELD = ("holds", "round", "lies", "with", "aims", "fingers")
_ANGLES = {("number", "turn"), ("number", "nod"), ("number", "tilt")}  # of a head
#: What a pose says of a feeling (`feels`), of a figure with a face; and what is added to it for as long as that lasts, by the name of these controls.
FEELINGS, FELT = ("feels", "hides", "swallows", "trembles"), "felt"


class Controls:
    """What a rig's poses may speak of: the joints and chains of a skeleton, if it has one, and parts made of several drawings,
    each with its drawings' names, the one it is at rest first. `pairs`: names for two parts at once, `{"eyes": ("right eye",
    "left eye")}`. `whole`: names for a whole of parts, each with what may be said of it, `{"face": EXPRESSIONS}` (`expressions`). `rows`: for a part
    whose drawings stand along one value, that value's name and each drawing's place, `{"head": ("turn", {"front": 0, "side": 1})}`.
    `alone`: the one part there is, whose name may be left out. `numbers`: for a whole, the plain numbers it has besides, each with
    what it is at rest, `{"face": {"turn": 0, "blink": 0}}`; two that end in " x" and " y" are said as one, `{"look": (.5, .1)}`. `sees`: the
    whole that has eyes to look at things with, `{"gaze": {"at": clock}}` (`gaze`)."""

    def __init__(self, skeleton: Skeleton | None = None, drawings: Mapping[str, Sequence[str]] | None = None, *,
                 pairs: Mapping[str, Sequence[str]] | None = None, whole: Mapping[str, Mapping[str, Mapping]] | None = None,
                 rows: Mapping[str, tuple[str, Mapping]] | None = None, alone: str | None = None, numbers: Mapping[str, Mapping[str, float]] | None = None, sees: str | None = None):
        self.skeleton = Skeleton({"root": (0, 0)}) if skeleton is None else skeleton
        self.drawings = {p: tuple(d) for p, d in (drawings or {}).items()}
        self.pairs, self.whole = {n: tuple(p) for n, p in (pairs or {}).items()}, dict(whole or {})
        self.rows, self.alone, self.numbers = dict(rows or {}), alone, {n: dict(v) for n, v in (numbers or {}).items()}
        self.sees = sees
        #: The parts that a whole is of.
        self.parts = {n: tuple(self.drawings) for n in self.whole}
        self.parts_of: dict[str, tuple] = {}  # what of a hand can be put on a place (`grips.GRIPS`)
        self.curls: dict[str, tuple] = {}  # of a hand with fingers of its own what a pose says of one alone (`grips.CURLS`)
        self.marks: tuple[str, ...] = ()  # places a drawing bends by: a pose says how far each is out of its own
        self.stances: dict[str, dict] = {}  # how a figure stands in the drawings it has besides its first ones (`stances`): the controls that have it stand so
        self.view: float | None = None  # from which side a figure is seen as it was drawn first, of one that turns
        self.turned: dict[str, str] = {}  # and what of it a pose may turn by itself: "chest turn" and the joint that is of
        self.answers = 0.0  # how much the body does by itself for its hands and feet where no pose says it (`answering`)
        self.left: tuple[str, ...] = ()  # parts whose drawing follows from how the figure stands, where no pose says one
        self.strands: dict[str, tuple] = {}  # chains that hang over things (`draped`): their joints, and over what
        if both := {*self.drawings, *self.pairs, *self.whole} & {*self.skeleton.rest, *self.skeleton.chains}:
            raise ValueError(f"{sorted(both)[0]!r} is a joint or a chain and a part with drawings: a pose would not say which it means")
        for name, expressions in self.whole.items():
            for expression, says in expressions.items():
                self._check(name, expression, says)

    def _check(self, whole: str, expression: str, says) -> None:
        """Refuses an expression that speaks of what the whole has not."""
        if not isinstance(says, _Mapping):
            raise TypeError(f"the expression {expression!r} says how each feature is, {{'mouth': 'smile', ...}}, not {says!r}")
        for part, how in says.items():
            if part in self.numbers.get(whole, {}):  # a number of the whole's own: ears that go up as it is glad
                _number(part, how)
                continue
            if part not in self.drawings and part not in self.pairs:
                raise KeyError(f"the expression {expression!r} speaks of {part!r}, which is no part of a {whole}: {_near(part, (*self.pairs, *self.drawings))}")
            try:
                self._drawing(self.pairs.get(part, (part,))[0], how, _number)
            except (KeyError, TypeError, ValueError) as e:
                raise type(e)(f"the expression {expression!r}: {e.args[0]}") from None

    def pose(self, says: Mapping[str, object] | None = None, figure=None, beside: Mapping[str, object] | None = None, /, **more) -> "Pose":
        """`{"right elbow": angle}` turns what hangs from a joint. A chain's name bends the chain by that angle in all, each of
        its bones by as much, and turns nothing that hangs beside it. `{"back": {"stretch": .7}}` makes its bones that long.
        `{"chest": {"twist": .5}}` turns the shoulders about the back, the left one forward, and `{"hips": {"twist": -.2}}` the hips.
        `{"hips": {"shift": (0, -.4)}}` is a joint out of its place, with all that hangs from it: she crouches, for the feet stay
        where they stand whatever the body does; of a joint there are two of, x is outwards.
        `{"right hand": "fist"}` is a drawing, `{"mouth": {"oh": .6}}` some way to one from the first; `{"face": "happy"}` is
        an expression and `{"face": {"happy": .5, "surprised": .3}}` some way to two. `{"right hand": {"at": (2, 1)}}` is where a hand, a
        foot or a mark is (`places`), `{"gaze": {"at": clock, "head": .3}}` what the eyes are on and how much of the way the head goes with them. What comes later in the dict goes over what came before. `figure`: whose pose it is; its own points
        are meant by their names, and so by a copy's pose for the copy's. `"sit"` alone is how the figure stands in its drawings of that name (`stances`), and what is
        said `beside` it is from there: a turn and a shift are so much more, a stretch so many times what it is, a place and a drawing as said."""
        if isinstance(says, str) and says in self.stances:
            more = self.told({**(beside or {}), **more}, _number, figure)
            placed = {c[0] for c in more if c[1] == "reach"}  # where a hand or a foot is is said as a whole
            out = {c: v for c, v in self.stances[says].items() if not (c[0] in placed and is_place(c[1]))}
            for c, v in more.items():
                out[c] = v if c not in out or not isinstance(c[1], str) or c[1] not in _REST else out[c] * v if c[1] == "stretch" else out[c] + v
            return Pose(out, self, figure)
        if beside is not None:
            raise TypeError(f"a pose is said as one thing; what goes beside it is for a stance that the figure is drawn in, and {says!r} is none")
        if isinstance(says, str) and self.stances and not self.alone:
            raise KeyError(f"the figure is drawn in no stance {says!r}: {_near(says, self.stances)}")
        return Pose(self.told({**({self.alone: says} if self.alone and (isinstance(says, str) or _is_number(says)) else says or {}), **more}, _number, figure), self, figure)

    def told(self, says: Mapping[str, object], number: Callable, figure=None) -> dict:
        """Each control's value in what `pose` takes. `number(name, v)` gives a number as it is kept, or refuses it: a pose's are plain, and
        what a figure is told may be a value to follow (`follows`)."""
        def own(point) -> bool:
            return point.rig is figure if figure is not None else point.rig._controls is self

        out: dict = {}
        if self.alone in self.whole:
            mine = {n: v for n, v in says.items() if n != self.alone and n not in FEELINGS}
            says = {n: v for n, v in says.items() if n not in mine}
            if mine:
                says[self.alone] = {**_told(says.get(self.alone)), **mine}
        elif self.alone:
            mine = {n: v for n, v in says.items() if n in self.drawings[self.alone] or n == self.rows.get(self.alone, ("",))[0]}
            if mine and mine.keys() != {self.alone}:
                says = {n: v for n, v in says.items() if n not in mine} | {self.alone: mine}
        if self.sees and any(n in says for n in FEELINGS):  # what it feels is said beside its face too (`feels`)
            from . import feels

            if "hides" in says and feels.FEELS not in says:
                raise ValueError("hides: how much of what it feels it keeps to itself is said with that, {'feels': 'sad', 'hides': .7}")
            for n in FEELINGS:
                if n in says:
                    out |= feels.told(n, says[n], self.whole[self.sees], number)
            says = {n: v for n, v in says.items() if n not in FEELINGS}
        if gaze.GAZE in says and self.sees:  # it is the face's, and said beside it
            says = {**{n: v for n, v in says.items() if n != gaze.GAZE}, self.sees: {**_told(says.get(self.sees)), gaze.GAZE: says[gaze.GAZE]}}
        for name, v in says.items():
            if name == breath.BREATH and self._has_breath:
                out.update(breath.told(v, number))
                continue
            if name == ANSWERS and name not in self.skeleton.rest and name not in self.skeleton.chains:
                out[MUCH] = number(name, v)
                continue
            if name == waiting.STANDS and name not in self.skeleton.rest and name not in self.skeleton.chains and name not in self.drawings and name not in self.whole:
                out.update(waiting.told(v, number))
                continue
            if name == TURN and self.view is not None or name in self.turned:
                out[self.turned.get(name, TURN), "view"] = number(name, v)
                continue
            if isinstance(v, _Mapping) and (name in self.skeleton.rest or name in self.skeleton.chains) and any(k in v for k in against.WORDS):
                rests = {k: x for k, x in v.items() if k in against.WORDS}
                v = {k: x for k, x in v.items() if k not in against.WORDS}
                if name in self.skeleton.hands_and_feet and "against" not in rests:  # a hand works where it is put, and else at what a pose before had it against
                    v |= {k: rests.pop(k) for k in ("pushes", GIVES) if k in rests and ("at" in v or k == GIVES or not _is_number(rests[k]))}
                    if "pushes" in rests and self.answers:
                        v["pushes"] = rests["pushes"]
                out.update(against.told(name, rests, number))
                if not v:
                    continue
            if name in self.whole:
                out.update(self._expression(name, v, number, own))
                continue
            if name in self.pairs:
                for part in self.pairs[name]:
                    out.update(self._drawing(part, v, number))
                continue
            if name in self.skeleton.rest and isinstance(v, _Mapping) and v.get("hold") and hasattr(v.get("at"), "live") and "holds" not in v and "round" not in v:
                from .holding import Hold

                out.update(self._held(name, {"round": Hold(v["at"])}, figure))  # closed on what it is on, it has hold of that for as long as it is there
            if name in self.skeleton.rest and isinstance(v, _Mapping) and any(k in v for k in HELD):
                out.update(self._held(name, {k: x for k, x in v.items() if k in HELD}, figure))
                v = {k: x for k, x in v.items() if k not in HELD}
                if not v:
                    continue
            if name in self.skeleton.rest and isinstance(v, _Mapping) and any(k in v for k in (*FORCES, GIVES)):
                v = dict(v)
                out.update(works(name, v, self.skeleton, number))
                if not v:
                    continue
            if isinstance(v, _Mapping) and "over" in v and (hung := [c for c in (name, *(f"{side} {name}" for side in SIDES)) if c in self.strands]):
                for c in hung:
                    out.update(self._hangs(c, v["over"]))
                v = {k: x for k, x in v.items() if k != "over"}
                if not v:
                    continue
            if name in self.curls and isinstance(v, _Mapping):
                out.update({(name, ("curl", k)): number(name, x) for k, x in v.items() if k in self.curls[name]})
                v = {k: x for k, x in v.items() if k not in self.curls[name]}
                if not v:
                    continue
            if name in self.drawings:
                if name not in self.skeleton.rest or v is None and name in self.left:
                    out.update(self._drawing(name, v, number))
                    continue
                # What lies on a joint may be called as it: an angle is the joint's, and what is no angle and no stretch is the drawing's.
                limb = {k: x for k, x in v.items() if k in ("turn", "stretch", "shift", "twist", "at", "by")} if isinstance(v, _Mapping) else {} if isinstance(v, str) else v
                if drawn := {k: x for k, x in v.items() if k not in limb} if isinstance(v, _Mapping) else isinstance(v, str) and v:
                    out.update(self._drawing(name, drawn, number))
                if isinstance(limb, dict) and not limb:
                    continue
                v = limb
            if isinstance(v, _Mapping) and "at" in v:
                if name in self.skeleton.chains or name not in self.marks and name not in self.skeleton.rest:
                    raise ValueError(f"{name!r}: `at` is where a hand, a foot or a mark is, one of {_list([*self.skeleton.ends, *self.marks])}")
                out.update(_place(name, v["at"], v.get("by"), own))
                v = {k: x for k, x in v.items() if k not in ("at", "by")}
                if not v:
                    continue
            if name in self.marks:
                if isinstance(v, (str, _Mapping)) or np.shape(v) not in ((2,), (3,)):
                    raise TypeError(f"{name!r} is a mark, and a pose says how far it is out of its place, (x, y), not {v!r}")
                out.update({(name, k): number(name, x) for k, x in zip("xy", v)})
                continue
            if v is None and (name in self.skeleton.rest or name in self.skeleton.chains):
                for j in (name,) if name in self.skeleton.rest else self.skeleton.chains[name]:
                    out.update({(j, k): u for k, u in _REST.items() if k != "twist" or j in self.skeleton.carriers} | {(ANSWERS, (j, LEFT)): 1.0})
                    if j in self.skeleton.hands_and_feet:  # and it is put nowhere any more
                        out.update({**_place(j, None, None, own), **(dict.fromkeys(((ANSWERS, (j, w)) for w in WORKS), 0.0) if self.answers else {})})
                continue
            v = dict(v) if isinstance(v, _Mapping) else {"turn": v}
            if odd := set(v) - {"turn", "stretch", "shift", "twist"}:
                raise ValueError(f"{name!r}: a pose says its turn (a number alone), its stretch, its twist, how far it is shifted and where it is, `at`, not "
                                 f"{sorted(odd)[0]!r}")
            if "twist" in v:
                out[self._turns_about(name), "twist"] = number(name, v.pop("twist"))
            if "shift" in v:
                if name not in self.skeleton.rest:
                    raise ValueError(f"{name!r}: a joint is shifted, one of {_list(self.skeleton.rest)}, and a chain is not")
                if isinstance(v["shift"], (str, _Mapping)) or np.shape(v["shift"]) not in ((2,), (3,)):
                    raise TypeError(f"{name!r}: it is shifted by (x, y), not by {v['shift']!r}")
                out.update({(name, k): number(name, x) for k, x in zip("xy", v["shift"])})
            if name in self.skeleton.rest:
                out.update({(name, k): number(name, x) for k, x in v.items() if k != "shift"})
                continue
            self._known(name)
            bones = [j for j in self.skeleton.find(name) if self.skeleton.parent[j]]
            if "turn" in v:
                out.update({(j, "swing"): number(name, v["turn"]) / len(bones) for j in bones})
            if "stretch" in v:
                out.update({(j, "stretch"): number(name, v["stretch"]) for j in bones})
        return out

    def _hangs(self, name: str, over) -> dict:
        """What a pose says of what a chain hangs over (`draped`)."""
        _, among = self.strands[name]
        if over is not None and over not in among:
            raise KeyError(f"{name!r} can't hang over {over!r}: {_near(over, among) if isinstance(over, str) else _list(among)}")
        return {(name, ("over", k)): float(k == over) for k in among}

    def _held(self, name: str, says: Mapping, figure=None) -> dict:
        """What a pose says of how a hand is held and of what it holds."""
        from . import between
        from .grips import GRIPS as PARTS
        from .hands import LIES
        from .holding import Spot, Thing

        out = {}
        if "with" in says and not isinstance(says["with"], str):  # a place on what it holds
            out[name, ("tip", Spot(says["with"]))] = 1.0
        elif "with" in says:
            part, there = says["with"], ("palm", *self.parts_of.get(name, ()), "wrist")
            if part not in there:
                raise ValueError(f"{name!r}: with= is what of the hand is put there, one of {_list(PARTS)}, not {part!r}" if part not in PARTS else
                                 f"{name!r}: nobody has said where its {part!r} is: `figure.hand({name!r}, {part}=(x, y))`, a place in the picture")
            out |= {(name, ("with", k)): float(k == part) for k in PARTS if k != "palm" and k in there}
        if "fingers" in says:
            out |= {(name, "points"): 0.0} if says["fingers"] is None else {(name, "points"): 1.0, (name, "way"): self._points(name, says["fingers"])}
        if "aims" in says:
            out[name, "aims"] = self._points(name, says["aims"])
        if "holds" in says:
            thing = says["holds"]
            if isinstance(thing, str) and figure is not None and thing in self.skeleton.rest:
                thing = figure[thing]
            if isinstance(thing, Joint):  # the end of something loose, which stays the strand's own
                from .draped import grip

                return out | {(name, "grips"): grip(figure, name, thing)}
            if any(self.strands) or figure is not None and getattr(figure, "_ends_held", 0):
                out[name, "grips"] = 0.0
            if thing is not None and not hasattr(thing, "live"):
                raise ValueError(f"{name!r}: what it holds is a thing of the scene, or None for nothing any longer, not {thing!r}")
            out[name, ("holds", None if thing is None else Thing(thing))] = 1.0
        if "round" in says:
            thing = says["round"]
            if thing is not None and not isinstance(thing, Thing) and not hasattr(thing, "live"):
                raise ValueError(f"{name!r}: what it closes round is a thing of the scene, or None for nothing any longer, not {thing!r}")
            between.ROUND[0] = True
            out[name, ("round", thing if isinstance(thing, Thing) else None if thing is None else Thing(thing))] = 1.0
        if "lies" in says:
            if says["lies"] not in LIES:
                raise ValueError(f"{name!r}: a thing lies {_list(LIES)} the drawing of the hand that is on it, not {says['lies']!r}")
            out[name, "lies"] = LIES[says["lies"]]
        return out

    def _points(self, name: str, v) -> float:
        """The angle of the figure's at which a hand points that is told in words, or as (x, y)."""
        s = self.skeleton
        out = float(s.side[name])
        ways = {"up": (0.0, 1.0), "down": (0.0, -1.0)} | ({"forward": (float(s.profile), 0.0), "back": (-float(s.profile), 0.0)} if s.profile else {"out": (out, 0.0), "in": (-out, 0.0)})
        said = {v: 1.0} if isinstance(v, str) else v
        if isinstance(said, _Mapping):
            if odd := [k for k in said if k not in ("up", "down", "forward", "back", "in", "out")]:
                raise ValueError(f"{name!r}: its fingers point {_list(ways)}, several of these with how much of each, or by (x, y), not {odd[0]!r}")
            said = [sum(m * ways.get(k, (0.0, 0.0))[i] for k, m in said.items()) for i in (0, 1)]
        if len(said) not in (2, 3) or not math.hypot(*said[:2]) > 1e-9:
            raise ValueError(f"{name!r}: {v!r} is no way in the picture for its fingers to point: of a figure that {'is seen from the side' if s.profile else 'faces us'} "
                             f"they point {_list(ways)}, or by (x, y)")
        return math.atan2(float(said[1]), float(said[0]))

    def _turns_about(self, name: str) -> str:
        """The joint by which a body turns about its back where a pose says it of a joint or of a chain: of the back that is the one that carries
        the shoulders."""
        s = self.skeleton
        self._known(name)
        on = [j for j in s.find(name) if j in s.carriers]
        if not on:
            raise ValueError(f"{name!r}: what carries two arms or two legs is twisted about the back, " +
                             (f"one of {_list([*s.carriers, *(c for c, js in s.own.items() if set(js) & set(s.carriers))])}" if s.carriers else "and this figure has none"))
        return on[-1]

    @property
    def _has_breath(self) -> bool:
        return bool(self.skeleton.chains) and not any(breath.BREATH in names for names in (self.skeleton.rest, self.skeleton.chains, self.marks, self.whole, self.drawings, self.pairs))

    def names(self) -> list[str]:
        """All that a pose may speak of."""
        s = self.skeleton
        looks = [gaze.GAZE, *FEELINGS] * bool(self.sees) + [breath.BREATH] * bool(self._has_breath) + [TURN, *self.turned] * (self.view is not None)
        return [n for n in (*s.rest, *s.chains, *self.marks, *self.whole, *looks, *self.pairs, *self.drawings) if n != "root" or len(s.rest) > 1]

    def named(self, name: str) -> tuple[str, ...]:
        """The joints and parts a name stands for, any name a pose may say; for one of a whole's numbers its controls."""
        if name in self.whole:
            return (*self.parts[name], *([name] if name in self.numbers else ()))
        if name in self.marks or name in (gaze.GAZE, *FEELINGS) and self.sees or name == breath.BREATH and self._has_breath or name == TURN and self.view is not None:
            return (name,)
        if name in self.turned:
            return (self.turned[name], "view"),
        if name in self.pairs or name in self.drawings:
            return self.pairs.get(name, (name,))
        if name not in self.skeleton.chains and name not in self.skeleton.rest and (
                some := tuple((w, ("number", n)) for w, among in self.numbers.items() for n in among if name in (n, n.removesuffix(" x").removesuffix(" y")))):
            return some
        self._known(name)
        return self.skeleton.find(name)

    def _expression(self, whole: str, v, number: Callable, own_point: Callable) -> dict:
        names, numbers, out, over = self.whole[whole], self.numbers.get(whole, {}), {}, {}
        own = (*self.parts[whole], *(p for p, two in self.pairs.items() if set(two) <= set(self.parts[whole])))
        for n, much in _told(v).items():
            if n == gaze.GAZE and whole == self.sees:
                over |= gaze.told(much, number, own_point)
                if over[gaze.AT] and "look" not in v:  # an amount beside what it looks at is of this look, and not left of one before
                    over |= {(whole, ("number", f"look {k}")): 0.0 for k in "xy"}
            elif n in numbers:
                over[whole, ("number", n)] = number(n, much)
            elif f"{n} x" in numbers:
                if isinstance(much, (str, _Mapping)) or not hasattr(much, "__len__") or len(much) not in (2, 3):
                    raise TypeError(f"{n!r} is two numbers, (x, y), not {much!r}")
                over.update({(whole, ("number", f"{n} {k}")): number(n, x) for k, x in zip("xy", much)})
            elif n in names:
                much = number(whole, much)
                for part in dict.fromkeys(p for e in names.values() for p in e if p in numbers):  # what another expression has raised goes down again
                    out.setdefault((whole, ("number", part)), 0.0)
                for part, says in names[n].items():
                    if part in numbers:
                        out[whole, ("number", part)] = out.get((whole, ("number", part)), 0.0) + much * _number(part, says)
                        continue
                    for p in self.pairs.get(part, (part,)):
                        for c, w in self._drawing(p, says, _number).items():
                            go = w - self.value_at_rest(c)
                            out[c] = out.get(c, 0.0) + (much * go if go else 0.0)
            elif n in own:
                for p in self.pairs.get(n, (n,)):
                    over.update(self._drawing(p, much, number))
            else:
                there = dict.fromkeys(k.removesuffix(" x").removesuffix(" y") for k in numbers)
                raise KeyError(f"{whole!r} knows no {n!r}: " + _near(n, (*names, *own, *there, *([gaze.GAZE] if whole == self.sees else ()))))
        return {c: v + self.value_at_rest(c) for c, v in out.items()} | over

    def _known(self, name: str) -> None:
        if name not in self.skeleton.chains and name not in self.skeleton.rest:
            try:
                self.skeleton.find(name)
            except KeyError as e:
                parts = "".join(f"; the {what} are {_list(n)}" for what, n in (("parts with drawings", self.drawings), ("marks", self.marks)) if n)
                raise KeyError(e.args[0] + parts) from None

    def _drawing(self, part: str, v, number: Callable) -> dict:
        names, row = self.drawings[part], self.rows.get(part)
        if isinstance(v, _Mapping) and v.keys() == {"drawing"}:
            v = v["drawing"]
        if row is not None:
            along, places = row
            if isinstance(v, _Mapping) and v.keys() == {along}:
                v = v[along]
            if isinstance(v, str) and v in places:
                v = places[v]
            if isinstance(v, (str, _Mapping)):
                raise KeyError(f"{part!r} stands along {along!r}: a pose says where, {{{along!r}: ...}}, or which drawing, one of {_list(names)}, "
                               f"not {v!r}")
            return {(part, ("along", along)): number(part, v)}
        if v is None and part in self.left:
            return {(part, ("drawing", d)): 0.0 for d in names}
        if not isinstance(v, (str, _Mapping)):
            raise TypeError(f"{part!r} is made of drawings, and a pose names one of {_list(names)}, or some with how much of each, not {v!r}")
        given = {v: 1.0} if isinstance(v, str) else {k: number(part, x) for k, x in v.items()}
        if odd := [d for d in given if d not in names]:
            raise KeyError(f"{part!r} has no drawing {odd[0]!r}: {_near(odd[0], names)}")
        if part in self.left:  # what isn't said is left to how the figure stands
            return {(part, ("drawing", d)): given.get(d, 0.0) for d in names}
        return {(part, ("drawing", d)): w for d, w in self.weights(names, given, whole=True).items()}

    @staticmethod
    def weights(names: Sequence[str], given: Mapping, whole: bool = False) -> dict:
        """The drawings' weights where so much of some is wanted. The first has what the others leave; so where it is itself given,
        all of them are, and make 1. `whole`: with those nothing is said of, which are then 0."""
        first, *others = names
        out = {**(dict.fromkeys(others, 0.0) if whole or first in given else {}), **given}
        if first in given:
            total = sum(given.values())
            if isinstance(total, float) and abs(total - 1.0) > 1e-9:
                raise ValueError(f"{first!r} is the drawing the others go from: it has what they leave, {1 - total + given[first]:g} here, not "
                                 f"{given[first]:g}. Say how much of the others")
        else:
            out[first] = 1.0 - sum(v for n, v in out.items())
        return {n: out[n] for n in names if n in out}

    @property
    def rest(self) -> "Pose":
        """Every control as the figure was drawn."""
        out = {(j, k): v for j in self.skeleton.order for k, v in _REST.items() if k != "twist" or j in self.skeleton.carriers}
        out |= {(n, k): 0.0 for n in self.marks for k in "xy"} | {(n, "reach"): 0.0 for n in (*self.skeleton.ends, *self.marks)}
        for p in self.drawings:
            out |= self._drawing(p, None if p in self.left else self.drawings[p][0], _number)
        out |= {(w, ("number", n)): float(v) for w, among in self.numbers.items() for n, v in among.items()}
        out |= dict.fromkeys(((n, "rests") for n in (*self.skeleton.rest, *self.skeleton.chains)), 0.0)
        if self.view is not None:
            out |= {(TURN, "view"): self.view} | {(j, "view"): 0.0 for j in self.turned.values()}
        return Pose(out, self)

    def value_at_rest(self, control) -> float:
        name, what = control
        if name == breath.BREATH and self._has_breath:
            return breath.REST.get(what, 0.0)
        if name == ANSWERS:
            return self.answers if what == "much" else float(what[0] == "rests" and what[1] != "seconds")
        if is_place(what) or is_rest(what) or name in (gaze.GAZE, "holds", FEELINGS[0], FELT) or what == "grips" or what[0] in ("holds", "round", "curl", "over"):
            return Reach.soft if what == "soft" else 0.0
        if isinstance(what, str):
            return (self.view if name == TURN else 0.0) if what == "view" else _REST[what]
        if what[0] == "number":
            return float(self.numbers[name][what[1]])
        return next(iter(self.rows[name][1].values())) if what[0] == "along" else float(name not in self.left and self.drawings[name][0] == what[1])


class Pose(_Mapping):
    """Some controls' values, `{(joint, "turn" | "swing" | "stretch" | "twist" | "x" | "y") or (part, ("drawing", name)): number}`. Never changed:
    every method gives another pose. `figure`: whose own points it means by their names."""

    __slots__ = ("_says", "of", "figure")

    def __init__(self, says: Mapping, of: Controls, figure=None):
        self._says, self.of, self.figure = dict(says), of, figure

    def __getitem__(self, control):
        return self._says[control]

    def __iter__(self):
        return iter(self._says)

    def __len__(self) -> int:
        return len(self._says)

    def __eq__(self, other) -> bool:
        return isinstance(other, Pose) and other.of is self.of and other._says == self._says

    __hash__ = None

    def __or__(self, other) -> "Pose":
        """What `other` says, and this where it says nothing. `other` may be a plain dict, as `pose` takes it."""
        other = other if isinstance(other, Pose) else self.of.pose(other, self.figure)
        self._same(other)
        # Where a hand is and how hard it works there, what the eyes are on and what is felt is said as a whole.
        placed = {c[0] for c in other._says if c[1] == "reach" or c == gaze.AT or c[0] == FEELINGS[0] and c[1][0] == "it"}
        rests = {c[0] for c in other._says if c[1] == "rests"}  # and so is what a part rests on
        whole = lambda c: c[0] in placed and (c[0] in (gaze.GAZE, FEELINGS[0]) or is_place(c[1])) or c[0] == ANSWERS and c[1][0] in placed or c[0] in rests and is_rest(c[1])  # noqa: E731
        return Pose({**{c: v for c, v in self._says.items() if not whole(c)}, **other._says}, self.of, self.figure)

    def __ror__(self, other) -> "Pose":
        """A plain dict first, `{"right hand": {"at": cup}} | girl.pose("sit")`: what this says, and that where this says nothing."""
        return self.of.pose(other, self.figure) | self if isinstance(other, _Mapping) else NotImplemented

    def _same(self, other: "Pose") -> None:
        if other.of is not self.of:
            raise ValueError("the two poses are of two rigs: a pose goes with the joints it was made for")

    def only(self, *names: str) -> "Pose":
        """What it says of these joints, chains and parts."""
        keep: set = set()
        for n in names:
            keep |= {*self.of.named(n), *([n] if n in self.of.strands else ())}
        return Pose({c: v for c, v in self._says.items() if c[0] in keep or c in keep or c[0] == ANSWERS and c[1][0] in keep}, self.of, self.figure)

    def mirrored(self) -> "Pose":
        """Left for right: the same gesture on the other side, and what is in the middle turned the other way. A figure seen from
        the side goes on looking to that side, so its back stays and only its limbs are changed."""
        def swapped(name: str, what) -> str:
            among = (self.of.strands,) if what[0] == "over" else (self.of.skeleton.rest, self.of.marks) if isinstance(what, str) or is_place(what) or what[0] in ("holds", "round", "curl", "against") else (self.of.drawings,)
            for a, b in (SIDES, SIDES[::-1]):
                if name.startswith(a + " ") and any(b + name[len(a):] in names for names in among):
                    return b + name[len(a):]
            return name

        if (mirror := getattr(self.of, "mirror", None)) is not None:  # controls that know their own sides (a solid figure's)
            return Pose(mirror(self._says), self.of, self.figure)
        out = {}
        for (name, what), v in self._says.items():
            if name == ANSWERS and what != "much" and what[0] != waiting.STANDS:
                out[name, (swapped(what[0], "turn"), what[1])] = -v if what[1] == "works x" and not self.of.skeleton.profile else v
                continue
            to = swapped(name, what)
            if isinstance(what, tuple) and (is_place(what) or name == gaze.GAZE) and isinstance(what[1], str):
                what = what[0], swapped(what[1], "turn")
            other_way = what == "x" and (to == name or name in self.of.marks) or what[0] == "by x" or to == name and what in ("turn", "swing") or what[0] == "number" and what[1] in ("turn", "tilt", "look x") or name == FELT and what in (("head", "turn"), ("head", "tilt"))
            if what in ("way", "aims") and not self.of.skeleton.profile:
                v = math.pi - v
            out[to, what] = -v if what == "twist" or what == "view" and name != TURN or other_way and not self.of.skeleton.profile else v
        return Pose(out, self.of, self.figure)

    def __repr__(self) -> str:
        def one(c, v):
            what = "" if c[1] == "turn" else " turn" * (c[0] != TURN) if c[1] == "view" else f" {c[1] if isinstance(c[1], str) else ' '.join(map(str, c[1])) if is_place(c[1]) or is_rest(c[1]) or c[0] == gaze.GAZE else c[1][1]}"
            return f"{c[0]}{what} {math.degrees(v):.4g} deg" if c[1] in ("turn", "swing", "twist", "view", *_ANGLES) else f"{c[0]}{what} {v:.4g}"

        return "<Pose " + ", ".join(one(c, v) for c, v in self._says.items()) + ">"


def mix(a, b, share: float):
    """The pose on the way from `a` (0) to `b` (1), or past either; what only one of them says goes to and from its rest. Or the way of
    walking between two, a `Gait` or a `Paces`."""
    if not isinstance(a, Pose):
        from .paces import mix as between

        return between(a, b, share)
    a._same(b)
    at = a.of.value_at_rest

    def told(p: Pose, other: Pose, c) -> float:
        """What `p` says of a control. A hand that it has at no place, it has at the other's by nothing."""
        lone = is_place(c[1]) and c[1] not in ("reach", "soft") and not (p.get((c[0], "reach")) and is_amount(c[1])) or is_rest(c[1]) and c[1] != "rests" and not p.get((c[0], "rests"))
        return p.get(c, other.get(c) if lone else at(c))

    return Pose({c: (1 - share) * told(a, b, c) + share * told(b, a, c) for c in {**a._says, **b._says}}, a.of, a.figure)


def _told(v) -> dict:
    """What is said of a whole: an expression's name, or several things with how much of each."""
    return {} if v is None else {v: 1.0} if isinstance(v, str) else dict(v)


def follows(name: str, v):
    """A number, or a value that changes, as a control follows it."""
    if isinstance(v, X.Expr):
        return v
    if not _is_number(v):
        raise TypeError(f"{name!r}: it is set to a number or to a value that it follows (`t.value`), not to {v!r}")
    return float(v)


def _is_number(v) -> bool:
    return not isinstance(v, bool) and isinstance(v, (int, float, np.integer, np.floating)) and math.isfinite(v)


def _number(name: str, v) -> float:
    if not _is_number(v):
        raise TypeError(f"{name!r}: a pose holds plain numbers and drawings' names, not {v!r}; a control that follows a value is set "
                        "on the rig itself")
    return float(v)


# -- an act ----------------------------------------------------------------------------------


@dataclass(frozen=True)
class Way:
    """One control through an act: its values at `times`, and how fast it changes there. Between two it goes on a cubic, so
    it never stops at a pose it only passes; it does stop where it turns back and never goes beyond a pose. `first`: from when until when it
    goes to its first pose."""

    times: np.ndarray
    values: np.ndarray
    slopes: np.ndarray
    first: tuple | None = None

    def __call__(self, t):
        x, y, m = self.times, self.values, self.slopes
        t = np.clip(np.asarray(t, dtype=float), x[0], x[-1])
        i = np.clip(np.searchsorted(x, t, "right") - 1, 0, max(len(x) - 2, 0))
        if len(x) == 1:
            return np.broadcast_to(y[0], t.shape) + 0.0
        h = x[i + 1] - x[i]
        v = (t - x[i]) / h
        return (y[i] * (1 + 2 * v) * (1 - v) ** 2 + h * m[i] * v * (1 - v) ** 2 + y[i + 1] * v * v * (3 - 2 * v)
                + h * m[i + 1] * v * v * (v - 1))

    def parts(self) -> list[tuple]:
        """The stretches in which it moves: (from, until, the value it goes to, the three coefficients of its rate), the rate
        being ((c u + b) u + a) u at the share u of the stretch: what a tween takes."""
        out = []
        for i in range(len(self.times) - 1):
            go, h = self.values[i + 1] - self.values[i], self.times[i + 1] - self.times[i]
            if go:  # where two values are equal both slopes are 0, and it stands
                p, q = float(self.slopes[i] * h / go), float(self.slopes[i + 1] * h / go)
                out.append((float(self.times[i]), float(self.times[i + 1]), float(self.values[i + 1]), (p, 3 - 2 * p - q, p + q - 2)))
        return out


#: How animation goes from one stand to another, for `act(push=1)`: this share of the way back before it goes and past where it
#: stops, the longest those take in seconds, and how long a move has to last to have all of the one before it.
BACK, PAST, WIND, SETTLE, LONG = .13, .10, .24, .36, .55
#: How long before the moment at which it lies there what hangs over things is thrown (`draped`): less than half a second in the air.
THROWN = .42
#: How long a hand stands where it takes something or puts it down, in seconds.
STANDS = .08


def act(keys: Mapping[float, Pose], start: Pose, *, overlap: float | Mapping[str, float] = 0.06, push: float = 0.0,
        about: Mapping[str, tuple] | None = None, arc: float = 1.0, within: float | Mapping[str, float] | None = None,
        begins: Mapping[float, float] | None = None, drawn: Mapping[str, float] | None = None, stops: Sequence[tuple] = (),
        loaded: Sequence[tuple] = ()) -> dict:
    """Each control's `Way` through the poses at their seconds, from `start`, which says at 0 all that the keys speak of. A
    control goes through the poses that name it. What stands further out on a limb comes later, by `overlap` seconds a joint:
    a wave runs through the arm, and the act ends when its last joint has come. As a dict `overlap` names chains, for so
    much a joint, and joints and parts, for how much later they are: `{"mouth": .06}` for a mouth that follows the eyes, `{"eyes": -.1}` for eyes that
    lead; no earlier than halfway to a moment from the act's start. Of two names for one part the narrower counts. A pose at 0 is how the act begins, whole.

    `push` above 0 moves as animation does: what has stood goes back a little before it goes, and what comes to stand is at its
    pose on its moment, goes on past it and settles, for which the act goes on after its last pose. Poses it only passes, and
    those it turns back at, are as they were given. 1 is the usual amount.

    A hand that a pose has at a place is there on the moment, whatever the overlap, and goes from place to place in an arc round its
    shoulder, `about` by the hand's name; `arc` 0 is straight. A foot that a stance (`stances`) has elsewhere on the ground steps there, one after the other;
    `arc` 0 has them slide.

    `within`: how long a change takes at most, or `BY_HOW_FAR` (`setting_out`). Before it the control stands where it was, so that what isn't moving is still; as a dict by
    joint, chain or part, and `...` for all others. A pose that it only passes, going on the same way, it goes through where it would stand there
    for less than that. 0: it changes at its moment, and so does a pose whose way begins there. `begins`: for a pose's moment, or that and a control
    or a hand, `(1.2, c)`, when the way to it begins, which goes before `within`. `drawn`: how long the changes between a part's drawings take where
    `within` doesn't name the part, for the joint that it may lie on has times of its own; with 0 they are at the moment, whatever comes after its joint.
    `stops`: `(moment, hand)` where a hand takes or puts down something, or a
    moment and one control: all of it is there on the moment, stands a little, and neither goes past the place nor back from it. `loaded`: `(moment, hand)` where a hand works against something: neither does it there, for what it has hold of would go along."""
    if not keys:
        raise ValueError("an act has at least one pose at a moment")
    if not (isinstance(push, (int, float)) and math.isfinite(push) and push >= 0):
        raise ValueError(f"push: how much it goes back before and past after, 0 for not at all and 1 as usual, not {push!r}")
    moments = sorted(keys)
    if moments[0] < 0:
        raise ValueError(f"an act's first pose is at {moments[0]:g} seconds, before it begins")
    of = start.of
    for p in keys.values():
        start._same(p)
    keys, start, jumps = through(keys, start)
    late = depth(of.skeleton)
    by_part = lambda given: {p: v for n, v in sorted(given.items(), key=lambda g: -len(of.named(g[0]))) for p in of.named(n)}  # noqa: E731
    if isinstance(overlap, _Mapping):  # a chain's says how much later each joint is, any other name's how much later it is itself
        chains = {n: v for n, v in overlap.items() if n in of.skeleton.chains}
        alone = by_part({n: v for n, v in overlap.items() if n not in chains})
        # Of a stretch of another chain, a forearm, it is so much more or less for the joints there.
        more = {j: v - chains.get(late[j][0], 0.0) for n, v in chains.items() if not of.skeleton.own[n] for j in of.skeleton.find(n)}
    at_most = by_part({n: v for n, v in within.items() if n is not ...}) if isinstance(within, _Mapping) else {}
    others = within.get(...) if isinstance(within, _Mapping) else within
    long = takes(of.skeleton, keys, start, of.value_at_rest, about or {}) if BY_HOW_FAR in (others, *at_most.values()) else None
    slides = against.sliding(of.skeleton, keys, start) if any(c[1] == "rests" for p in (start, *keys.values()) for c in p) else None
    out, begins, rests, stops = {}, begins or {}, set(), set(stops)  # at which moments a hand has stood that the poses don't have standing
    for c in dict.fromkeys(c for t in moments for c in keys[t]):
        x, y, first, still, last = [0.0], [start.get(c, of.value_at_rest(c))], None, set(), 0.0
        # A number of a part has times of its own if they are told, by the control or by its name alone.
        own = c, c[1][1] if isinstance(c[1], tuple) and c[1][0] == "number" else c, c[0]
        drawing = isinstance(c[1], tuple) and c[1][0] in ("drawing", "along")
        longest = next((at_most[n] for n in own if n in at_most), drawn[c[0]] if drawing and c[0] in (drawn or ()) else others)
        breathes = c[0] == breath.BREATH and of._has_breath
        longest, behind = breath.TURNS if breathes and longest is None else longest, 0.0
        chain, k = ("", 0) if is_place(c[1]) or is_rest(c[1]) or c[1] == "view" or drawing and longest == 0 else late.get(c[0], ("", 0))
        if isinstance(overlap, _Mapping):
            behind = alone[told] if (told := next((n for n in own if n in alone), None)) is not None else k * chains.get(chain, 0.0) + sum(v for j, v in more.items() if late[j][0] == chain and 0 < late[j][1] <= k)
        else:
            behind = k * overlap
        said_long = longest
        over, takes_hold = isinstance(c[1], tuple) and c[1][0] == "over", c[1] == "grips"
        if over or takes_hold:  # what is thrown flies, what is let go of falls at once, and so a hand takes hold and lets go
            chain, behind, said_long = "", 0.0, 0.0 if takes_hold else longest
        for t in moments:
            if c in keys[t]:
                if t == 0:
                    y[0] = keys[t][c]
                else:
                    longest = (THROWN if said_long in (None, BY_HOW_FAR) else said_long) if over and keys[t][c] else 0.0 if over else long(c, t) if said_long is BY_HOW_FAR else said_long
                    rested, rests_there, rubs = slides(c, t) if slides else (False, False, 0.0)
                    if rubs and said_long is BY_HOW_FAR:
                        longest *= 1 + against.SLOWER * rubs
                    stop = (t, c[0]) in stops or (t, c) in stops
                    works = (t, c[0]) in loaded or len(y) > 1 and (last, c[0]) in loaded
                    v, there, last = keys[t][c], t if stop else max(t + behind, .5 * t), t
                    leaves, said = None, next((begins[k] for k in ((t, c), (t, c[0]), t) if k in begins and (k != (t, c[0]) or is_place(c[1]))), None)
                    if said == t:  # it is held until then
                        leaves, there = t - STEP, t
                    elif said is not None:
                        leaves = max(said + behind, .5 * said)
                    elif longest == 0:
                        leaves = there - STEP
                    elif longest is not None:
                        # A pose it only passes, on its way, it goes through where a stop would be shorter than the way: that is a hitch.
                        passes = len(y) > 1 and (y[-1] - y[-2]) * (v - y[-1]) > 0 and not is_place(c[1])
                        leaves = None if passes and there - longest - x[-1] < longest else there - longest
                    if leaves is not None and leaves > x[-1] + 1e-6:
                        x.append(leaves), y.append(y[-1])
                        if is_place(c[1]):
                            rests.add(leaves)
                    there = max(there, x[-1] + 1e-3)
                    if works:
                        still.add(x[-1])
                    if rested:  # what lies on something doesn't go back before it goes, nor on past where it comes to
                        still.add(x[-1])
                    if rests_there:
                        still.add(there)
                    first = first or (x[-1], there)
                    if rubs and there - x[-1] > .2 and v != y[-1]:  # it comes out of its place late, and then goes the faster
                        x.append(x[-1] + .6 * (there - x[-1])), y.append(y[-1] + max(.65 - .7 * rubs, .1) * (v - y[-1]))
                    x.append(there), y.append(v)
                if t and (stop or (t, c[0]) in loaded):
                    still.add(x[-1])
                if t and stop:
                    if t not in jumps.get(c, {}) and (after := next((u for u in moments if u > t and c in keys[u]), None)) is not None:
                        x.append(x[-1] + min(STANDS, .25 * (after - t))), y.append(y[-1])
                        still.add(x[-1])
                if t in (to := jumps.get(c, {})):
                    x.append(x[-1] + AT_ONCE), y.append(to[t])
        if push and not (breathes or over or takes_hold) and not ((is_place(c[1]) or is_rest(c[1])) and is_amount(c[1])):
            x, y = _pushed(x, y, push * (1.0 if isinstance(c[1], str) and not is_place(c[1]) else .5), still)
        x, y = np.array(x), np.array(y)
        out[c] = Way(x, y, _slopes(x, y), first)
    out |= shared({c: w for c, w in out.items() if c[1][0] == "on"})
    for name, at in (about or {}).items() if arc else ():
        if (name, "at x") in out:
            x, y = (out[name, k] for k in ("at x", "at y"))
            t = np.union1d(x.times, y.times)
            if len(t) == len(x.times) == len(y.times):
                out[name, "at x"], out[name, "at y"] = (Round(x, y, at, arc, k, rests) for k in (0, 1))
    return stepping(out, of.skeleton, arc) if arc and any(c[1] == ("on", GROUND) for c in out) else out


def _pushed(x: list, y: list, push: float, still=()) -> tuple[list, list]:
    """The moments and values with those before each start and after each stop. A drawing goes half as far as a joint. `still`: the moments at which it
    neither goes back before it leaves nor past where it comes to."""
    n, xs, ys = len(x), [x[0]], [y[0]]
    for i in range(n - 1):
        go, long = y[i + 1] - y[i], x[i + 1] - x[i]
        if abs(long - STEP) < .5 * STEP:
            go = 0  # at once
        if go and (i == 0 or y[i] == y[i - 1]):  # it has stood
            much = min(max((long - .12) / (LONG - .12), 0.0), 1.0)
            if much and x[i] not in still:
                xs.append(x[i] + min(.38 * long, WIND)), ys.append(y[i] - BACK * push * much * go)
        xs.append(x[i + 1]), ys.append(y[i + 1])
        if go and x[i + 1] not in still and (i == n - 2 or y[i + 2] == y[i + 1]):  # it comes to stand
            room = min(SETTLE, (x[i + 2] - x[i + 1]) * .9 if i < n - 2 else SETTLE)
            much = min(room / SETTLE, 1.0) * min(long / .3, 1.0)
            xs += [x[i + 1] + .32 * room, x[i + 1] + room]
            ys += [y[i + 1] + PAST * push * much * go, y[i + 1]]
    return xs, ys


def depth(skeleton: Skeleton) -> dict[str, tuple[str, int]]:
    """How far out on its chain each joint stands, 0 for the first that the chain moves."""
    return {j: (c, k) for c, js in skeleton.own.items() for k, j in enumerate(j for j in js if skeleton.parent[j])}


def _slopes(x: np.ndarray, y: np.ndarray) -> np.ndarray:
    """0 at both ends and at every turning point; elsewhere such that the cubic never passes a value (Fritsch, Carlson)."""
    out = np.zeros_like(y)
    if len(x) > 2:
        h, m = np.diff(x), np.diff(y) / np.diff(x)
        a, b = 2 * h[1:] + h[:-1], h[1:] + 2 * h[:-1]
        same = m[:-1] * m[1:] > 0
        safe = np.where(same, m[:-1], 1.0), np.where(same, m[1:], 1.0)
        out[1:-1] = np.where(same, (a + b) / (a / safe[0] + b / safe[1]), 0.0)
    return out
