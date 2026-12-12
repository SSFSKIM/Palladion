"""Presence from the scene-list model (C3 AD17, design M; stage A): the model's verdicts at
every play boundary, and whether the model decides the scene at all.

Manim's picture at a play boundary is its lists: what is drawn is the family of the scene
list then the foreground, flattened, each object at its last place, in that order
(`scenelist.py`, checked against the pinned Manim at every play's start and after every
play by `test_scenelist` and `test_owners`). `verdicts` plays the timeline through the
model once (`scenelist.from_timeline`, from the lists `scene.add` and the rest left
before the timeline, members as the hand-over leaves them) and keeps, after the lists
before the timeline and after each play's begin, each `Succession` member's set-up and
each play's end, the top nodes drawn, in paint order: a handle the lists draw stands for
its node (a collection has none: its members are on the lists), and a node inside an
owner for the owner's top node, which the SDK draws whole (visibility and order below
an owner's node are presence's own, named differences). Each such step sits on the edge
of the timeline item its play stands for (a member's start for a set-up), so its writes
are placed by the tree, never by solved times.

**Where the model does not decide** (`Verdicts.stop`, the whole scene then drawn by
presence's tree logic, `presence.py`, as before the model ran):

- an item the model does not port, or one that declares to presence what the model does
  not reproduce (`_unported`): a class not on the model's closed table (`table`: each
  exact class a recorded case plays with Manim's lists, and the model class it is played
  as), or one on it played as another model class; a declaration (`introduces`, `removes`,
  `replaces`, `introduces_at_end`, `places`, `places_at_end`) written outside the SDK; a
  Succession holding a Succession under a member; a
  layout call or a structural pose (an `.animate` that moves a member between
  containers); an item the model plays as Manim's base `Animation` that declares more
  than its subject on and off by its two flags; one the SDK draws as a replacement of its
  subject where the Manim class the model plays keeps it (`ClockwiseTransform`); a group
  with presence of its own;
- the model stops: Manim raises there, or a play reaches what the model does not port
  (`scenelist.Unmodelled`, the guards included), or anything else the model raises. A stop
  costs the scene only this fallback, never a refusal, so the arm needs no exact pairing
  where Manim's alignment pads a member list: every alignment between two objects may
  change both sides' families, and a padding stop built for the arm is built at that
  family level (the guards' exact record is the refusal's, not the arm's);
- two edits with no proven order (`_order_stop`): the model applies events in time order
  and takes an order between two only from proof (the tree; frames the compile proves
  before the solve, `scenelist._windows`; on one frame proven shared, Manim's order for an
  instant's events), never authored order as a stand-in for time. Where two events that
  may each edit the lists (any but a Wait's where the scene has no foreground: its entry,
  an empty mobject nothing else names, holds no member and draws nothing; with a
  foreground, its play's `Scene.add` takes the foreground families out and appends them
  again, splitting an entry that holds one) have none, the lists may come out otherwise in the other order, so the scene
  stops. So does a frame proven shared on
  which the model's canonical order takes a set-up before another play's clean-up, where
  Manim's plays give the clean-ups first. A decided scene is then right whichever way the
  solve places two unproven events: of any two, one edits nothing, so each change the arm
  writes is made at the edge of the event that makes it;
- an owner whose members the author edited where Manim's replace had kept them
  (`_ManimLists.unfollowed`);
- plays holding a group that run longer than `FRAME_LIMIT` frames in all (an
  implementation limit).

Nothing here changes the scene, its handles or the compile: on the default path the
verdicts are computed and not read (stage A).
"""

from __future__ import annotations

from dataclasses import dataclass, field

from . import scenelist as SL

DECLARATIONS = ("introduces", "introduces_at_end", "removes", "replaces", "places", "places_at_end")


# An implementation limit, not part of the rule: the model plays Manim's frame loop over every
# frame of every play that holds a group (`scenelist._frame_activations`), so such plays longer
# than this in all (an hour at 60 fps) are a stop, drawn by the tree, rather than a compile that
# pays for every frame.
FRAME_LIMIT = 216_000


