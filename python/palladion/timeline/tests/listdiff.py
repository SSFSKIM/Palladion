"""Presence against Manim's scene list at every play boundary, with no engine (C3 AD17,
part 5's mechanism, and the ratchet).

A recorded case of the scene-list differentials (`scenelist_gen/scenelist.json`'s
generated timelines and hand rows, and the owners differential's random timelines,
`test_owners.MANIM`) is written as an SDK scene (`test_owners.Script`), compiled, and its
wire read back (`wiremodel.Model`). Its intervals are laid out here from the wire's own
timing (`solve`: the earliest times its groups and constraints allow, each length on the
frame grid), and the keyed shapes drawn at a frame are the root's children whose
`visible` holds there, in paint order (`z_index`, then `paint_rank`, stably over the root's order), as the
engine sorts siblings.

**Manim's side is the pinned Manim's record itself** wherever it holds the drawn order:
at each play's start (`start`: after the play's adds, set-ups and begins) and after the
last play (`after`), each state's lists flattened through its member lists
(`record_drawn`). The records pin the model at play starts and after each play's
clean-up: `test_scenelist` and `test_owners` compare the model's scene list, foreground
list and the members of every named group (and of TransformMatchingShapes' groups) with
the record at both. Where a state names an object whose members the record does not
hold, that boundary takes the model's replay of the case instead (`Unheld`; `sources`
says which). A shape the play moves through a node of its own on the SDK side (a subject
or a target of an animation other than `Indicate`, `FadeOut` and `Wait`) is left out on
both sides at that play's start: Manim names it, the SDK draws its morph.

Each play's start is read one frame in; a play one frame long is read at its end, the
next play's start. A case `solve` cannot lay out (a constraint to a cue or to the
scene's start; a `Parallel` the model splits into several plays, so the root's parts are
not the plays) is `unsolved` in the ratchet, not read.

What this does not see: frames inside a play, what a morph draws, opacity, and what the
engine rejects; the ratchet's engine run (`reading`'s `build`) builds every case.
"""

from __future__ import annotations

import json
import math
from dataclasses import dataclass, field
from pathlib import Path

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
    # an interval outside the tree pinned exactly at both ends by intervals of it (a remover's
    # hold to its play's clean-up, `Compiler._restore_at_clean_up`) spans between the two
    pins: dict[int, dict] = {}
    for c in cons:
        a, b = c.A(), c.B()
        if a.Index() in spans and b.Index() not in spans and c.Lo() == c.Hi() and a.Kind() in (_START, _END) \
                and b.Kind() in (_START, _END):
            pins.setdefault(b.Index(), {})[b.Kind()] = \
                spans[a.Index()][0 if a.Kind() == _START else 1] + round(c.Lo() / frame)
    for i, got in pins.items():
        if _START in got and _END in got and got[_START] <= got[_END]:
            spans[i] = (got[_START], got[_END])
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
        # the engine's order: z_index, then paint_rank, stably over the root's order
        on.sort(key=lambda i: (self.prop(i, P.ZIndex, frame)[0], self.prop(i, P.PaintRank, frame)[0]))
        return [m.keys[i] for i in on]

    def end(self) -> int:
        return self.spans[self.model.comp.Timing().Root()][1]

    def starts(self) -> list:
        """The start frame of each child of the root interval, in order."""
        t = self.model.comp.Timing()
        r = t.Intervals(t.Root())
        return [self.spans[r.Children(j)][0] for j in range(r.ChildrenLength())]


def manim_boundaries(case: dict, holders: list | None = None) -> tuple[list, list]:
    """The model's side for a recorded case: per play begun, (shapes drawn at its start,
    shapes it moves), and the shapes drawn after the last play (None where Manim raises).
    `holders`, a list, gets per play begun and then at the end, per shape, (whether the
    foreground's families hold it, the scene-list entries whose families do)."""
    from palladion.timeline import scenelist as SL

    from .test_scenelist import Replay

    leaves = set(case["leaves"])
    rp = Replay(case)
    starts: list = []
    real = SL._apply

    def drawn(scene) -> list:
        fam: list = []
        for m in SL.list_update(scene.mobjects, scene.foreground_mobjects):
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

    def held(scene) -> dict:
        out: dict = {}
        for fg, entries in ((False, scene.mobjects), (True, scene.foreground_mobjects)):
            for e in entries:
                for x in scene.get_family(e):
                    n = rp.names.get(id(x))
                    if n in leaves:
                        got = out.setdefault(n, [False, []])
                        if fg:
                            got[0] = True
                        else:
                            got[1].append(rp.names.get(id(e), repr(e)))
        return out

    def apply(ev, scene, plans, fps):
        real(ev, scene, plans, fps)
        if ev.kind == "begin":
            starts.append((drawn(scene), moving(scene, ev.play)))
            if holders is not None:
                holders.append(held(scene))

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
    if holders is not None:
        holders.append(held(rp.scene))
    return starts, None if raised else drawn(rp.scene)


