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

**The model fails closed to the tree** (C3's ruling on stage C's high read, 2026-12-14). It
decides a scene, and so reorders anything, only where every group shape the timeline holds
is one it proves against the release; any other shape is a stop, drawn by the tree, byte-equal
to the tree's arm. The proved shapes (`_unproved` decides, here and nowhere else):

- plays in sequence: `Sequential`s, nested in one another at any depth, and the calls Manim
  makes between their plays (`Scene.add`, `Scene.remove`: `scenelist.from_timeline`);
- a `Parallel`'s leaves that begin together (no anchor, a length fixed before the solve): one
  Manim play, or, where they end apart, its plays with one begin (`scenelist._CoBegin`; their
  fades' copies paint in Manim's order of the fades, each its members' order,
  `PresenceMixin._model_order`);
- a lagged group as one leaf (`AnimationGroup`, `LaggedStart`, `Succession`), as the closed
  table (`table`) plays it.

A group nested in a `Parallel` at any depth (a `Sequential` or a `Parallel` as a child of a
`Parallel` beside another child that plays; a narration plays nothing, so a narration beside
one `Sequential` leaves that `Sequential` in the Parallel's place) is not proved: the release writes it as Manim's structural group
(`AnimationGroup(group=Group())`, `Succession(group=Group())`), whose set-up order among its
siblings', member additions and between-play calls the model does not port, so it stops there
before playing anything. So does a leaf of a `Parallel` that holds other plays and does not
begin with them (an anchor, or a length the solve sets): its play begins apart from the one
begin the model ports.

**A play whose authored duration is under one frame is not proved either** (C3's ruling D, on
the fail-closed wave's fourth read): the model stops on it, a remover or not (`_sub_frame`,
classified once per compile from the authored run times before the declaration pass,
`PresenceMixin.classify_sub_frame_plays`), and the tree decides its timing: a scene with one is
drawn by the tree throughout, as on trunk, so its shapes keep trunk's behaviour, refusals
included. Manim draws such a play once; parity is to come as a proved feature in the compile's
timing solve, not in presence.

**Where the model does not decide** (`Verdicts.stop`, the whole scene then drawn by
presence's tree logic, `presence.py`, as before the model ran):

- a group shape outside the proved set above (`_unproved`);
- a play whose authored duration is under one frame (`_sub_frame`, above);
- an item the model does not port, or one that declares to presence what the model does
  not reproduce (`_unported`): a class not on the model's closed table (`table`: each
  exact class a recorded case plays with Manim's lists, and the model class it is played
  as), or one on it played as another model class. One named exception to the table
  (C3's ruling, 2026-12-12): a class Manim has no counterpart of has no Manim run to
  record, and what it does to the lists is what it declares, so it plays as Manim's base
  `Animation` with the flags its declarations give (`animation.manim_flags`), where they
  pass the base `Animation`'s checks below, its declarations its own. The set is closed
  (`_native_class`): an author's class whose only SDK base is `timeline.Animation` (a
  test's or an example's own), or one the SDK lists by name with its reason
  (`NATIVE_SDK`: `SpringTo`, `GeneratedVideo`); any other SDK class the table lacks is a
  stop, whatever the coverage table files it under (`FrameAnimation`'s one persisting
  frame is not a fresh empty `Mobject` at every move); a declaration (`introduces`, `removes`,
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
from typing import NamedTuple

from . import replacements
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
# before the model ran in presence. A scene the model stops on is byte-equal on it and on the
# default (AD17 binding 2).
TREE_ONLY = _TreeOnly()


class _Tree:
    """The tree's arm: the model runs and gives its verdicts (`Compiler.model_verdicts`), and the
    tree's presence draws every scene, decided or not (the default before AD17's stage C)."""

    def __repr__(self) -> str:
        return "TREE"


TREE = _Tree()


class _Model:
    """The model's arm, the default (AD17 stage C): a scene the model decides is drawn by it,
    its order written by presence's order writer (`PresenceMixin.write_model_order`); a stop
    is drawn by the tree's presence throughout."""

    def write_order(self, compiler, order) -> None:
        compiler.write_model_order(order)

    def __repr__(self) -> str:
        return "MODEL"


MODEL = _Model()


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
    copies: dict = field(default_factory=dict)  # id(a fade's SDK item) -> its copy's place (`_drawn_and_copies`)


@dataclass
class Verdicts:
    """`stop`: why the model does not decide the scene (None: it does). `initial`: the
    top nodes drawn before the timeline, in paint order. `steps`: one per boundary, in the
    model's order. `named`: every top node the model draws at some step, by id. `finish`:
    the ids of the leaves a `Succession` sets up only in its finish (Manim's frame loop
    never reaches their start), whose play draws them from its end alone. The drawn sets
    (`initial`, each step's `drawn`, `named`) are computed on an arm only. `fact`: the stop
    as a clause another message can quote. `reached`: the instants `(id(item), at)` the
    run applied, up to its stop (`_reached`; `Compiler.model_reached`)."""

    stop: str | None = None
    fact: str | None = None  # the stop as a clause, no remedy and no final period (`ModelStops.fact`)
    initial: list = field(default_factory=list)
    steps: list = field(default_factory=list)
    named: dict = field(default_factory=dict)
    finish: set = field(default_factory=set)
    reached: set = field(default_factory=set)


def verdicts(compiler, watch=None) -> Verdicts:
    """The model's verdicts for the compile's scene (the module's docstring). Never raises:
    a failure of the model is a stop. `watch(edge, lists)`, where given, is called with the
    lists before the timeline (`edge` None) and after each event the model applies (`edge`
    the `(item, at)` it sits on, `_edge`), up to a stop (`entries`)."""
    try:
        return _verdicts(compiler, watch)
    except Exception as e:  # noqa: BLE001 (the model never fails a compile: it stops)
        return Verdicts(stop=f"the model raised {type(e).__name__}: {e}", fact=f"the model raised {type(e).__name__}")


class ModelStops(Exception):
    """Where the scene-list model stops (`OnLists.stop`): `str()` is the model's stop;
    `fact` the same as a clause, no remedy and no final period, for a refusal to quote."""

    def __init__(self, fact: str, reason: str):
        super().__init__(reason)
        self.fact = fact


class Edge(NamedTuple):
    """An instant of the timeline as the model's events sit on it (`Compiler.on_lists`):
    `at` of the timeline item `item`, inside the root child `child`. `at` is "begin" (a
    play's begin, after its own additions; the timeline's root for the lists before the
    timeline), "setup" (a `Succession` member's set-up mid-play: `item` the member) or
    "end" (a play's clean-up)."""

    child: object
    item: object
    at: str


class _Stopped:
    def __repr__(self) -> str:
        return "STOPPED"


STOPPED = _Stopped()  # a span's end the model never reached: it stopped while the span was open


class Span(NamedTuple):
    """One stretch over which Manim's lists hold a handle in their family: from `on` to
    `off`, each an `Edge`; `off` None where it stays to the scene's end, `STOPPED` where
    the model stopped while it was open (`OnLists.stop`)."""

    on: Edge
    off: object


class OnLists(NamedTuple):
    """`Compiler.on_lists`' answer: every `Span` up to the model's stop, in time order, and
    `stop`, the `ModelStops` where the model stopped (None where it played the whole
    timeline). Nothing after a stop is known: an open span ends `STOPPED`, and a handle off
    the lists at the stop may come back after it."""

    spans: tuple
    stop: object


def entries(compiler) -> tuple[Verdicts, dict]:
    """The model's verdicts and, by object id, the stretches `[on, off]` (each an `(item,
    at)`, `_edge`; `off` None while open) over which each object stands in the family of Manim's
    scene list (`mobjects`, whose families Manim updates): the lists before the timeline
    (the root, "begin"), then each event in the model's order, up to a stop; an object
    comes on at the event after which it is in the family and goes off at the one after
    which it is not. The family is Manim's `get_mobject_family_members` over the model's
    lists (the members as the lists hold them); a copy the model made (`Made`) is in it by
    id, which no handle shares (handles outlive the run)."""
    from .animation import played

    spans: dict = {}
    held: set = set()

    def watch(edge, sl) -> None:
        nonlocal held
        where = (played(compiler.root_item), "begin") if edge is None else edge
        now = sl.get_mobject_family_members()  # Manim's own: what `update_mobjects` reaches
        for i in now - held:
            spans.setdefault(i, []).append([where, None])
        for i in held - now:
            spans[i][-1][1] = where
        held = now

    return verdicts(compiler, watch), spans


def _at(item) -> str:
    site = getattr(item, "site", None)
    return f"{site[0]}:{site[1]}" if site is not None else "an unknown line"


def _remove_place(root, item) -> str:
    """Where V5's `Remove` `item` stands, of the places the model does not take it in:
    anchored, the whole timeline, or the container that holds it."""
    from .animation import played

    if item._at is not None or item._until is not None:
        return "placed with `.at` or `.until`"
    stack = [played(root)]
    while stack:
        node = stack.pop()
        kids = [played(c) for c in (*getattr(node, "items", ()), *getattr(node, "animations", ()))]
        if any(k is item for k in kids):
            return f"inside a {type(node).__name__} that is not the scene's root Sequential"
        stack.extend(kids)
    return "the whole timeline"


def _verdicts(compiler, watch=None) -> Verdicts:
    from .animation import played

    scene, root_node = compiler.s, compiler.core.root
    root = compiler.root_item
    out = Verdicts()
    if root is None:
        return out
    if watch is not None:  # the lists before the timeline hold whatever the model then decides
        watch(None, _lists(scene))
    for item in compiler.items:
        why = _unported(item)
        if why is not None:
            out.stop, out.fact = why, f"{why}, at {_at(item)}"
            return out
    unproved = _unproved(root)
    if unproved is not None:
        out.stop, out.fact = unproved
        return out
    for item in compiler.__dict__.get("_sub_frame", ()):  # classified before the declaration pass
        out.stop = (f"the model stops: {type(item).__name__} at {_at(item)}: its authored duration is under one "
                    "frame; the tree decides its timing")
        out.fact = f"a play whose authored duration is under one frame, at {_at(item)}"
        return out
    manim = scene._manim
    sl = _lists(scene)
    if manim.unfollowed:
        out.stop = "an owner whose members the author edited where Manim's replace kept them"
        out.fact = "an owner's members were edited where Manim's replace kept them"
        return out

    arm = getattr(compiler, "arm", None) not in (None, TREE)  # the drawn sets: what the model's arm draws
    out.initial = _drawn(sl, root_node) if arm else []
    if (alone := _part_alone(sl, root_node)) is not None:
        _stop_part_alone(out, alone, "before the timeline")
        return out
    solved = compiler.model_frames()  # the build's solved frames, where the compile read them (the solve page)
    plays = SL.from_timeline(root, compiler.core.frame, scene_adds=True, solved=solved)  # a lone Add of no length:
    # `self.add`
    between = {id(a.item) for p in (_plays(plays) if plays is not None else ())
               for a in p.animations if type(a) is SL.SceneRemove}
    for item in compiler.items:  # a Remove the model takes as `Scene.remove` only where no recorded case is missing
        if SL._is_remove(item) and id(item) not in between:
            where = _remove_place(root, item)
            out.stop = (f"the model stops: the Remove at {_at(item)} is {where}; put it between two children of the "
                        "scene's root Sequential, with no anchor")
            out.fact = f"a Remove {where}, at {_at(item)}"
            return out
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
        out.fact = f"the plays run {frames:.0f} frames, over the model's limit of {FRAME_LIMIT:,}"
        return out
    order = SL._Order(plays, fps, solved)
    owned = compiler.__dict__.get("_owners")
    taken = getattr(getattr(owned, "scene_list", None), "contradicted", ())
    # the owners' table orders a Par by the tree's windows only where presence stops by that name
    assert {c.text for c in taken} <= {c.text for c in order.contradicted}, \
        f"internal: the owners' table took the tree's order at {[c.text for c in taken]}, presence did not"
    if order.contradicted:
        out.stop = f"the model stops: {order.contradicted[0].text}"
        out.fact = order.contradicted[0].text
        return out
    if order.concurrent:
        # a Wait's play runs Manim's `Scene.add` on its empty mobject, which takes the
        # foreground families out and appends them again: with a foreground, an edit
        fg = bool(manim.foreground)
        edits = [fg or not all(isinstance(a, SL.Wait) for a in SL._all_animations(e.play.animations))
                 for e in order.events]
        for e in order.events:  # an `Add` begun with the play beside it (`SL._CoBegin`) ends with no
            # edit: its finish steps nothing and its clean-up does nothing (`SL.Add`); kept to that
            # shape, the one the recorded rows pin (`rows.json`'s `zero`)
            if e.kind == "end" and getattr(e.play, "co", None) is not None \
                    and all(type(a) is SL.Add for a in e.play.animations):
                edits[e.index] = False
        first: dict = {}  # id(_CoBegin) -> the first of its plays' begins: they begin together (`SL._CoBegin`)
        together: dict = {}  # that first begin's index -> every one of the plays' begin indices
        for e in order.events:
            co = getattr(e.play, "co", None) if e.kind == "begin" else None
            if co is not None:
                i = first.setdefault(id(co), e.index)
                together.setdefault(i, []).append(e.index)
                edits[i] = edits[i] or edits[e.index]
                if i != e.index:
                    edits[e.index] = False
        why = _order_stop(order, edits, together)
        if why is not None:
            out.stop = out.fact = why  # already a clause naming both plays
            return out
    if owned is not None and owned.diverged:
        out.stop = out.fact = "the model stops: the list replay places a replacement in a different slot from its owner"
        return out
    # as `scenelist.run` sets up a run, guards on (the compile's), no order check (presence's
    # own rule for edits with no proven order, `_order_stop`)
    sl._guarded = True
    sl._open = SL._under_par(plays)  # `_guard`'s: plays another play may be open beside
    sl._pads, sl._reversed = {}, {}
    sl._fg_start = [(f, sl.family(f)) for f in sl.foreground_mobjects]
    sl._marks = None
    plans: dict = {}
    if not isinstance(plays, SL.Play):  # the lists before the timeline; a root that is its own play is
        out.reached.add((id(played(root)), "begin"))  # reached at that play's begin event alone, below
    for ev in order.events:
        sl._event = ev.index
        # A collection selected by an effect is not a placement. The
        # list replay can still decide if its implicit add is a visual
        # no-op (e.g. a fade of the last two already adjacent drawings).
        before = None
        if ev.kind == "begin" and not compiler._manim_clock():
            for a in ev.play.animations:
                if _selects_collection(a) and id(a.mobject) not in sl.get_mobject_family_members():
                    before = _drawn(sl, root_node)
                    break
        prior = len(sl.writes)
        try:
            SL._apply(ev, sl, plans, fps)
        except (SL.ManimRaises, SL.Unmodelled) as e:
            out.stop, out.fact = f"the model stops: {e}", _stop_fact(e, ev)
            return out
        if before is not None and before != _drawn(sl, root_node):
            out.stop = out.fact = "the model stops: a collection effect would introduce or reorder drawings"
            return out
        if not compiler._manim_clock() and any(
                id(w.source) not in sl.family(w.target) and id(w.source) in sl.get_mobject_family_members()
                for w in sl.writes[prior:]):
            out.stop = out.fact = "the model stops: a second collection would keep a departed source on screen"
            return out
        out.reached |= _reached(ev, compiler)
        if ev.kind == "begin" and ev.play is plays:
            out.reached.add((id(played(root)), "begin"))
        if (alone := _part_alone(sl, root_node)) is not None:
            _stop_part_alone(out, alone, f"after the {ev.kind} of {_play_name(ev)}")
            return out
        step = _step(ev, sl, root_node, compiler, arm)
        if step is not None:
            out.steps.append(step)
        if watch is not None:
            edge = _edge(ev, compiler)
            if edge is not None:
                watch(edge, sl)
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


def _selects_collection(a):
    """A non-introducing effect on a plain group, including a wrapped selection."""
    if a.is_introducer():
        return False
    if type(a) is SL.AnimationGroup or type(a) is SL.Succession:
        return any(_selects_collection(x) for x in a.animations)
    return type(a) is SL.Animation and a.mobject is not None and not isinstance(a.mobject, SL.Made) \
        and a.mobject.node is None


def _unproved(root) -> tuple[str, str] | None:
    """The fail-closed rule (the module's docstring): for the first child of a `Parallel`, in
    the timeline's order, that takes the Parallel out of the proved set, the model's stop and
    its fact; None where every group shape is one the model proves."""
    from .animation import Animation as SdkAnimation, Parallel, Sequential, played

    def plays(c) -> bool:  # a narration, or a call between plays, plays nothing on the lists
        return isinstance(c, (Sequential, Parallel, SdkAnimation)) and not SL._no_play(c)

    def begins_with_the_play(c) -> bool:  # a leaf `scenelist.from_timeline` puts in the one play
        # or the one begin (`_CoBegin`): no anchor, a length fixed before the solve
        return isinstance(c, SdkAnimation) and c._at is None and c._until is None and c.length[0] == "fixed"

    def first(item):
        item = played(item)
        if not isinstance(item, (Sequential, Parallel)):
            return None
        kids = [played(c) for c in item.items]
        # a Parallel with one child that plays (a narration beside a Sequential) is that child in place
        beside = isinstance(item, Parallel) and sum(plays(c) for c in kids) > 1
        for c in kids:
            if beside and isinstance(c, (Sequential, Parallel)):
                return c, "nested"
            if beside and plays(c) and not begins_with_the_play(c):
                return c, "apart"
            got = first(c)
            if got is not None:
                return got
        return None

    got = first(root)
    if got is None:
        return None
    item, why = got
    what = type(item).__name__
    if why == "nested":
        return (f"the model stops: the {what} at {_at(item)} is nested in a Parallel, a group shape the model does "
                "not prove (the release's structural group), so the tree draws the scene",
                f"a {what} nested in a Parallel, at {_at(item)}")
    return (f"the model stops: the {what} at {_at(item)} is in a Parallel beside other plays and does not begin with "
            "them (an anchor, or a length the solve sets), a group shape the model does not prove, so the tree draws "
            "the scene", f"a {what} in a Parallel that does not begin with its other plays, at {_at(item)}")


def _stop_part_alone(out, alone, when: str) -> None:
    part, top = alone
    what = f"{type(part).__name__} {getattr(part.node, 'key', None) or ''}".rstrip()
    owner = top.key or top.type_name
    out.stop = (f"the model stops: {when}, Manim's list holds {what} without its owner {owner}, so Manim draws "
                f"the part alone, where presence draws {owner} whole")
    out.fact = f"{what} on Manim's list without its owner {owner} ({when})"


def _play_name(ev) -> str:
    items = _sdk_items(ev.play.animations)
    if not items:
        return "a play"
    it = items[0]
    site = getattr(it, "site", None)
    return f"{type(it).__name__}" + (f" at {site[0]}:{site[1]}" if site else "")


def _lists(scene) -> SL.SceneList:
    """The model's lists before the timeline: Manim's `mobjects` and `foreground_mobjects` as
    `scene.add` and the rest left them, members as the hand-over leaves them, the author's
    later edits of kept members read first (`owners.table`'s: `unfollowed`)."""
    from .owners import _members_now

    manim = scene._manim
    for key in list(manim.members):
        manim.of(manim.members[key][0])

    def members(h) -> tuple:
        return tuple(manim.of(h)) if id(h) in manim.members else _members_now(h)

    return SL.SceneList(list(manim.mobjects), list(manim.foreground), members=members)


def initial_lists(scene) -> SL.SceneList:
    """The scene's lists before its timeline, as the model starts from them (the public
    seam for a consumer outside this module)."""
    return _lists(scene)


def _plays(node) -> list:
    if isinstance(node, SL.Play):
        return [node]
    return [p for c in node.children for p in _plays(c)]


def _name(out: Verdicts, nodes) -> None:
    for n in nodes:
        out.named.setdefault(id(n), n)


def _part_alone(sl, root_node):
    """A mobject the model's lists hold whose node is a part below an owner's node, where no
    entry holds that owner's own handle: `(part, owner's top node)`, else None. Manim draws
    such a part alone (a remover's subject never on screen, a member its owner's removal left
    on the list); presence draws an owner's node whole, below it today's visibility (AD17
    binding 1), so it would draw the owner's other members and not the part: a stop."""
    fam: list = []
    for m in SL.list_update(sl.mobjects, sl.foreground_mobjects):
        fam.extend(sl.get_family(m))
    whole, parts = set(), {}
    for h in fam:
        n = None if isinstance(h, SL.Made) else getattr(h, "node", None)
        if n is None:
            continue
        top = n
        while top.parent is not None and top.parent is not root_node:
            top = top.parent
        if top.parent is None and top.type_name == "Scene" and top is not root_node:
            continue  # another scene's
        if top is n:
            whole.add(id(top))
        else:
            parts.setdefault(id(top), (h, top))
    for tid, got in parts.items():
        if tid not in whole:
            return got
    return None


def _drawn(sl, root_node) -> list:
    """The top nodes the model's lists draw now, in paint order (each at its last place):
    Manim's renderer draws `list_update(mobjects, foreground_mobjects)`, the scene list
    without its foreground entries and then the whole foreground in its order."""
    return _drawn_and_copies(sl, root_node)[0]


def _drawn_and_copies(sl, root_node) -> tuple[list, dict]:
    """`_drawn`, and where each open fade's copy draws among those top nodes: by its SDK
    item's id, the top node drawn just below it (None: below them all). Manim's
    `FadeTransform` plays `Group(source, target.copy())` (transform.py:846), which the play's
    begin appends to the scene list (`Scene.add`, scene.py:509-514); the camera draws the
    families of `list_update(mobjects, foreground_mobjects)` with each object at its last
    place (`extract_mobject_family_members`, `remove_list_redundancies`: family.py,
    iterables.py:257). So the copy draws at its group's place, and its source at the source's
    last place: directly below the copy where nothing later holds the source, above it where
    the foreground or a later entry does."""
    fam: list = []
    for m in SL.list_update(sl.mobjects, sl.foreground_mobjects):
        fam.extend(sl.get_family(m))
    place: dict = {}
    for k, h in enumerate(SL._remove_list_redundancies(fam)):
        if isinstance(h, SL.Made) and h.kind == "copy" and isinstance(h.animation, SL.FadeTransform) \
                and getattr(h.animation, "item", None) is not None:
            place[("copy", id(h.animation.item))] = None
            continue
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
    drawn, copies, below = [], {}, None
    for key, top in place.items():
        if top is None:
            copies[key[1]] = below
        else:
            drawn.append(top)
            below = top
    return drawn, copies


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


def _stop_fact(e, ev) -> str:
    """A stop at an event as a clause (`Verdicts.fact`)."""
    at = SL._label(ev.play)
    if isinstance(e, SL.ManimRaises):
        return f"Manim raises at {at}"
    kind = getattr(e, "kind", None)
    if kind == "padding":
        return f"an edit through a list Manim's alignment padded, at {at}"
    if kind == "unwrite":
        return f"a list edit while a reversed Write is open, at {at}"
    if kind == "self_containing":
        return f"a replace that makes an owner hold itself, at {at}"
    return f"{at} reaches what the model does not port"


def _edge(ev, compiler) -> tuple | None:
    """The `(item, at)` an event sits on (`Edge`): a play's begin ("begin") and its clean-up
    ("end") at its item, a `Succession` member's set-up ("setup") at the member; None for an
    event that changes no list (the last member finished) or names no SDK item."""
    if ev.kind == "frame":
        _, _, succession, k = ev.data
        if k >= len(succession.animations):
            return None  # the last member finished, none set up: no list changes
        member = getattr(succession.animations[k], "item", None)
        return None if member is None else (member, "setup")
    play = ev.play
    at = "begin" if ev.kind == "begin" else "end"
    item = play.item if play.item is not None else _together(play, compiler, at)
    return None if item is None else (item, at)


def _reached(ev, compiler) -> set:
    """The instants `(id(item), at)` an applied event stands for (`Compiler.model_reached`):
    a play's begin ("begin") and clean-up ("end") at the play's own item, the items of its
    direct animations and the item its edges sit on (`_edge`); a `Succession` member set up
    mid-play (at a frame: "setup") at the member."""
    if ev.kind == "frame":
        edge = _edge(ev, compiler)
        return set() if edge is None else {(id(edge[0]), "setup")}
    at = "begin" if ev.kind == "begin" else "end"
    items = {ev.play.item, *(a.item for a in ev.play.animations)}
    edge = _edge(ev, compiler)
    if edge is not None:
        items.add(edge[0])
    return {(id(x), at) for x in items if x is not None}


def _step(ev, sl, root_node, compiler, arm: bool = True) -> Step | None:
    edge = _edge(ev, compiler)
    if edge is None:
        return None
    drawn, copies = _drawn_and_copies(sl, root_node) if arm else ([], {})
    return Step("frame" if ev.kind == "frame" else ev.kind, edge[0], "end" if edge[1] == "end" else "start",
                ev.index, drawn, _sdk_items(ev.play.animations), copies)


def _together(play, compiler, at: str = "begin"):
    """The item whose edges a play of a `Parallel`'s leaves ending together sits on: the
    `Parallel` itself where the play is all of it (so its end is the instant the tree names
    for what follows it), else its first leaf. It reads the tree (the model never reads an
    interval, so it answers from the frame clock's declaration pass on): a timeline group,
    which the compile always makes an interval of. Where the compile read solved frames
    (never under Manim's frame clock), the clean-up ("end") sits on the `Parallel` only
    where the `Parallel`'s solved end is the play's (the solve page's B6): one held past its
    leaves' ends (a later pin's hold bought on it) leaves the clean-up on the first leaf, the
    frame the edit ran."""
    from .animation import Parallel, Sequential, played

    first = play.animations[0].item
    place = compiler.places.get(id(first)) if first is not None else None
    parent = place.parent if place is not None else None
    ids = {id(a.item) for a in play.animations}
    if isinstance(parent, (Parallel, Sequential)) and parent._at is None and parent._until is None \
            and {id(played(c)) for c in parent.items} == ids:
        solved = compiler.model_frames() if at == "end" else None
        if solved is not None:
            mine, ends = solved.get(id(parent)), [solved.get(id(a.item)) for a in play.animations]
            if mine is not None and None not in ends and mine[1] != max(x[1] for x in ends):
                return first
        return parent
    return first


def _shared_frames(order) -> list:
    """The events each Parallel the order times proves on one frame, per frame, in
    canonical order: every such Parallel's own windows (`_Order.par_windows`: its solved
    frames where the solve ordered it, else `scenelist._windows` from its start), over all
    the events under it, not only the innermost's, so two events in inner Parallels of
    their own that an outer one puts on one frame meet here."""
    rank = {id(e): k for k, e in enumerate(order.events)}
    out: list = []
    for got in order.par_windows.values():
        same: dict = {}
        for e, lo, hi in got:
            if lo == hi:
                same.setdefault(lo, []).append(e)
        out += [sorted(evs, key=lambda e: rank[id(e)]) for evs in same.values()]
    return out


def _order_stop(order, edits: list, together: dict | None = None) -> str | None:
    """A stop where two events that may edit the lists (`edits`, per event) have no proven
    order, or where a frame proven shared holds a set-up the canonical order takes before
    another play's clean-up (the module's docstring). `together` maps the first begin of
    plays that begin together (`SL._CoBegin`, applied whole at that event, the others'
    begins editing nothing) to all their begins: one instant, so what any of them is
    proven before or after, that event is too."""
    n = len(order.events)
    mask = sum(1 << i for i in range(n) if edits[i])
    known = [order.anc[i] | order.desc[i] | (1 << i) for i in range(n)]
    for i, js in (together or {}).items():
        group = sum(1 << j for j in js)
        for j in js:
            known[i] |= known[j]
        for x in range(n):
            if known[x] & group:
                known[x] |= 1 << i
    for i in range(n):
        if not edits[i]:
            continue
        unordered = mask & ~known[i]
        if unordered:
            j = (unordered & -unordered).bit_length() - 1
            a, b = order.events[min(i, j)], order.events[max(i, j)]
            return f"two edits with no proven order: {SL._label(a.play)} ({a.kind}) and {SL._label(b.play)} ({b.kind})"
    for evs in _shared_frames(order):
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
    structure, not plays, and are no rows. A row may hold several model classes, one per
    form the model plays the class in, each admitted by its own recorded case: `Add` with
    a run time, or beside other animations in a play, is Manim's `Add` animation
    (`SL.Add`, `animation_of`'s); `Add` of no length standing alone in a `Sequential` is
    Manim's `Scene.add` between plays (`SL.SceneAdd`, `scenelist.from_timeline`'s). V5's
    `Remove` (`palladion.animation.remove`, a row only where it is importable) is Manim's
    `Scene.remove` between plays (`SL.SceneRemove`, `from_timeline`'s alone): its lists
    follow Manim, what it draws is presence's (a named difference)."""
    global _TABLE
    if _TABLE is None:
        from palladion.animation.add import Add
        from palladion.animation.creation import (Create, DrawBorderThenFill, ShowSubmobjectsOneByOne, Uncreate,
                                                  Unwrite, Write)
        from palladion.animation.fading import FadeIn, FadeOut
        from palladion.animation.growing import GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint
        from palladion.animation.indication import Indicate, ShowPassingFlash, Wiggle
        from palladion.animation.movement import MoveAlongPath
        from palladion.animation.pointwise import ApplyMatrix
        from palladion.animation.rotation import Rotate
        from palladion.mobject.animate import AnimationBuilder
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
            ShowSubmobjectsOneByOne: SL.ShowSubmobjectsOneByOne, Write: (SL.ReversedWrite, SL.Animation),
            Unwrite: SL.ReversedWrite,
            # the rows head's: Manim's base `Animation` with each class's flags (a `Transform`
            # subclass among them aligns its subject with a copy of itself, which pads nothing)
            Create: SL.Animation, Uncreate: SL.Animation, DrawBorderThenFill: SL.Animation,
            ShowPassingFlash: SL.Animation, GrowArrow: SL.Animation, GrowFromCenter: SL.Animation,
            GrowFromEdge: SL.Animation, GrowFromPoint: SL.Animation, Rotate: SL.Animation, Wiggle: SL.Animation,
            MoveAlongPath: SL.Animation, ApplyMatrix: SL.Animation,
            AnimationGroup: SL.AnimationGroup, LaggedStart: SL.AnimationGroup, Succession: SL.Succession,
            AnimationBuilder: SL.Animation, Add: (SL.Add, SL.SceneAdd),
        }
        try:  # V5's, which may land before or after this table
            from palladion.animation.remove import Remove
        except ImportError:
            pass
        else:
            _TABLE[Remove] = SL.SceneRemove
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
    if type(it) in (Sequential, Parallel, Narration) or SL._no_play(it):
        return None
    if getattr(it, "_layout_calls", None):  # before the table: its `.animate` row plays no layout call
        return f"{name} makes a layout call, which the model does not follow"
    if list(getattr(it, "_structural", list)()):
        return f"{name} poses a member of a layout container, which the model does not follow"
    row = table().get(type(it))
    native = row is None and _native(it)
    if native:  # no Manim run to record: Manim's base `Animation` with the flags its declarations give
        row = SL.Animation
    if row is None:
        return f"{name} is not a class the model plays (no recorded case plays it)"
    if native:  # what is proved: Manim's base `Animation` of one subject, grouped as the base groups it
        subject = getattr(it, "mobject", None)
        if [id(h) for h in getattr(it, "mobjects", ())] != ([id(subject)] if subject is not None else []):
            return f"{name} has subjects other than its one `mobject`, which the model plays as Manim's base " \
                   "Animation of one does not"
        if [id(h) for h in it._grouped_mobjects()] != ([id(subject)] if subject is not None else []):
            # a group holding it gathers what it names, where Manim's base `Animation` gathers its subject
            return f"{name} groups other than its subject (`_grouped_mobjects`), which the model plays as Manim's " \
                   "base Animation does not"
    for decl in DECLARATIONS if not native else ():  # a native class's declarations are what it does
        fn = getattr(type(it), decl, None)
        if fn is not None and not str(getattr(fn, "__module__", "")).startswith("palladion."):
            return f"{name} declares its own {decl}"
    if row is SL.SceneRemove:  # played only as `from_timeline` places it (`scene_adds`), never `animation_of`'s
        return None if getattr(it, "_subjects_given", None) is not None else \
            f"{name} does not keep its subjects as given"
    if isinstance(it, AnimationGroup):
        # its row's model class is `animation_of`'s branch by name (an empty group plays
        # `EmptyGroup`, at whose begin the model stops, as Manim raises)
        if isinstance(it, Succession) and _holds_succession(it):
            return ("a Succession holds a Succession under a member: the arm's port of nested set-ups waits for "
                    "a recorded case")
        own = _own_presence(it, Succession if isinstance(it, Succession) else AnimationGroup)
        return f"{name} has presence of its own ({', '.join(sorted(own))})" if own else None
    model = SL.animation_of(it)
    rows = row if isinstance(row, tuple) else (row,)
    if type(model) not in rows:
        return (f"{name} is played here as the model's {type(model).__name__}, which no recorded case covers "
                f"(they play it as {' or '.join(r.__name__ for r in rows)})")
    if type(model) is SL.Transform and not model.replace_mobject_with_target_in_scene and any(
            source is getattr(it, "mobject", None) for _, source in replacements.of(it)):
        return (f"{name} replaces its source where Manim's keeps it, wearing the target's shape (a named "
                "difference the model does not reproduce)")
    if type(model) is not SL.Animation:
        return None  # a class the model ports by name, with the SDK's own declarations
    subject = {id(h) for h in ((getattr(it, "mobject", None),) if native else
                               (getattr(it, "mobject", None), *getattr(it, "mobjects", ()))) if h is not None}
    on, off = list(it.introduces()), list(it.removes())
    if any(id(h) not in subject for h in on):
        return f"{name} introduces what is not its subject"
    if any(id(h) not in subject for h in off) or bool(off) != model.is_remover():
        return f"{name} takes off other than Manim's class does"
    for decl in ("replaces", "introduces_at_end", "places", "places_at_end"):
        if list(replacements.of(it) if decl == "replaces" else getattr(it, decl)()):
            return f"{name} declares {decl}, which the model plays as Manim's base Animation does not"
    return None


def NATIVE_SDK() -> tuple:
    """The SDK's own classes the model plays as native (`_native`), each with its reason:
    a class Manim has no counterpart of, whose list effects are its declarations."""
    from palladion.animation.spring import SpringTo
    from palladion.generation.generation import GeneratedVideo

    return (
        # a spring a native scene writes (Manim's scripts simulate theirs with updaters): it
        # moves its subject and declares nothing, so it plays as the base `Animation` of it
        SpringTo,
        # a generated video's cut: no subject and nothing drawn on the scene's lists, and
        # neither it nor `_Generated` declares anything: the ruled play of an item with no
        # subject (Manim's base `Animation` of an empty `Mobject`)
        GeneratedVideo,
    )


def _native(item) -> bool:
    """Whether `item` (as played) is of a class Manim has no counterpart of (`_native_class`)."""
    from .animation import Animation
    from .composition import AnimationGroup

    return isinstance(item, Animation) and not isinstance(item, AnimationGroup) and _native_class(type(item))


def _native_class(cls) -> bool:
    """A closed set (C3's ruling): an author's class, which no SDK module defines and none of
    whose bases but `timeline.Animation` (and what it inherits) an SDK module defines, a
    test module's class standing as an author's; or a class on `NATIVE_SDK`. Every other
    SDK class, a counterpart of Manim's or not (`FrameAnimation`, `Hold`), is a table row
    or a stop."""
    from .animation import Animation
    from .composition import AnimationGroup

    if not issubclass(cls, Animation) or issubclass(cls, AnimationGroup) or cls is Animation:
        return False
    if cls in NATIVE_SDK():
        return True

    def sdk(c) -> bool:
        mod = f"{c.__module__}."
        return mod.startswith("palladion.") and ".tests." not in mod

    base = set(Animation.__mro__)
    return not any(sdk(c) for c in cls.__mro__ if c not in base)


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


__all__ = ["MODEL", "TREE", "TREE_ONLY", "Step", "Verdicts", "table", "verdicts"]