class _TreeOnly:
    def __repr__(self) -> str:
        return "TREE_ONLY"


# The arm (`compile.wire`'s) that does not run the model at all: the tree's presence alone, as
# before the model ran in presence. A scene's default wire is byte-equal to its wire on it.
TREE_ONLY = _TreeOnly()


@dataclass
class Step:
    """The model's verdict at one boundary: after `kind` ("begin", "frame": a `Succession`
    member's set-up, "end") of a play, which sits on `edge` ("start" or "end") of the
    timeline item `item`, `index` in the model's order of events. `drawn`: the top nodes
    drawn, in paint order (on an arm only: a default compile reads no drawn set). `play`:
    the SDK items the play stands for, its members' included."""

    kind: str
    item: object
    edge: str
    index: int
    drawn: list
    play: list


@dataclass
class Verdicts:
    """`stop`: why the model does not decide the scene (None: it does). `initial`: the
    top nodes drawn before the timeline, in paint order. `steps`: one per boundary, in the
    model's order. `named`: every top node the model draws at some step, by id. `finish`:
    the ids of the leaves a `Succession` sets up only in its finish (Manim's frame loop
    never reaches their start), whose play draws them from its end alone. The drawn sets
    (`initial`, each step's `drawn`, `named`) are computed on an arm only."""

    stop: str | None = None
    initial: list = field(default_factory=list)
    steps: list = field(default_factory=list)
    named: dict = field(default_factory=dict)
    finish: set = field(default_factory=set)


def verdicts(compiler) -> Verdicts:
    """The model's verdicts for the compile's scene (the module's docstring). Never raises:
    a failure of the model is a stop."""
    try:
        return _verdicts(compiler)
    except Exception as e:  # noqa: BLE001 (the model never fails a compile: it stops)
        return Verdicts(stop=f"the model raised {type(e).__name__}: {e}")


def _verdicts(compiler) -> Verdicts:
    scene, root_node = compiler.s, compiler.core.root
    root = compiler.root_item
    out = Verdicts()
    if root is None:
        return out
    for item in compiler.items:
        why = _unported(item)
        if why is not None:
            out.stop = why
            return out
    manim = scene._manim
    for key in list(manim.members):  # the author's later edits of kept members (`owners.table`'s)
        manim.of(manim.members[key][0])
    if manim.unfollowed:
        out.stop = "an owner whose members the author edited where Manim's replace kept them"
        return out

    def members(h) -> tuple:
        from .owners import _members_now

        return tuple(manim.of(h)) if id(h) in manim.members else _members_now(h)

    sl = SL.SceneList(list(manim.mobjects), list(manim.foreground), members=members)
    arm = getattr(compiler, "arm", None) is not None  # the drawn sets are the arm's alone
    out.initial = _drawn(sl, root_node) if arm else []
    plays = SL.from_timeline(root, compiler.core.frame)
    if plays is None:
        _name(out, out.initial)
        return out
    fps = float(scene.frame_rate)
    looped = []
    for p in _plays(plays):
        if any(isinstance(a, SL.Succession) for a in SL._all_animations(p.animations)):
            looped.append(p)
        else:  # no Succession to step: Manim's frame loop sets nothing up (`_frame_activations` gives none)
            p._frames.setdefault(fps, ([], set()))
    frames = sum(p.run_time for p in looped) * fps
    if frames > FRAME_LIMIT:
        out.stop = (f"the timeline's plays run {frames:.0f} frames, over the {FRAME_LIMIT} the model's port of "
                    "Manim's frame loop plays in a compile")
        return out
    order = SL._Order(plays, fps)
    if order.concurrent:
        # a Wait's play runs Manim's `Scene.add` on its empty mobject, which takes the
        # foreground families out and appends them again: with a foreground, an edit
        fg = bool(manim.foreground)
        why = _order_stop(order, [fg or not all(isinstance(a, SL.Wait) for a in SL._all_animations(e.play.animations))
                                  for e in order.events], plays)
        if why is not None:
            out.stop = why
            return out
    # as `scenelist.run` sets up a run, guards on (the compile's), no order check (presence's
    # own rule for edits with no proven order, `_order_stop`)
    sl._guarded = True
    sl._pads, sl._reversed = {}, {}
    sl._fg_start = [(f, sl.family(f)) for f in sl.foreground_mobjects]
    sl._marks = None
    plans: dict = {}
    for ev in order.events:
        sl._event = ev.index
        try:
            SL._apply(ev, sl, plans, fps)
        except (SL.ManimRaises, SL.Unmodelled) as e:
            out.stop = f"the model stops: {e}"
            return out
        step = _step(ev, sl, root_node, compiler, arm)
        if step is not None:
            out.steps.append(step)
    for p in looped:  # the members Manim's loop never sets up: the Succession's finish does
        done = p._framed(fps)[1]
        for a in SL._all_animations(p.animations):
            if isinstance(a, SL.Succession):
                for k in range(1, len(a.animations)):
                    it = getattr(a.animations[k], "item", None)
                    if (id(a), k) not in done and it is not None:
                        out.finish |= {id(x) for x in _leaves([it])}
    _name(out, out.initial)
    for s in out.steps:
        _name(out, s.drawn)
    return out


