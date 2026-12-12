# Positional stops: the cut rule

Plan page for a head of `V3` (child of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`; design: its `AD17`, "What stage A reaches"). Owner: `V3`. Consumers: `V5` (`Compiler.on_lists` for the updater emitter, `Compiler.model_reached` for `Remove`). Read once in draft, its findings taken; C3 accepted the text on 2026-12-12.

V3's sixth head in C3's order. It is built on the owners follow-up head, which stacks
on the rows head (c65aec040). Today a scene the scene-list
model cannot decide (`listpresence._verdicts`) stops before the timeline: no event
is applied, every listed handle's span is `[root begin, STOPPED]`, and
`Compiler.model_reached` answers False for every item. With this head, a stop that
one place in the timeline causes is put at that place instead. The run applies the
events before the place, fills `reached`, `steps` and the spans there, and stops at
the place. The consumers are `Compiler.on_lists` (V5's updaters read its spans even
when the model stops) and `model_reached` (V5's `Remove`).

Why it matters: every stop is taken before the timeline, so one item the model cannot
decide leaves its whole scene without an answer, and the consumers get nothing:
`on_lists` gives V5's updaters no span, and `model_reached` gives `Remove` no reached
event. Few scenes are wholly on the table: V10's cut puts at most 147 of the owner's
4,983 scenes there. Placing the stop gives a scene whose stop one place causes its
answers up to that place.

## What must be true (binding)

**P1, the prefix claim.** Take every event the run applies before a stop. Each gets
the answer the whole run would give it, whatever the stopping cause does. That
covers the lists after the event, its `reached` instants, its `Step` and drawn
sets, and the span edges it records. "The whole run" is the model's canonical run
of the same scene in which the stopping item has any list effect at all (any
model class, any number of `Succession` set-ups). The model's implementation
limits are set aside (the frame limit, `_TIMED_EVENTS`). For the order stops, P1
additionally means this: each editing event before the cut has the same lists in
every order of events the tree allows. That is the property the order check gives
a run that passes it.

**P2, the cut for an item.** This applies to an unported item `u`, and to a
`Remove` the model does not take in its place. Let `U` be the outermost `Par`
holding `u`'s play whose `timed` is set by `from_timeline` (`Par.timed`, whether or
not `_Order` honours it under `_TIMED_EVENTS`), or that play itself if no such
`Par` holds it. Let `f`
be `U`'s first event in canonical order. The cut is the earliest event in
canonical order that is under `U` or is not in `anc[f]`. "`u`'s play" is the
`Play` whose animations, nested ones included (`SL._all_animations`), hold the SDK
item `u`.

**P3, the cut for the order stop.** Let `i` be the lowest editing event with an
unordered editing partner (the first loop of `_order_stop`). The cut is the earliest
event in canonical order that is not in `anc[x]` for every editing event `x` at or
after `i`: an event is applied, and keyed in `reached`, only if it is proven before
every editing event the run leaves unapplied. Below `i` every editing event
qualifies (see the argument), so the cut moves back from `i` only past non-editing
events, such as a `Wait` the tree does not order against the stop's pair.

**P4, the cut for the shared-frame check.** Let `a` be the earliest event over
every flagged pair, where a flagged pair is an editing begin or set-up `a` that the
canonical order takes before an editing clean-up `b` on one proven frame. It is not
taken from the pair the check returns first: `_shared_frames` walks timed `Par`s
and frames in no canonical order. The cut is the earliest event that is `a` or is
not in `anc[x]` for every editing event `x` at or after `a`, as in P3. Both scans,
the unordered pairs and the shared frames, run in full whatever the other finds:
today `_order_stop` returns at the first unordered pair and never runs the second,
which would leave a flagged frame earlier than that pair unseen.

**P5, several causes.** The cut is the earliest over every placeable cause present:
every unported item (not only the first that `compiler.items` yields), every
misplaced `Remove`, the unordered pairs and the shared frames. The stop text and
`fact` are the ones today's order of checks gives: unported, then unfollowed owner,
then misplaced `Remove`, then frame limit, then order (the pair's text before the
shared frame's, as today). A scene keeps its text, and the place is the earliest
cut. A raise while applying (`ManimRaises`, `Unmodelled`) at an event `e` before
the cut moves the place to `e`, with `e` unreached; where a placed cause is
present, the text and `fact` stay that cause's (the highest in today's order), and
where none is, the raise's own text stands as today.

**P6, the causes that stay before the timeline.** These are the unfollowed owner,
since its lists are wrong before the first event, and the frame limit, a cost
guard over all plays. If either is present, the cut is before the timeline, as
today, whatever text the scene reports. The same holds when no play holds a
stopping item (P2 finds no `u`'s play), and when building the plays or the order
over a stand-in raises (`from_timeline`, `_Order`, `_framed`, `_order_stop`), and
when applying the prefix raises anything other than `ManimRaises` or `Unmodelled`.
In each of these cases the run falls back to today's stop before the timeline, with
today's text. The exception is caught inside `_verdicts`, so it never reaches
`verdicts()`' catch-all, whose "the model raised" text and empty `reached` are
neither today's answer nor this one.

**P7, the texts.** No stop text, `fact` or `ModelStops` message changes. The census's
stopped and decided counts do not move.

## The argument

The run applies events in canonical order: `_Order.events`, Kahn's topological
order over the tree's edges, with ties broken by position in the authored `linear`
order. An event's lists are the result of applying every lower-indexed editing
event. So P1 holds for an event `e` before the cut if two things are true. The set
of events before `e`, and their order, must be the same in the whole run. And none
of them may be one whose effect depends on the stopping cause.

The facts leaned on, each checkable in `scenelist.py` at c65aec040 (they were first
checked at the model table, 98b361fce; what the rows head changed is listed after F7):

- **F1.** Plays are built per subtree. `from_timeline` builds each child
  independently, and a play's animations come from `animation_of` on its own
  items. A stand-in for `u` (the base `Animation` or the group branch by name)
  changes nothing outside `u`'s play.
- **F2.** A play's events are `[begin, frame set-ups..., end]`, chained in order
  (`relate` on a `Play`). The set-ups come from `_frame_activations(play)`, which
  depends on that play's own animations. They are the only part of a play's
  events that depends on the model class.
- **F3.** A play's length is the SDK item's `run_time` (`_animation_of`:
  `run_time = item.run_time`), not the model class's. Whether a `Par` is timed
  (`_allowed`, `_plain`, anchors) depends on SDK classes and anchors, not on model
  classes. Whether `_Order` honours a timed `Par` additionally depends on its event
  count (`_TIMED_EVENTS`), which `u`'s set-ups change.
- **F4.** Edges outside timed `Par`s touch a play only at its begin and end. A `Seq`
  joins the `sinks` of one child to the `sources` of the next; a play's source is
  its begin and its sink is its end. An untimed `Par` adds no edge between
  branches. A timed `Par` adds window edges and same-frame chain edges over every
  event under it, frame set-ups included.
- **F5.** `_Order` is a linear extension of the tree's edges, and `anc`/`desc` are
  their transitive closure.
- **F6.** Every source of `U` gets the same predecessors from outside `U`: a `Seq`
  edge reaches all of `sources(U)` or none, and no timed `Par` lies above `U`. So
  `anc[f]` is contained in the ancestors of every event under `U`, whether or not
  `_Order` honours `U` as timed. (When it does, the sources are also chained and
  every event under `U` descends from `f`; the argument needs only the weaker
  fact.)
- **F7.** In `_order_stop`, `j > i`. The loop takes `i` ascending, and an unordered
  relation is symmetric. A partner `j < i` would have made the loop return at `j`.

All seven still hold at c65aec040. The rows head changed three things the facts touch,
and none moves one:

- `_WINDOW_LEAVES` gained `.animate` and the thirteen one-subject kinds. Whether a `Par`
  is timed is still read from SDK class names (`_allowed`), so F3 holds. More `Par`s are
  now timed, which makes more `U`s exist, and P2 already covers that case.
- Native classes play as the base `Animation` (`_native_class`, `NATIVE_SDK`). That
  changes which items are unported, not how a play is built, so F1 and F2 hold.
- `_verdicts` sets `_open = _under_par(plays)` (47bb23d6f), as `scenelist.run` does.
  `_under_par` reads only the tree's shape. `_guard` reads only its own play's
  animations and the scene's state at that play's begin, so F1 holds. Under `_open`
  more prefix alignments are recorded without pairing, so a later edit in the prefix
  may raise. That raise is P5's "a raise before the cut moves the place".

The owners follow-up changes the stop trigger, seeding and codes, none of which F1 to
F7 name. The facts are re-checked on that head when it lands.

**For an unported `u` (P2).**

1. *Nothing in the prefix depends on `u`'s events.* Only `U`'s events depend on
   `u`'s model class. Outside `U` there is no timed `Par` holding `u` (`U` is the
   outermost), so by F4 `U` touches the rest of the graph only through its sources
   and sinks under `Seq` edges. Those are `U`'s first and last events, or `u`'s
   begin and end when `U` is the play itself, and none of them depends on the
   model class (F2). By F3, `U`'s own timed-ness, the only place `_TIMED_EVENTS`
   could bite, sits inside `U`. So the edges among events outside `U`, and the
   edges into `f`, are the same for every model class of `u`.
2. *The prefix is the same in the whole run.* Every event before the cut is in
   `anc[f]`. No event under `U` is popped before `f` (`f` is `U`'s first). Events
   before `f` have no predecessor under `U`. Adding or removing set-ups inside
   `U`'s play shifts the `linear` positions of later events uniformly. So Kahn's
   pops up to `f` are the same events in the same order for every model class of
   `u`.
3. *`u` cannot reach back.* Every event before the cut is in `anc[f]`, so by F6
   it is proven before every event of `U`. An event that comes earlier in canonical
   order but is not in `anc[f]` might follow `u` in Manim. In the canonical run it
   might also come after `u`'s set-ups, once the real class adds edges inside `U`.
   That is why the cut is the earliest such event, and not `u`'s begin. In a `Seq`
   the cut is `u`'s play's begin. Under an untimed `Par` it moves back to the first
   event the tree does not order before `f`, often the `Par`'s own first event.

Why `U` is widened to the outermost timed `Par`, and is not just `u`'s play: inside
a timed `Par`, `u`'s set-ups carry windows, and the same-frame chain sorts them
among other branches' events by rank. A real class with set-ups can add an edge
`u.setup -> a`, which orders `a` after `u`'s begin where the stand-in did not. And
enough set-ups push the `Par` past `_TIMED_EVENTS`, which removes its timed edges
and can turn an ordered pair into an order stop. Both effects are confined to that
`Par`, so cutting before its first event covers them. The cost: an unported item
under a timed `Par` gives no prefix inside that `Par`. Narrated scenes are
anchored, so their `Par`s are untimed and rarely pay this cost.

**For the order stop (P3).** By F7 and the loop, `i` is the lowest-indexed editing
event with any unordered editing partner. So every editing event `e < i` is ordered
against every editing event, which puts every editing event in `anc[e]` or
`desc[e]`. The editing events before `e` in any order the tree allows are then
exactly `e`'s editing ancestors. They are pairwise ordered (both lie below `i`), so
they are applied in one order. `e`'s lists are therefore the same in every allowed
order. `i` is not applied, since its partner `j` might come before it. A
non-editing event changes no list, but its answer (its `reached` instant, its
drawn sets) is about where it falls against the edits. One the tree does not order
against an unapplied edit, such as a `Wait` with no foreground beside the pair,
may fall after that edit in time, so P3 applies it only if it is in `anc[x]` for
every unapplied editing `x`. Every editing event below `i` passes that test (it is
ordered against every editing event, and the unapplied ones are not before it), so
the cut differs from `i` only by such non-editing events. With stand-ins present, a
pair can involve `U`'s events. Then the order-stop cut is at or after the unported
cut, because every event before the unported cut is in `anc[f]` and so ordered
against all of `U`'s events. Or the pair lies outside `U`, where its relation is
the same as in the whole run, and the earlier cut is exact.

**For the shared-frame check (P4).** The check flags exactly the editing patterns
where the canonical order on a proven shared frame differs from Manim's, which
takes clean-ups first. The canonical order on that frame agrees with Manim's for
every editing pair until the earliest flagged begin or set-up `a`. Events on other
frames are ordered against that frame by their windows. A flagged frame can lie
earlier than the first unordered pair, so the two scans are taken together. The
reader's shape: `Sequential[T, Parallel(FadeIn(p), FadeIn(q))]` with `T` a timed
`Parallel(Sequential(A 1 s, B = FadeIn(h) 1 s), C = FadeOut(h) 1 s)` and `h` on
before `T`. `A.end`, `B.begin` and `C.end` fall on one proven frame, so
(`B.begin`, `C.end`) is flagged; the `p`/`q` pair would have returned first and
put the cut after `T`, giving `h` a wrong closed span.

**Stops raised while applying** (`ManimRaises`, `Unmodelled`; 449 in the suite)
already stop at their event. A run reaches `_apply` only after the order check,
and the check orders every editing pair below the cut, so the prefix before such a
raise is already sound. What is new is that unported and order-stopped scenes now
reach `_apply` for their prefixes, so a raise there can precede the placed cause's
cut; P5 keeps that cause's text, and P6 covers any other exception. One caveat predates this head. A raise
that the canonical order meets inside a group of concurrent non-editing events
treats those events as applied. This head neither changes nor depends on that.

## What it does not claim

- Nothing about any event at or after the cut, including the cut itself, `u`'s own
  begin, and the order-stop pair's second event.
- Nothing about a span's end after the cut. A span open at the cut ends `STOPPED`,
  as `on_lists` already documents.
- `finish`, the set-ups Manim's loop never takes, stays empty on a stopped run, as
  today. Claiming it for plays whose end is before the cut is a later option, not
  part of this head.
- No order of events the model does not prove, beyond what P1 says of non-editing
  events.

## Evidence the head will bring

- **Tests**, each asserting the cut, `reached`, and spans before and after it:
  - an unported item in the middle of a `Sequential`, where the cut is its play's
    begin;
  - an unported item in one branch of an untimed `Par`, where the cut moves back to
    the first event not proven before it;
  - an unported item under a timed `Par`, where the cut is before that `Par`;
  - an order-stop cut at the pair's first event, with the event at the cut
    unreached;
  - a shared-frame cut earlier than the first unordered pair, on the reader's
    shape (P4's argument);
  - an order cut that leaves a `Wait` beside the pair unapplied, with
    `model_reached(w, "end")` False;
  - a raise in the prefix of an order-stopped scene (an empty `AnimationGroup`
    before an unordered pair): the place moves to it, the text stays the order
    stop's;
  - a misplaced `Remove` cut;
  - two unported items, where the earlier cut wins and the first item's text is
    kept;
  - the fallbacks: an unfollowed owner, the frame limit, a stand-in build that
    raises, and an item no play holds;
  - `model_reached` at each cut;
  - `on_lists` spans closing `STOPPED` at the cut.
- **The census, retaken.** Stopped and decided counts and texts are unchanged (P7).
  Two new measures are added for each stopped compile: how far it gets (events
  applied out of total events), and a spans comparison against today's
  `[root begin, STOPPED]`. Both are reported for the suite and, separately, for
  the native population `listcensus/natives.py` generates. That population is
  generated unordered, so it shows where the stop lands and is not a rate.
- **A trial merge with V5's d87d13dc**, with V5's suite run on it. Every wire and
  refusal that moves is listed, with why. Expected movers are the windows that
  `updaters._Lists._window` cuts at real edges, `_refuse_stopped` refusals that
  stop firing, and new `_refuse_return` refusals where a handle comes on and off
  twice before the cut. V5's strict-xfail `Remove` test flips.