class Unheld(Exception):
    """The record names an object whose members it does not hold (TransformMatchingShapes'
    internal groups), so it does not hold the flattened order."""


def record_drawn(case: dict, state: dict) -> list:
    """The case's shapes a state of the pinned Manim's record draws, in paint order: Manim's
    renderer's `list_update(mobjects, foreground)` (the scene list without its foreground
    entries, then the whole foreground in its order), each entry's family flattened
    through the record's member lists (`members`, and `made` for TransformMatchingShapes'
    groups), each object at its last place. `Unheld` where an entry's members are not in
    the record (a `Wait`'s empty mobject, a fade's copy of its target, `x'`, and a padding
    copy, "?", hold none of the case's shapes)."""
    members = {**state.get("members", {}), **state.get("made", {})}
    leaves = set(case["leaves"])
    empty: set = set()

    def waits(a: dict) -> None:
        if a["a"] == "Wait":
            empty.add(a["label"])
        for x in a.get("anims", ()):
            waits(x)

    for step, arg in case["steps"]:
        if step == "play":
            for a in arg:
                waits(a)

    def family(x: str) -> list:
        if x not in members and x not in leaves and x not in empty and x != "?" and not x.endswith("'") \
                and not x.endswith(".fade_target"):
            raise Unheld(x)
        out = [x]
        for m in members.get(x, ()):
            out.extend(family(m))
        return out

    flat: list = []
    for x in [*[m for m in state["mobjects"] if m not in state["foreground"]], *state["foreground"]]:
        flat.extend(family(x))
    seen, kept = set(), []
    for x in reversed(flat):
        if x not in seen:
            seen.add(x)
            kept.append(x)
    return [x for x in reversed(kept) if x in leaves]


def record_end(case: dict) -> list | None:
    """`record_drawn` after the case's last play; None where Manim raises (no picture past
    it)."""
    last = case["after"][-1] if case["after"] else {"mobjects": [], "foreground": [], "members": {}}
    return None if "raises" in last else record_drawn(case, last)


def kind_of(got: list, want: list) -> str:
    """"match", "order" (the same shapes in another order) or "presence"."""
    if got == want:
        return "match"
    return "order" if sorted(got) == sorted(want) else "presence"


def compare(case: dict, scene=None, wire: bytes | None = None, holders: list | None = None,
            sources: list | None = None) -> list:
    """[(boundary, kind, frame, Manim's shapes, the SDK's shapes)] for a recorded case: each
    play's start ("start", read one frame in) and the end. `scene`, given, is the case's
    scene as written (`scene_of`), and `wire` its wire; a refusal raises. `holders`:
    `manim_boundaries`'. `sources`, a list, gets per boundary where Manim's side came from:
    "record", or "model" where the record does not hold the order (`Unheld`)."""
    sources = [] if sources is None else sources
    scene = scene_of(case) if scene is None else scene
    model = Model(scene.to_wire() if wire is None else wire)
    read = Read(model, solve(model, int(scene.frame_rate)))
    starts, final = manim_boundaries(case, holders)
    leaves = set(case["leaves"])
    frames = read.starts()
    raised = final is None
    if len(frames) < len(starts) or (len(frames) > len(starts) and not raised):
        raise Unsolved(f"{len(frames)} parts of the root for {len(starts)} plays")
    out = []
    recorded = case.get("start", ())
    for k, ((want, mv), f) in enumerate(zip(starts, frames[:len(starts)], strict=True)):
        f = min(f + 1, read.end())
        source = "model"
        if k < len(recorded):
            try:
                want = record_drawn(case, recorded[k])  # the record itself where it holds the order
                source = "record"
            except Unheld:
                pass
        sources.append(source)
        w = [x for x in want if x not in mv]
        g = [x for x in read.drawn(f) if x in leaves and x not in mv]
        out.append((k, "start", f, w, g))
    if not raised:  # where Manim raises, no picture of its exists past the raise
        try:
            final = record_end(case)  # the record itself where it holds the order, else the model's
            sources.append("record")
        except Unheld:
            sources.append("model")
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


# -- the ratchet (C3 AD17 part 5) -------------------------------------------------------------
RESIDUE = Path(__file__).parent / "listdiff_residue.json"
# The windows route's entries where they are not the solved route's (a value of None: matches
# there); `RESIDUE` is the solved route's, the route the gate's unit job takes.
WINDOWS = Path(__file__).parent / "listdiff_windows.json"


def listed(windows: bool) -> dict:
    """The committed list: the solved route's, or with `windows` the windows route's
    (`RESIDUE` with `WINDOWS` over it)."""
    out = json.loads(RESIDUE.read_text())
    if windows:
        out.update(json.loads(WINDOWS.read_text()))
    return {n: r for n, r in out.items() if r is not None}