def _plays(node) -> list:
    if isinstance(node, SL.Play):
        return [node]
    return [p for c in node.children for p in _plays(c)]


def _name(out: Verdicts, nodes) -> None:
    for n in nodes:
        out.named.setdefault(id(n), n)


def _drawn(sl, root_node) -> list:
    """The top nodes the model's lists draw now, in paint order (each at its last place)."""
    fam: list = []
    for m in [*sl.mobjects, *[f for f in sl.foreground_mobjects if f not in sl.mobjects]]:
        fam.extend(sl.get_family(m))
    place: dict = {}
    for k, h in enumerate(SL._remove_list_redundancies(fam)):
        n = None if isinstance(h, SL.Made) else getattr(h, "node", None)
        if n is None:
            continue
        top = n
        while top.parent is not None and top.parent is not root_node:
            top = top.parent
        if top.parent is None and top.type_name == "Scene" and top is not root_node:
            continue  # another scene's
        place.pop(id(top), None)
        place[id(top)] = top
    return list(place.values())


def _sdk_items(animations) -> list:
    out = []
    for a in SL._all_animations(animations):
        it = getattr(a, "item", None)
        if it is not None:
            out.append(it)
    return out


def _leaves(items) -> list:
    """The leaf animations under the SDK's `items` (the items themselves where leaves)."""
    from .animation import played

    out, stack = [], [played(x) for x in items]
    while stack:
        x = stack.pop()
        kids = getattr(x, "animations", None)
        if kids:
            stack.extend(played(k) for k in kids)
        else:
            out.append(x)
    return out


def _step(ev, sl, root_node, compiler, arm: bool = True) -> Step | None:
    play = ev.play
    items = _sdk_items(play.animations)
    if ev.kind == "frame":
        _, _, succession, k = ev.data
        if k >= len(succession.animations):
            return None  # the last member finished, none set up: no list changes
        member = getattr(succession.animations[k], "item", None)
        if member is None:
            return None
        return Step("frame", member, "start", ev.index, _drawn(sl, root_node) if arm else [], items)
    item = play.item if play.item is not None else _together(play, compiler)
    if item is None:
        return None
    return Step(ev.kind, item, "start" if ev.kind == "begin" else "end", ev.index,
                _drawn(sl, root_node) if arm else [], items)


def _together(play, compiler):
    """The item whose edges a play of a `Parallel`'s leaves ending together sits on: the
    `Parallel` itself where the play is all of it (so its end is the instant the tree names
    for what follows it), else its first leaf."""
    from .animation import played

    first = play.animations[0].item
    place = compiler.places.get(id(first)) if first is not None else None
    parent = place.parent if place is not None else None
    ids = {id(a.item) for a in play.animations}
    if parent is not None and id(parent) in compiler.intervals and parent._at is None and parent._until is None \
            and {id(played(c)) for c in parent.items} == ids:
        return parent
    return first


