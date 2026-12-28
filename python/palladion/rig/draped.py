"""What of a figure hangs over something, `rig.drapes(...)`: how a strand (`strand`) is a figure's, what its poses say of it, over what it lies and which hand has hold of it.

The chain's own joints and springs go on under it as if nothing were: a scarf that hangs is what it was. From when it is thrown until it has come down again the strand has the joints
instead, and what is drawn on the chain is on two layers, its own drawing on the side that hangs down before the ridge, and one that shows its back on the side that comes up behind."""

from __future__ import annotations

import math
from typing import Iterable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.ir import schema_fb as fb
from palladion.mobject.copying import Named
from palladion.mobject.handle import Mobject
from palladion.mobject.style import drawn
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold
from palladion.timeline.stepped import Stepped

from .loose import Stage
from .parts import outlines
from .points import Joint, Place
from .reads import Pair, write
from .skeleton import _list
from .spring import Spring
from .strand import AWAKE, GRASP, JOINT, ON, REST, S, Ribbon, Ridge, Rope, lies, shown, step

#: The spring that says how fast a strand falls that hangs on none: one of its length swings to and fro in a second or so.
FALLS = Spring(1.5, .4)
#: It falls as fast as this part of its length swings on its spring, as what lands does (`landing.SWINGS`).
SWINGS = 6
#: How much more the air brakes what goes fast: a strand that falls by its own length comes to so little of its weight.
GUST = .3
#: A strand's first bone that is shorter than this share of the others only ties it on, and nothing of it is drawn along it.
TIES = .5
#: How far what it hangs over stands out towards us, and how thick a fold is over a place, in shares of the strand's length.
OUT, THICK = .1, .012
#: How far its crest is over where it is held, of its length, when what hangs from it comes before what covers that.
RISEN = .1
#: How light its back is against its face.
BACK = .55
#: How much of its wrist's width a hand has room for in it.
ROOM = .6
#: How dark the shadow is that its hanging side throws on the other one, and how soft and how far down that lies, of its length.
SHADE, SOFT = .5, .012


class Over(NamedTuple):
    """Something that a strand can hang over: what a pose calls it; two places, or one and how wide its crest is there; how far it stands out and how thick the fold is, None as usual; and what share of the
    strand is on the side of its first joint."""

    name: str
    a: object
    b: object
    wide: float | None
    out: float | None
    thick: object
    at: float | None


class Draped(NamedTuple):
    """A chain of a figure that hangs over things: its joints, whether the first is held by the figure, over what, friction, how fast it falls, and how high the floor is; its values: how it lies in the scene, where its springs have each
    joint and how far that is turned, the two layers as they are drawn, how much of it lies before its crest, and where each joint was in the frame before and how far turned; from where to where each path on it goes, in its own ways of bending; and the hands
    that some pose has take hold of it."""

    joints: tuple
    held: bool
    over: tuple
    rub: float
    falls: float | None
    ground: object
    state: tuple
    hung: tuple
    turned: tuple
    front: tuple
    behind: tuple
    crest: ValueTracker
    was: tuple
    before: object
    spans: dict
    hands: list


