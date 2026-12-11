"""Presence against Manim's scene list at every play boundary, with no engine (C3 AD17,
part 5's mechanism).

A recorded case of the scene-list differentials (`scenelist_gen/scenelist.json`'s
generated timelines and hand rows, and the owners differential's random timelines,
`test_owners.MANIM`) is written as an SDK scene (`test_owners.Script`), compiled, and its
wire read back (`wiremodel.Model`). Its intervals are laid out here from the wire's own
timing (`solve`: the earliest times its groups and constraints allow, each length on the
frame grid), and the keyed shapes drawn at a frame are the root's children whose
`visible` holds there, in paint order (`z_index`, stably over the root's order), as the
engine sorts siblings.

Manim's side is the model (`scenelist.py`, checked against the pinned Manim by
`test_scenelist`) replaying the recorded case: at each play's start, after its adds and
every animation's set-up and begin, the case's shapes its lists draw, in order (the
scene list, then the foreground, families flattened, each object at its last place),
and the same after the last play. A shape the play moves through a node of its own on the
SDK side (a subject or a target of an animation other than `Indicate`, `FadeOut` and
`Wait`) is left out on both sides at that play's start: Manim names it, the SDK draws
its morph. Each play's start is read one frame in.

What this does not see: frames inside a play, what a morph draws, opacity. A sample
through the engine confirms that what is read here is what is drawn.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

from palladion.ir import schema_fb as fb

from .wiremodel import Model

FLICKS = 705_600_000
P = fb.PropertyId
_START, _END = fb.TimeAnchorKind.IntervalStart, fb.TimeAnchorKind.IntervalEnd


class Unsolved(Exception):
    """The wire's timing holds what `solve` does not lay out (a constraint on an interval of
    the tree that its layout does not already meet)."""


def solve(model: Model, fps: int) -> dict[int, tuple[int, int]]:
    """Each interval's (start, end) in whole frames: the root from 0, a Sequential group's
    children back to back, a Parallel group's together, a group ending at its named child's
    end (a Sequential's last; a Parallel's child with the latest preferred end, the first
    such); a leaf's length the frame multiple in [min, max] nearest its preferred (the
    shorter on a tie); an interval outside the tree placed by its constraints at the
    earliest they allow. A constraint the tree's layout does not already meet is `Unsolved`."""
    t = model.comp.Timing()
    frame = FLICKS / fps
    ivs = [t.Intervals(i) for i in range(t.IntervalsLength())]

    def length(i: int) -> int:
        iv = ivs[i]
        if iv.Group() == fb.IntervalGroup.Leaf:
            lo, hi = math.ceil(iv.Min() / frame - 1e-9), math.floor(iv.Max() / frame + 1e-9)
            pref = iv.Preferred() / frame
            k = math.floor(pref + 1e-9)
            cands = [c for c in (k, k + 1) if lo <= c <= hi] or [min(max(round(pref), lo), hi)]
            return min(cands, key=lambda c: (abs(c - pref), c))
        kids = [iv.Children(j) for j in range(iv.ChildrenLength())]
        if iv.Group() == fb.IntervalGroup.Sequential:
            return sum(length(c) for c in kids)
        return length(named(i)) if kids else 0

    def preferred_end(i: int) -> float:
        iv = ivs[i]
        kids = [iv.Children(j) for j in range(iv.ChildrenLength())]
        if iv.Group() == fb.IntervalGroup.Leaf or not kids:
            return iv.Preferred()
        if iv.Group() == fb.IntervalGroup.Sequential:
            return sum(preferred_end(c) for c in kids)
        return max(preferred_end(c) for c in kids)

    def named(i: int) -> int:
        kids = [ivs[i].Children(j) for j in range(ivs[i].ChildrenLength())]
        best = max(preferred_end(c) for c in kids)
        return next(c for c in kids if preferred_end(c) == best)

    spans: dict[int, tuple[int, int]] = {}

    def lay(i: int, start: int) -> None:
        n = length(i)
        spans[i] = (start, start + n)
        iv = ivs[i]
        at = start
        for j in range(iv.ChildrenLength()):
            c = iv.Children(j)
            lay(c, at)
            if iv.Group() == fb.IntervalGroup.Sequential:
                at = spans[c][1]

    lay(t.Root(), 0)
    cons = [t.Constraints(i) for i in range(t.ConstraintsLength())]
    pending = list(cons)
    while pending:
        rest = []
        for c in pending:
            a, b = c.A(), c.B()
            if a.Kind() not in (_START, _END) or b.Kind() not in (_START, _END):
                raise Unsolved("a constraint on a cue or the scene's start")
            if a.Index() not in spans:
                rest.append(c)
                continue
            ta = spans[a.Index()][0 if a.Kind() == _START else 1]
            lo, hi = c.Lo() / frame, c.Hi() / frame
            if b.Index() in spans:
                tb = spans[b.Index()][0 if b.Kind() == _START else 1]
                if not (lo - 1e-6 <= tb - ta <= hi + 1e-6):
                    raise Unsolved(f"constraint {c.Label()!r} not met by the tree's layout")
                continue
            n = length(b.Index())
            tb = ta + math.ceil(lo - 1e-9)
            spans[b.Index()] = (tb, tb + n) if b.Kind() == _START else (tb - n, tb)
        if len(rest) == len(pending):
            raise Unsolved("constraints between intervals outside the tree only")
        pending = rest
    return spans