def _shared_frames(plays, order) -> list:
    """The events each timed Parallel proves on one frame, per frame, in canonical order:
    every timed Parallel's own windows (`scenelist._windows`, from its start, over all the
    events under it), not only the innermost's that `_Order.windows` keeps, so two events
    in inner Parallels of their own that an outer one proves on one frame meet here."""
    by_play: dict = {}
    for e in order.events:  # a play's events in its own order: begin, its frame set-ups, end
        by_play.setdefault(id(e.play), []).append(e)

    def tree(node):
        if isinstance(node, SL.Play):
            return by_play.get(id(node), [])
        return [tree(c) for c in node.children]

    rank = {id(e): k for k, e in enumerate(order.events)}
    out: list = []
    stack = [plays]
    while stack:
        node = stack.pop()
        if isinstance(node, SL.Play):
            continue
        stack.extend(node.children)
        if not (isinstance(node, SL.Par) and node.timed):
            continue
        t = tree(node)
        if sum(1 for _ in SL._flatten(t)) > SL._TIMED_EVENTS:  # `_Order` leaves it untimed
            continue
        same: dict = {}
        for e, lo, hi in SL._windows(node, t, node.timed):
            if lo == hi:
                same.setdefault(lo, []).append(e)
        out += [sorted(evs, key=lambda e: rank[id(e)]) for evs in same.values()]
    return out


def _order_stop(order, edits: list, plays) -> str | None:
    """A stop where two events that may edit the lists (`edits`, per event) have no proven
    order, or where a frame proven shared holds a set-up the canonical order takes before
    another play's clean-up (the module's docstring)."""
    n = len(order.events)
    mask = sum(1 << i for i in range(n) if edits[i])
    for i in range(n):
        if not edits[i]:
            continue
        unordered = mask & ~(order.anc[i] | order.desc[i] | (1 << i))
        if unordered:
            j = (unordered & -unordered).bit_length() - 1
            a, b = order.events[min(i, j)], order.events[max(i, j)]
            return f"two edits with no proven order: {SL._label(a.play)} ({a.kind}) and {SL._label(b.play)} ({b.kind})"
    for evs in _shared_frames(plays, order):
        for k, a in enumerate(evs):
            if a.kind == "end" or not edits[a.index]:
                continue
            for b in evs[k + 1:]:
                if b.kind == "end" and b.play is not a.play and edits[b.index]:
                    return (f"on one frame the model takes a begin before an end: {SL._label(a.play)} ({a.kind}) "
                            f"before {SL._label(b.play)} (end), where Manim's plays give the clean-up first")
    return None


_TABLE: dict | None = None


def table() -> dict:
    """The classes the model plays: each SDK class (exact, after `played`) the model decides
    a play of, and the model class (`scenelist`'s) it is played as. A class is a row only by
    a recorded case of the differential against the pinned release that plays it, as that
    model class, with the model's lists equal to Manim's after every play
    (`test_every_class_on_the_table_is_played_by_a_recorded_case_with_manims_lists`); a
    reading of its begin, set-up, finish and clean-up is no way onto it. Every other class
    is a stop (`_unported`). `Sequential`, `Parallel` and a narration are the timeline's
    structure, not plays, and are no rows."""
    global _TABLE
    if _TABLE is None:
        from palladion.animation.creation import ShowSubmobjectsOneByOne, Unwrite, Write
        from palladion.animation.fading import FadeIn, FadeOut
        from palladion.animation.indication import Indicate
        from palladion.morph.fade import FadeTransform, FadeTransformPieces
        from palladion.morph.kin import ClockwiseTransform, CounterclockwiseTransform, TransformFromCopy
        from palladion.morph.matching import TransformMatchingShapes
        from palladion.morph.transform import ReplacementTransform

        from .animation import Wait
        from .composition import AnimationGroup, LaggedStart, Succession

        _TABLE = {
            FadeIn: SL.Animation, FadeOut: SL.Animation, Indicate: SL.Animation, Wait: SL.Wait,
            ReplacementTransform: SL.ReplacementTransform, TransformFromCopy: SL.TransformFromCopy,
            FadeTransform: SL.FadeTransform, FadeTransformPieces: SL.FadeTransformPieces,
            TransformMatchingShapes: SL.TransformMatchingShapes,
            ClockwiseTransform: SL.Transform, CounterclockwiseTransform: SL.Transform,
            ShowSubmobjectsOneByOne: SL.ShowSubmobjectsOneByOne, Write: SL.ReversedWrite, Unwrite: SL.ReversedWrite,
            AnimationGroup: SL.AnimationGroup, LaggedStart: SL.AnimationGroup, Succession: SL.Succession,
        }
    return _TABLE