class Drapes:
    """What `figure.Rig` can do with strands."""

    def drapes(self, chain: str, over: Mapping[str, object], *, rub: float = 1.0, out: float | None = None, thick: float | None = None, at: float | None = None,
               falls: float | None = None, back: float | Mobject | Sequence[Mobject] = BACK, before: str | Mobject | None = None,
               ground: float | None = None) -> "Drapes":
        """Has a chain hang over things as cloth does, folded over a ridge that is before the figure or beside it: `hedda.drapes("scarf", {"nose": (face["nose"], .2)})`, and in a pose
        `{"scarf": {"over": "nose"}}`: it is thrown up, comes down over her nose at that moment, and its end swings over and hangs before her face. `{"scarf": {"over": None}}` lets it fall.
        It goes along with what it lies on, slides when that is tipped, or when one side is much the heavier, and falls off its end.

        `over`: what there is to hang over, by the names that poses call it: a pair of places, joints and marks by their names or things that are followed, between which the ridge runs, a
        strap over `("left elbow", "left hand")`; one place and how wide the crest is there, the nose; or a thing that is long, a rail, a chair's back, which it goes behind and comes over: put
        that before the strand's back, `rail.set_order(in_front_of=towel["towel behind"])`. A chain that begins with the figure's first joint and carries nothing else is loose at both ends,
        a towel; else its first joint holds it, a scarf round a neck. `at`: how much of it is then on the side of its first joint, half unless said; of one that is held, more than it needs to get there.

        `rub`: friction, .3 is silk on a rail, 1 wool on wool. `out`: how far the ridge stands out before the figure, and `thick` how thick the fold is, in the figure's units. `falls`: how fast it falls, in
        units per second squared; by its spring unless said. `back`: how light its back is against its face, or a drawing of the back, or several, as they lie on the face when it hangs down.
        `before`: what of the figure lies over where it is held and under what hangs from the ridge, a scarf's own turn round the neck. `ground`: how
        high in the scene the floor is on which it comes to lie when it falls.

        `{"right hand": {"at": "scarf end", "holds": "scarf end"}}`, a joint of it, has a hand take hold there, and `{"holds": None}` lets it go."""
        if not isinstance(over, Mapping) or not over:
            raise TypeError(f"drapes: over= says what {chain!r} can hang over and what poses call that, {{\"rail\": rail}}, not {over!r}")
        if self._views is not None:
            raise ValueError(f"drapes: {self!r} is drawn from several sides, and a strand hangs on a figure that is seen from one side")
        if rub < 0 or at is not None and not 0 < at < 1:
            raise ValueError(f"drapes: rub is 0 or more and at between 0 and 1, not {rub} and {at}")
        s = self.skeleton
        for name in self._sided(chain):
            names = tuple(s.along(name))
            held = s.parent[names[0]] is not None or sum(p == names[0] for p in s.parent.values()) > 1 or any(on == names[0] for on in (self._on_joints()))
            long = [math.hypot(*s.bone(j)) for j in names[1:]]
            if len(long) > 2 and long[0] < TIES * sum(long[1:]) / len(long[1:]):
                names, held = names[1:], True
            if len(names) < 4:
                raise ValueError(f"drapes: {name!r} has {len(names)} joints, too few to fold: some six or more along it")
            if name in self._strands:
                raise ValueError(f"drapes: what {name!r} can hang over is said once, all of it")
            side = name[:-len(chain)]
            n = len(names)
            rest = Ribbon([s.rest[j] for j in names]).rest
            pairs = lambda v: tuple(self._own(Pair(*p)) for p in v)  # noqa: E731
            self._strands[name] = Draped(names, held, tuple(self._ridge(k, v, side, out, thick, at) for k, v in over.items()), float(rub), falls, ground, pairs([(0.0, 0.0)] * ((JOINT * n + REST + GRASP * n + 1) // 2)),
                                         pairs([s.rest[j] for j in names]), tuple(self._own(ValueTracker(0.0)) for _ in names), pairs(rest), pairs(rest), self._own(ValueTracker(0.0)), pairs([*(s.rest[j] for j in names), *[(0.0, 0.0)] * n]), None if before is None else before if isinstance(before, str) else Named(before), {}, [])
            self._controls.strands[name] = names, tuple(over)
            self._relaid(name)
            self._backed(name, back)
        self._before_edit(self)
        self._unsettled = True
        return self

    def _on_joints(self) -> Iterable[str]:
        from .parts import Carried

        return (m._joint.name for m in self.get_family() if isinstance(m, Carried))

    def _ridge(self, name: str, what, side: str, out, thick, at) -> Over:
        """What an author has said that a strand can hang over."""
        def place(v):
            if isinstance(v, Place) and v.rig is self._itself:
                v = v.name
            if isinstance(v, str):
                v = v if v in self._places or side + v not in self._places else side + v
                if v not in self._places:
                    self._unknown(v)
                return v
            if isinstance(v, Mobject):
                return Named(v.__dict__.get("_real", v))
            raise TypeError(f"drapes: {name!r} is between two places of the figure or things, or one and how wide it is there, not {v!r}")

        if isinstance(what, tuple) and len(what) == 2:
            a, b = what
            if isinstance(b, (int, float)):
                return Over(name, place(a), None, float(b), out, thick, at)
            return Over(name, place(a), place(b), None, out, thick, at)
        if isinstance(what, Mobject):
            return Over(name, Named(what.__dict__.get("_real", what)), None, None, out, thick, at)
        raise TypeError(f"drapes: {name!r} is a pair of places, a place and how wide its crest is, or a thing that is long, not {what!r}")

    # -- how it is drawn -------------------------------------------------------------------
    def _draped(self, names: Sequence[str]) -> Draped | None:
        """The strand of the chain that goes by these joints."""
        return next((d for d in self._strands.values() if tuple(names[-len(d.joints):]) == d.joints), None)

    def _ribbon(self, d: Draped, half: float, layer: tuple) -> tuple:
        way = Ribbon([self._rest(j) for j in d.joints], half)
        return way, [(t.node.read("value", 0) - float(x), t.node.read("value", 1) - float(y)) for t, (x, y) in zip(layer, way.rest)]

    def _relaid(self, name: str) -> None:
        """What lies on the chain already bends as a strip from here on."""
        for (on, asked, *more), laid in [*self._laid.items()]:
            if on != name or laid.st is not None or more:
                continue
            names = self._along(name)
            way, moves, tip = self._way_along(names, asked, laid.takes, self._rest)
            how = self._new_way(name, way, moves, self._of_way(name), laid.how)
            self._moved_by[how] = names, tip, 0.0
            self._bend(self._still(laid), how, put=write)

    def _backed(self, name: str, back) -> None:
        """Lays what shows the back of a strand right under what is drawn on it."""
        d, parts = self._strands[name], self._along_chain.get(name, ())
        if not parts:
            raise ValueError(f"drapes: nothing is drawn on {name!r} yet: add what lies along it first")
        drawn = {id(h): o for laid in self._laid.values() for h, o in laid.paths}
        from palladion.mobject.layer import Layer

        first = parts[0]
        holder = self._within(first) or self
        half = max(self._wide(name, len(d.joints)))
        if isinstance(back, (int, float)):
            copies, pairs = [m.copy() for m in parts], []
            for m, c in zip(parts, copies):
                pairs += [(h, drawn[id(o)]) for o, h in zip(outlines(m), outlines(c)) if id(o) in drawn]
                c.set_brightness(float(back))
        else:
            copies = [back] if isinstance(back, Mobject) else list(back)
            pairs = None
        # What hangs before it throws its shadow on it, close by, and on nothing else: that is painted where the back is.
        shades, dark = [m.copy() for m in parts], []
        for m, c in zip(parts, shades):
            dark += [(h, drawn[id(o)]) for o, h in zip(outlines(m), outlines(c)) if id(o) in drawn]
            c.set_brightness(0)
        long = sum(math.hypot(*self.skeleton.bone(j)) for j in d.joints[1:])
        shade = Layer(*shades, opacity=SHADE, blur=SOFT * long).shift((0, -SOFT * long, 0))
        shade.node.blend = fb.BlendMode.Atop
        veil = Layer(*copies, shade)
        veil.node.isolate = True
        them = [*holder._submobjects]
        them.insert(next(i for i, m in enumerate(them) if m is first), veil)
        holder._set_members(them)
        if pairs is None:
            pairs = self._as_drawn([h for m in copies for h in outlines(m)])
        way, moves = self._ribbon(d, half, d.behind)
        how = self._new_way(name, way, moves, set())
        self._moved_by[how] = self._along(name), None, 0.0
        self._behind_how.add(how)
        self._bend(pairs, how)
        self._bend(dark, next(l.how for (on, _, *more), l in self._laid.items() if on == name and l.st is None and not more))
        d.spans[how], d.spans[None] = [*pairs], [*dark]
        self._drawn[f"{name} behind"] = veil
        n = len(d.joints)
        awake = d.state[(JOINT * n + AWAKE) // 2].node.read("value", (JOINT * n + AWAKE) % 2)
        veil.set_opacity(X.where(awake > 0, 1.0, 0.0))

    # -- how it moves ----------------------------------------------------------------------
    def _strand_joint(self, joint: str) -> tuple | None:
        """The values that keep where a joint's springs have it that a strand moves."""
        for d in self._strands.values():
            if joint in d.joints and not (d.held and joint == d.joints[0]):
                k = d.joints.index(joint)
                return d.hung[k], d.turned[k]
        return None

    def _keeps_hung(self, hung: tuple, kind: str, v: tuple) -> tuple:
        at, turned = (t.node for t in hung)
        if kind == "place":
            write(at, "value", tuple(v))
            return at.read("value", 0), at.read("value", 1)
        write(turned, "value", (v[0], 0.0))
        return (turned.read("value", 0),)

    def _place_in_scene(self, stage: Stage, of) -> tuple:
        if isinstance(of, str):
            node = self._places[of].node
            return stage.out(node.read("translation", 0), node.read("translation", 1))
        x, y, _ = of.it.live.get_center()
        return x, y

    def _crest(self, stage: Stage, size, over: Over, long) -> tuple:
        """Where a ridge is in the scene, its two ends, how far it stands out, how thick the fold is over it and how much it is a point."""
        thick = THICK * long if over.thick is None else over.thick * size
        out = OUT * long if over.out is None else over.out * size
        if over.b is not None:
            return (*self._place_in_scene(stage, over.a), *self._place_in_scene(stage, over.b)), out, thick
        if over.wide is not None:
            x, y = self._place_in_scene(stage, over.a)
            if isinstance(over.a, str):
                a = self._places[over.a].node.read("angle")
                (dx, dy), (ox, oy) = stage.out(X.cos(a), X.sin(a)), stage.out(0.0, 0.0)
                dx, dy = dx - ox, dy - oy
            else:
                it = over.a.it.rig if isinstance(over.a.it, Place) else over.a.it  # a face's nose is turned as the face is
                node = it.node if it.node is not None else next((m.node for m in it.get_family() if m.node is not None), None)
                dx, dy = (1.0, 0.0) if node is None else (node.read_world(0), node.read_world(1))
            half = .5 * over.wide * size / X.sqrt(dx * dx + dy * dy + 1e-18)
            return (x - half * dx, y - half * dy, x + half * dx, y + half * dy), out, thick
        from .contact import capsules

        found = capsules(over.a.it.get_family(), 0.0)
        if not found:  # it may come on the scene later
            found, self.__dict__["_ridges_off"] = capsules(over.a.it.get_family(), 0.0, off=True), True
        if not found:
            raise ValueError(f"drapes: {over.a.it!r} is nothing that hangs could lie on: it draws no outline. Say two places on it")
        from .contact import at_first

        far = lambda c: (at_first(c.a[0] - c.b[0], 0.0)) ** 2 + (at_first(c.a[1] - c.b[1], 0.0)) ** 2  # noqa: E731
        c = max(found, key=far)
        return (*c.a, *c.b), X.maximum(c.ra, c.rb) if over.out is None else out, X.minimum(c.ra, c.rb) + thick

    def _write_strands(self, stage: Stage) -> None:
        """The strands' steps, and what is seen of them."""
        for name, d in self._strands.items():
            self._write_strand(name, d, stage)

    def _write_strand(self, name: str, d: Draped, stage: Stage) -> None:
        n, s = len(d.joints) - 1, self.skeleton
        read = lambda t: (t.node.read("value", 0), t.node.read("value", 1))  # noqa: E731
        a, b, c_, d_ = (self.node.read_world(i) for i in (0, 1, 4, 5))
        det = a * d_ - b * c_
        size = X.sqrt(abs(det) + 1e-18)
        bones = [math.dist(s.rest[p], s.rest[q]) for p, q in zip(d.joints, d.joints[1:])]
        long = [l * size for l in bones]
        spring = self._loose[d.joints[-1]][1] if d.joints[-1] in self._loose else FALLS
        falls = (math.tau * spring.frequency) ** 2 * sum(long) / SWINGS if d.falls is None else d.falls * size
        rope = Rope(long, 2 * max(max(self._wide(name, n + 1)), 1e-6) * size, falls, 2 * spring.damping_ratio * spring.air * X.sqrt(2 * falls / sum(long)), GUST * spring.air / sum(long), d.rub, d.held, d.ground)
        root = self._places[d.joints[0]].node if d.held else None
        first = (root.read("translation", 0), root.read("translation", 1)) if d.held else read(d.hung[0])
        hung = [first, *map(read, d.hung[1:])]
        loose = [stage.out(*p) for p in hung]
        ridges = [(*self._crest(stage, size, o, sum(long)), self._said[c].node.read("value", 0) if (c := (name, ("over", o.name))) in self._said else 0.0, o.at) for o in d.over]
        now = [Ridge((e, e), (says, says), out, thick, at) for e, out, thick, says, at in ridges]
        base = lies(rope, loose[0], loose, now)
        for t, p in zip(d.state, zip(base[::2], [*base[1::2], 0.0])):
            write(t.node, "value", p)
        hands = [(d.joints.index(j), self._hand_at(stage, of, hand), X.where(abs(of._itself._value((hand, "grips")).node.read("value", 0) - code) < .5, 1.0, 0.0)) for of, hand, j, code, _ in self._gripping(name)]
        # What is seen of it.
        state = [v for t in d.state for v in read(t)]
        flip = X.where(det < 0, -1.0, 1.0)
        ways = []
        for j in range(n + 1):
            (x0, y0), (x1, y1) = loose[max(j - 1, 0)], loose[min(j + 1, n)]
            dx, dy = x1 - x0, y1 - y0
            l = flip * X.sqrt(dx * dx + dy * dy + 1e-18)
            ways.append((-dy / l, dx / l))
        point, on = 0.0, state[JOINT * (n + 1) + ON]
        for k, (e, *_, says, _) in enumerate(ridges):
            mine = X.eq(on, k + 1.0) | ((on <= 0) & (says > 0))
            point = X.where(mine, X.clip(1.4 - X.sqrt((e[2] - e[0]) ** 2 + (e[3] - e[1]) ** 2 + 1e-18) / rope.wide, 0.0, 1.0), point)
        layers = shown(state, rope, loose, ways, point, face=flip, held=[(h[0], h[2] > .5, small / rope.wide) for h, (*_, small) in zip(hands, self._gripping(name))])
        x, y = self.node.read_world(12), self.node.read_world(13)
        inwards = lambda p, q: ((d_ * p - c_ * q) / det, (a * q - b * p) / det)  # noqa: E731
        write(d.crest.node, "value", (layers[2] / size, 0.0))
        self._shows_strand(name, d)
        if d.held and d.before is not None:
            self._comes_before(name, d, (state[JOINT * (n + 1) + 1] - loose[0][1] > RISEN * sum(long)) & (state[JOINT * (n + 1) + AWAKE] > 0))
        for layer, keeps in zip(layers, (d.behind, d.front)):
            values = [inwards(p[0] - x, p[1] - y) for p, _, _ in layer] + [tuple(size * v for v in inwards(*w)) for _, w, _ in layer] + [tuple(size * v for v in inwards(*w)) for _, _, w in layer]
            for t, v in zip(keeps, values):
                write(t.node, "value", v)
        # Where its joints are, for who follows them.
        rest = Ribbon([s.rest[j] for j in d.joints]).across
        awake, s_ = state[JOINT * (n + 1) + AWAKE], state[JOINT * (n + 1) + S]
        start = 0.0
        for j, name_ in enumerate(d.joints):
            before = (start <= s_) & (awake > 0) if j else awake > 0
            start = start + (long[j] if j < n else 0.0)
            if d.held and not j:
                continue
            p, q, r = (max(j - 1, 0), j, min(j + 1, n))
            at = lambda keeps: tuple((read(keeps[p])[i] + 4 * read(keeps[q])[i] + read(keeps[r])[i]) / 6 if p < q < r else read(keeps[q])[i] for i in (0, 1))  # noqa: E731, B023
            there = tuple(X.where(before, u, v) for u, v in zip(at(d.behind), at(d.front)))
            wx, wy = (X.where(before, read(d.behind[n + 1 + j])[i], read(d.front[n + 1 + j])[i]) for i in (0, 1))
            node = self._places[name_].node
            write(node, "translation", (*there, 0.0))
            rx, ry = map(float, rest[j])
            own = d.turned[j].node.read("value", 0)
            turned = X.where(awake > 0, X.arctan2(rx * wy - ry * wx, rx * wx + ry * wy), own)
            write(node, "angle", turned)
            # A hand that goes to a joint which goes with that hand goes to where it was in the frame before: so what the strand's steps and the picture have of the hand is one.
            for was, v in zip((d.was[j].node, d.was[n + 1 + j].node), (there, (turned, 0.0))):
                write(was, "value", v)
                was._stepped = Stepped(lambda _, n=was, v=v: [(n, lambda _: v)])
        stepped = Stepped(self._strand_steps(d, rope, loose, ridges, hands))
        for t in d.state:
            t.node._stepped = stepped

    def _shows_strand(self, name: str, d: Draped) -> None:
        """What of the drawing lies all on the other side of the crest isn't there: a line laid together on the fold would still be a line."""
        way = Ribbon([self.skeleton.rest[j] for j in d.joints])
        before = d.crest.node.read("value", 0)
        front = [p for (on, *_), l in self._laid.items() if on == name and l.st is None for p in self._still(l)]
        for behind, paths in ((False, front), *((how is not None, of) for how, of in d.spans.items())):
            ends = [way.place(o.points)[0] for _, o in paths]
            for (h, o), s in zip(paths, ends):
                write(h.node, "visible", X.where(before > float(s.min()) - o.stroke if behind else before < float(s.max()) + o.stroke, 1.0, 0.0))

    def _comes_before(self, name: str, d: Draped, risen) -> None:
        """What hangs from the ridge is painted over what covers the strand where it is held, as soon as its crest is clear of that."""
        over = self[d.before] if isinstance(d.before, str) else d.before.it
        last = [m.node for m in over.get_family() if m.node is not None][-1] if over.node is None else over.node
        for part in self._along_chain[name]:
            for m in drawn(part):
                write(m.node, "paint_order", X.where(risen, float(m.node.beside(last)), 0.0))

    def _strand_steps(self, d: Draped, rope: Rope, loose: list, ridges: list, hands: list):
        def all_of(dt: float) -> list:
            steps: list = []

            def kept(values: Sequence) -> list:
                """What these numbers were a frame ago."""
                values, out = [fold(v) for v in values], []
                for first, second in zip(values[::2], [*values[1::2], *(0.0,) * (len(values) % 2)]):
                    if not any(isinstance(v, X.Expr) for v in (first, second)):
                        out += [first, second]
                        continue
                    node = Tracker()
                    node.value = first, second
                    steps.append((node, lambda _, of=(first, second): of))
                    out += [node.read("value", 0), node.read("value", 1)]
                return out[:len(values)]

            before = kept([v for p in loose for v in p])
            was = list(zip(before[::2], before[1::2]))
            all_ = []
            for e, out, thick, says, at in ridges:
                k = kept([*e, says])
                all_.append(Ridge((tuple(k[:4]), e), (k[4], says), out, thick, at))
            held = [(j, (k := kept([*at, much]))[:2], at, k[2], much) for j, at, much in hands]
            state = [v for t in d.state for v in (t.node.read("value", 0), t.node.read("value", 1))]
            after: list = []

            def now(k: int) -> tuple:
                if not after:
                    after.extend((*step(state, rope, (was[0], loose[0]), (was, loose), all_, held, dt), 0.0))
                return after[2 * k], after[2 * k + 1]

            return [(t.node, lambda _, k=k: now(k)) for k, t in enumerate(d.state)] + steps

        return all_of

    def _hand_over(self) -> None:
        real = self._itself
        if real.__dict__.pop("_ridges_off", False):
            from .contact import capsules

            for over in (o for d in real._strands.values() for o in d.over if o.b is None and o.wide is None):
                if not capsules(over.a.it.get_family(), 0.0):
                    raise ValueError(f"drapes: {over.a.it!r} is nothing that hangs could lie on: nobody has put it on the scene. Say two places on it")
            real._unsettled = True
        super()._hand_over()

    # -- the hands that have hold of it ------------------------------------------------------
    def _lets_go(self, pose, among):
        """A pose by which a hand holds something else, or nothing, has it let go of an end of cloth too that some pose had it take hold of (`among`, or before): whichever of them was made first."""
        ends = {c[0] for p in (self._itself._said, *among) for c in p if c[1] == "grips"}
        free = {(hand, "grips"): 0.0 for hand, what in pose if hand in ends and isinstance(what, tuple) and what[0] == "holds" and pose[hand, what] and (hand, "grips") not in pose}
        return pose | type(pose)(free, pose.of, pose.figure) if free else pose

    def _spelled(self, moments: list) -> list:
        poses = [m.pose for m in moments]
        return super()._spelled([m._replace(pose=self._lets_go(m.pose, poses)) for m in moments])

    def _placed_whole(self, pose) -> Mapping:
        return super()._placed_whole(self._lets_go(pose, ()))

    def _gripping(self, name: str) -> list[tuple]:
        """The hands that some pose has had take hold of a joint of a strand: whose, which, which joint, the number that says so, and how much room there is in it for cloth, in the scene."""
        return [(of.it, hand, j, code, _room(of.it, hand)) for of, hand, j, code in self._strands[name].hands]

    def _was_at(self, name: str) -> tuple | None:
        """Where a joint of a strand was in the frame before, and how far it was turned."""
        for d in self._strands.values():
            if name in d.joints[d.held:]:
                k = d.joints.index(name)
                at, turned = d.was[k].node, d.was[len(d.joints) + k].node
                return at.read("value", 0), at.read("value", 1), turned.read("value", 0)
        return None

    def _gone_to(self, at) -> tuple:
        if (p := self._was_at(at.name)) is None:
            return super()._gone_to(at)
        from .contact import stands

        a, b, c, d, x, y = (stands(self, i) for i in (0, 1, 4, 5, 12, 13))
        return a * p[0] + c * p[1] + x, b * p[0] + d * p[1] + y

    def _placed_at(self, name: str, on, by: tuple, read) -> tuple:
        if isinstance(on, str) and (p := self._was_at(on)) is not None:
            c, s = X.cos(p[2]), X.sin(p[2])
            return p[0] + c * by[0] - s * by[1], p[1] + s * by[0] + c * by[1]
        return super()._placed_at(name, on, by, read)

    def _hand_at(self, stage: Stage, of, hand: str) -> tuple:
        """Where of a hand what it holds lies, in the scene."""
        there = next((n for n in (hand.replace("hand", "palm"), hand) if n in of._places), hand)
        if of._itself is self._itself:
            return self._place_in_scene(stage, there)
        x, y, _ = of._places[there].live.get_center()
        return x, y


def _room(figure, hand: str):
    """How wide in the scene what a hand has in it is at the most: a hand is about as wide as the wrist that is drawn there, and what it closes on goes into some of that."""
    s, wide = figure.skeleton, 0.0
    for (on, *_), laid in figure._laid.items():
        if hand in (names := s.along(on)):
            across = np.atleast_1d(laid.takes.across)
            wide = max(wide, 2 * float(across[min(max(names.index(hand) - 1, 0), len(across) - 1)]))
    if not wide:
        return math.inf
    a, b, c, d = (figure.node.read_world(i) for i in (0, 1, 4, 5))
    return ROOM * wide * X.sqrt(abs(a * d - b * c) + 1e-18)


def grip(figure, hand: str, joint: Joint) -> float:
    """Has the strand that a joint is of know of a hand that some pose has take hold there: the number that the pose says for that."""
    rig, name = joint.rig, joint.name
    for d in rig._strands.values():
        if name in d.joints:
            for of, h, j, code in d.hands:
                if of.it is figure and h == hand and j == name:
                    return code
            code = float(1 + figure._ends_held)
            figure._ends_held += 1
            d.hands.append((Named(figure), hand, name, code))
            rig._unsettled = True
            return code
    raise ValueError(f"{hand!r} can take hold of a joint of what hangs over things, `rig.drapes(...)`, and {name!r} is of none")


__all__ = ["Drapes"]