@dataclass
class Read:
    """A wire laid out (`solve`) and read at frames."""

    model: Model
    spans: dict
    _memo: dict = field(default_factory=dict)

    def prop(self, node: int, prop: int, frame: int, left: bool = False) -> tuple:
        key = (node, prop, frame, left)
        if key not in self._memo:
            from palladion.core.nodes import UNSET

            self._memo[key] = self.model.value(node, prop, frame, self.spans, unset=UNSET.get(prop),
                                               reads=self._reads, left=left)
        return self._memo[key]

    def _reads(self, frame, node, channel, prop, comp, captured, left=False):
        if channel != fb.ReadChannel.Property:
            raise Unsolved("a read of a channel other than a property")
        return self.prop(node, prop, frame, left=left)[comp]

    def drawn(self, frame: int) -> list:
        """The keys of the root's children drawn at `frame`, in paint order."""
        m = self.model
        top = [i for i in range(m.comp.NodesLength()) if m.parents[i] == 0]
        on = [i for i in top if self.prop(i, P.Visible, frame)[0] > 0.5]
        on.sort(key=lambda i: self.prop(i, P.ZIndex, frame)[0])  # stable over the root's order
        return [m.keys[i] for i in on]

    def end(self) -> int:
        return self.spans[self.model.comp.Timing().Root()][1]

    def starts(self) -> list:
        """The start frame of each child of the root interval, in order."""
        t = self.model.comp.Timing()
        r = t.Intervals(t.Root())
        return [self.spans[r.Children(j)][0] for j in range(r.ChildrenLength())]


def manim_boundaries(case: dict) -> tuple[list, list]:
    """The model's side for a recorded case: per play begun, (shapes drawn at its start,
    shapes it moves), and the shapes drawn after the last play (None where Manim raises)."""
    from palladion.timeline import scenelist as SL

    from .test_scenelist import Replay

    leaves = set(case["leaves"])
    rp = Replay(case)
    starts: list = []
    real = SL._apply

    def drawn(scene) -> list:
        fam: list = []
        for m in [*scene.mobjects, *[f for f in scene.foreground_mobjects if f not in scene.mobjects]]:
            fam.extend(scene.get_family(m))
        fam = SL._remove_list_redundancies(fam)
        return [rp.names.get(id(x)) for x in fam if not isinstance(x, SL.Made) and scene.has_points(x)
                and rp.names.get(id(x)) in leaves]

    def moving(scene, play) -> set:
        out: set = set()

        def walk(a):
            if isinstance(a, SL.AnimationGroup) and not isinstance(a, SL.TransformMatchingShapes):
                for b in a.animations:
                    walk(b)
                return
            if isinstance(a, (SL.Indicate, SL.FadeOut, SL.Wait)):
                return
            for h in (getattr(a, "mobject", None), getattr(a, "target_mobject", None)):
                if h is not None:
                    out.update(n for n in (rp.names.get(id(x)) for x in scene.get_family(h)) if n in leaves)
        for a in play.animations:
            walk(a)
        return out

    def apply(ev, scene, plans, fps):
        real(ev, scene, plans, fps)
        if ev.kind == "begin":
            starts.append((drawn(scene), moving(scene, ev.play)))

    SL._apply = apply
    raised = False
    real_run = SL.run

    def run(*a, **k):
        nonlocal raised
        try:
            return real_run(*a, **k)
        except SL.ManimRaises:
            raised = True
            raise

    SL.run = run
    try:
        rp.run()
    finally:
        SL._apply, SL.run = real, real_run
    return starts, None if raised else drawn(rp.scene)


def kind_of(got: list, want: list) -> str:
    """"match", "order" (the same shapes in another order) or "presence"."""
    if got == want:
        return "match"
    return "order" if sorted(got) == sorted(want) else "presence"


def compare(case: dict, scene=None) -> list:
    """[(boundary, kind, frame, Manim's shapes, the SDK's shapes)] for a recorded case: each
    play's start ("start", read one frame in) and the end. `scene`, given, is the case's
    scene as written (`scene_of`); a refusal raises."""
    scene = scene_of(case) if scene is None else scene
    model = Model(scene.to_wire())
    read = Read(model, solve(model, int(scene.frame_rate)))
    starts, final = manim_boundaries(case)
    leaves = set(case["leaves"])
    frames = read.starts()
    raised = final is None
    if len(frames) < len(starts) or (len(frames) > len(starts) and not raised):
        raise Unsolved(f"{len(frames)} parts of the root for {len(starts)} plays")
    out = []
    for k, ((want, mv), f) in enumerate(zip(starts, frames[:len(starts)], strict=True)):
        f = min(f + 1, read.end())
        w = [x for x in want if x not in mv]
        g = [x for x in read.drawn(f) if x in leaves and x not in mv]
        out.append((k, "start", f, w, g))
    if not raised:  # where Manim raises, no picture of its exists past the raise
        out.append((len(starts), "end", read.end(), final, [x for x in read.drawn(read.end()) if x in leaves]))
    return out


def scene_of(case: dict):
    """The recorded case written as an SDK scene (`test_owners.Script`), its shapes keyed by
    their names."""
    from .test_owners import Script

    ns: dict = {}
    exec(compile(Script(case).source()[0], f"<{case['name']}>", "exec"), ns)  # noqa: S102
    for n in case["leaves"]:
        ns[n].node.key = n
    return ns["s"]