def cases() -> dict:
    """The recorded cases the ratchet reads, by name: every case of the two records the SDK
    can write (`test_owners._writable`) whose replay runs and whose end draws only the
    case's own shapes (a piece Manim makes has no name on the SDK side)."""
    from palladion.timeline import scenelist as SL

    from .test_owners import MANIM, _writable
    from .test_scenelist import RECORD, Replay

    out = {}
    for case in RECORD["cases"] + MANIM["cases"]:
        if not _writable(case):
            continue
        rp = Replay(case)
        try:
            rp.run()
        except BaseException:  # noqa: BLE001 (a replay that does not run is not a case here)
            continue
        sc = rp.scene
        fam: list = []
        for m in SL.list_update(sc.mobjects, sc.foreground_mobjects):
            fam.extend(sc.get_family(m))
        drawn = [rp.names.get(id(x)) for x in SL._remove_list_redundancies(fam)
                 if not isinstance(x, SL.Made) and sc.has_points(x)]
        if all(n is not None and n in case["leaves"] for n in drawn):
            out[case["name"]] = case
    return dict(sorted(out.items()))


def causes(bounds: list, holders: list) -> list:
    """Why a case differs, from which of the model's lists hold each differing shape at the
    boundary: "order: held once" or "order: held several" (by several entries or the
    foreground); "Manim draws: foreground", "Manim draws: another entry" (a group or a
    second add still holds it after one entry left), "Manim draws: own entry"; "SDK
    draws"."""
    out = set()
    for k, kind, _, want, got in bounds:
        if kind_of(got, want) == "match":
            continue
        h = holders[k] if kind == "start" else holders[-1]
        if kind_of(got, want) == "order":
            several = any(len(h.get(x, [False, []])[1]) > 1 or h.get(x, [False])[0] for x in want)
            out.add("order: held several" if several else "order: held once")
            continue
        for x in want:
            if x not in got:
                fg, entries = h.get(x, [False, []])
                out.add("Manim draws: foreground" if fg else "Manim draws: another entry"
                        if any(e != x for e in entries) else "Manim draws: own entry")
        if any(x not in want for x in got):
            out.add("SDK draws")
    return sorted(out)


def reading(case: dict, build=None, arm=None) -> dict | None:
    """The ratchet's entry for a case, None where it matches at every boundary:
    `{"refused": type}` (the SDK refuses it), `{"rejected": True}` (`build(wire)`, given,
    returns False: the engine rejects the wire), `{"unsolved": True}` (`solve` does not lay
    it out), else the boundaries that differ, `presence` and `order` counted apart, and
    their `causes`. `arm`: the presence that draws the case (`arms.py`; None, the default: the
    model's arm since AD17's stage C)."""
    try:
        scene = scene_of(case)
        wire = scene._to_wire(arm)
    except Exception as e:  # noqa: BLE001 (a refusal of any kind is the case's reading)
        return {"refused": type(e).__name__}
    if build is not None and not build(wire):
        return {"rejected": True}
    holders: list = []
    try:
        bounds = compare(case, scene, wire, holders)
    except Unsolved:
        return {"unsolved": True}
    kinds = [kind_of(g, w) for _, _, _, w, g in bounds]
    if all(k == "match" for k in kinds):
        return None
    return {"presence": kinds.count("presence"), "order": kinds.count("order"), "causes": causes(bounds, holders)}


def readings(build=None) -> dict:
    """Every case's entry that is not None (`reading`), by name."""
    out = {}
    for name, case in cases().items():
        got = reading(case, build)
        if got is not None:
            out[name] = got
    return out


if __name__ == "__main__":  # rewrites the committed lists from this checkout: `--engine PLD_IR` builds every case too
    import os
    import subprocess
    import sys
    import tempfile

    build = None
    if "--engine" in sys.argv:
        exe = str(Path(sys.argv[sys.argv.index("--engine") + 1]).resolve())
        os.environ["PALLADION_PLD_IR"] = exe  # one pld-ir solves and builds
        tmp = Path(tempfile.mkdtemp())

        def build(wire: bytes) -> bool:
            (tmp / "s.wire").write_bytes(wire)
            return subprocess.run([exe, "build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn")],
                                  capture_output=True).returncode == 0
    from palladion.timeline import solve as solver  # not `solve`: this module's layout is

    if solver.tool() is None:
        sys.exit("no pld-ir to solve with, so only the windows route can be read: build the release preset "
                 "or set PALLADION_PLD_IR")
    solved = readings(build)
    real, solver.tool = solver.tool, lambda: None
    try:
        windows = readings(build)
    finally:
        solver.tool = real
    RESIDUE.write_text(json.dumps(solved, indent=1, sort_keys=True) + "\n")
    over = {n: windows.get(n) for n in solved.keys() | windows.keys() if windows.get(n) != solved.get(n)}
    WINDOWS.write_text(json.dumps(over, indent=1, sort_keys=True) + "\n")