def _unported(item) -> str | None:
    """Why the model does not decide a scene holding `item` (the module's docstring), else
    None."""
    from palladion.narration.narration import Narration

    from .animation import Parallel, Sequential, played
    from .composition import AnimationGroup, Succession
    from .presence import _own_presence

    it = played(item)
    name = type(it).__name__
    if type(it) in (Sequential, Parallel, Narration):
        return None
    if getattr(it, "_layout_calls", None):  # named before the table, which holds no `.animate`
        return f"{name} makes a layout call, which the model does not follow"
    if list(getattr(it, "_structural", list)()):
        return f"{name} poses a member of a layout container, which the model does not follow"
    row = table().get(type(it))
    if row is None:
        return f"{name} is not a class the model plays (no recorded case plays it)"
    for decl in DECLARATIONS:
        fn = getattr(type(it), decl, None)
        if fn is not None and not str(getattr(fn, "__module__", "")).startswith("palladion."):
            return f"{name} declares its own {decl}"
    if isinstance(it, AnimationGroup):
        # its row's model class is `animation_of`'s branch by name (an empty group plays
        # `EmptyGroup`, at whose begin the model stops, as Manim raises)
        if isinstance(it, Succession) and _holds_succession(it):
            return ("a Succession holds a Succession under a member: the arm's port of nested set-ups waits for "
                    "a recorded case")
        own = _own_presence(it, Succession if isinstance(it, Succession) else AnimationGroup)
        return f"{name} has presence of its own ({', '.join(sorted(own))})" if own else None
    model = SL.animation_of(it)
    if type(model) is not row:
        return (f"{name} is played here as the model's {type(model).__name__}, which no recorded case covers "
                f"(they play it as {row.__name__})")
    if type(model) is SL.Transform and not model.replace_mobject_with_target_in_scene and any(
            source is getattr(it, "mobject", None) for _, source in it.replaces()):
        return (f"{name} replaces its source where Manim's keeps it, wearing the target's shape (a named "
                "difference the model does not reproduce)")
    if type(model) is not SL.Animation:
        return None  # a class the model ports by name, with the SDK's own declarations
    subject = {id(h) for h in (getattr(it, "mobject", None), *getattr(it, "mobjects", ())) if h is not None}
    on, off = list(it.introduces()), list(it.removes())
    if any(id(h) not in subject for h in on):
        return f"{name} introduces what is not its subject"
    if any(id(h) not in subject for h in off) or bool(off) != model.is_remover():
        return f"{name} takes off other than Manim's class does"
    for decl in ("replaces", "introduces_at_end", "places", "places_at_end"):
        if list(getattr(it, decl)()):
            return f"{name} declares {decl}, which the model plays as Manim's base Animation does not"
    return None


def _holds_succession(group) -> bool:
    """Whether a Succession lies under any of `group`'s members."""
    from .animation import played
    from .composition import Succession

    stack = [played(a) for a in group.animations]
    while stack:
        x = stack.pop()
        if isinstance(x, Succession):
            return True
        stack.extend(played(a) for a in getattr(x, "animations", ()))
    return False


__all__ = ["TREE_ONLY", "Step", "Verdicts", "table", "verdicts"]
