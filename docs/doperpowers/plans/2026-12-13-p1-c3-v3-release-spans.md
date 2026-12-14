# The release's suspension spans, the first output of the play's run (C3 V3)

*Bound 2026-12-13 by C3 on V3's proposal. Child of the C3 composite (`2026-12-05-p1-c3-authoring-math-charts.md`,
"What the timeline froze, as built"). Its mechanism is `AD18`'s run (`2026-12-12-p1-c3-play-lifecycle.md`, §2, §3.1,
B1–B3, B7), whose event half this head builds; it reads the solve-orders page (`2026-12-12-p1-c3-v3-solve-orders.md`)
for B1, B3, B4 and B9. Its facts are the suspension runs ledger's R1–R6
(`docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-suspension-runs/`). One architectural read (2026-12-13) of a
descriptive draft found seven places where a description of the release's loop was wrong; this page answers them by
executing the loop, as `AD18` §2 decided.*

**Status (2026-12-13):** built on `c3/v3-release-spans` at 8f5b9cf0b, pushed and not landed. It lands with its first
caller, or after the vendoring spike says what survives of the hand port (main, 2026-12-13).

## Purpose

`V5`'s emitter writes a stateful updater's values as the pinned release computes them, so where an animation holds the
updater's object it must step only on the frames the release calls the updater. Five versions of a check in `V5`'s
lane failed open, each on a shape whose suspension a check derived from the tree's times got wrong; a sixth read and
the release grid then found the floor's own bounds failing open. So head 1's clause 5 refuses a stateful updater
wherever anything suspends its family in the scene, groups and wrappers counted whatever their flag, with no exemption
(C3's ruling, 2026-12-13). By `V10`'s held3 run, clause 5 fails in 359 of the 557 core scenes, counted from a run,
superseding an earlier pass's lower bound of 313 plays in 223 scenes. This page binds a read that gives the
release's spans, from which the emitter splits. The read is the first output of `AD18`'s run: its event half (flag and
copy outputs), pulled forward; stage 1 adds the list half to the same run.

## Binding

Each item is `[binding]`: the read replaces checks that failed open, so its contract is what the next reader checks.

1. **Two reads, one run.**
   - `Compiler.release_spans(node, prop=None) -> list[(start_frame, end_frame, opener, closer)] | Unknown`: the frames on
     which the pinned release's suspension flag holds `node` at the scene's update pass, as half-open
     `[begin frame, resume frame)` intervals in solved frames, in time order, each with the item whose begin opens it and
     the item whose finish closes it.
   - `Compiler.release_parity(node, prop=None)`: for each span `suspension_spans` gives, whether the release suspends
     `node` over exactly that span, differs, or cannot be told, with the closer and the release's end; from the same run,
     for refusal messages and cost.
   - `V5`'s emitter splits a stateful updater's step clip around the effective calls: the flag intersected with presence
     and with the copies' own call windows (item 3).
2. **The run decides; nothing else does.** Both reads are outputs of the port of the release's methods `AD18` §3.1
   names (`Animation.begin` and `finish`, `suspend_updating` and `resume_updating` with their recursion,
   `AnimationGroup`'s and `Succession`'s `begin`, `interpolate`, `finish`, `update_mobjects` and `next_animation`, and the
   play's begin and finish passes), executed on concrete frames (`AD18` B2): group construction, eager begins, the
   group masks, the `Succession` hand-off loop with the rate function read at frame times, and copies made and called
   are all the port's control flow, not rules written beside it. Every event's frame is `Compiler.solved_frame`'s (`AD18`
   B3). No other code decides the flag; `suspension_spans`, `suspenders` and the freeze stay as they are until `AD18`'s
   stage 3 deletes them (its §6), and this head adds none to that list.
3. **The observable is the flag, stated apart from what else stops a call.** A span is the original object's flag at the
   update pass. Not being on the scene list (presence), an animation's copies being called in its place (the live case),
   and the zero-step rounds the release runs at a resume or a play boundary are not suspension. Presence is read from
   `AD17`'s model lists (the model's arm until stage C is merged, its default after); copy calls are outputs of the port.
4. **What "the release's spans" means where no Manim script can write the timeline** (a pin, an elastic hold, a
   narration): no golden exercises it, so this head answers `Unknown` there (item 5). What the run means there is a
   definition, not a measured fact, admitted by a later head on its own terms (Open, item 1); the measured part is
   everything a Manim script can write, which the grid covers.
5. **Fail-closed: where the answer is `Unknown`, and whose stop each is.** The read never returns spans that differ from
   the release's. It is a pinned skeleton that answers the grid's forms: concrete only for a scene whose every play is
   a composition `V10`'s goldens exercise with rows equal to the release's on both spans and calls (each item matched
   by its class itself, structure classes included, as authored), and only for an object standing where the goldens'
   tracked object stood; `Unknown`, with its reason, for every object on the scene otherwise. `V5` refuses `Unknown`:
   - a play no golden exercises with equal rows (`AD18` B7): a class, wrapper, pin, elastic length, membership edit or
     composition outside the forms;
   - an instant the windows route does not prove (`AD18` B3; the solve-orders page's windows route);
   - `frame_clock="manim"`, until the frame-clock plan's part 2 (the same run on the frame grid then serves it);
   - a play whose solved frame count differs from the release's for the same run time (the composite's named difference
     in play frame counts: the port runs the release's per-frame arithmetic over the play's frames, which is the
     release's only where the counts agree);
   - for the effective calls only, presence where `AD17`'s model stops or places an edge inside the release's play
     (the flag is still answered), and a handle with no node of its own.
6. **The solve read.** Through step 3's entry (B9), held by the end check (B3); none under the option (B1); B4's leak
   test unchanged.
7. **Cost.** The run is computed once per compile, when a stateful updater's emitter first asks; a compile with no such
   updater pays nothing. Its compile time is reported under `AD18`'s stage condition (a growth over 20% or 100 ms goes
   to the coordinator, with where the time goes), on the suite, the five supported examples and the ten slowest owner
   scenes.

## Acceptance

Each shape below is a test against its release run: the read equals the run for every object the forms admit (item 5),
and is `Unknown` with its reason for every other.

- R1–R6, one test per fact, against the suspension runs' records (runs 1a–9b).
- The release's facts the run reproduces, each a test against a release run: an ordinary group (`AnimationGroup`,
  `LaggedStart`) suspends its group and begins every member at its own begin, recursively, and resumes the group after
  finishing them when its scope finishes it; a `Succession` suspends no group of its own, begins its first member at once
  and each next at the hand-off, and its finish begins and finishes every member its clock never reached; the group's
  family is the release's (an explicit `group=`, else its non-introducing members' mobjects, a nested group's own group
  included), each animation with its own `suspend_mobject_updating`; a `live` item's begin and finish set and clear the
  flag; on one frame, events go in the release's phases and causal order, an item's begin before its own finish even
  where its window holds no frame.
- The architectural read's runs (2026-12-13): a `live` `Indicate` beside a longer holder, both orders;
  `AnimationGroup(FadeIn(x), Wait(2))`; a lagged `.animate`; a nested group with and without an explicit `group=`; a lagged
  `Succession` whose first member begins before its window; the two whole-frame `Succession`s that resume at 11 and 10;
  a `squish` rate's early last finish; a zero-length member beside a holder; a sub-frame holder alone and beside a
  `Wait`.
- `V5`'s five breaking shapes (its head-1 runs ledger), each against its release run.
- `V10`'s release grid (2,864 composed cases in six goldens under `tests/parity/`, on `c3/v10-release-parity` at
  7d655236c and not yet on trunk, regenerated with the original's flag at the update
  pass and whether it is on the scene's list): on every scene, `release_spans` equals the release's flag spans, or is
  `Unknown` with its reason. On the solved route every `Unknown` is listed by scene with its reason and counted with the
  head; the frame-count `Unknown` (item 5) is counted apart, on the grid and, once `V10` can run it, on the bake set.
  `V5`'s test of the emitter then shows what the count costs in refusals.
- The one-frame hole on trunk: `Sequential(AnimationGroup(Wait(0.01), group=x), Wait(1).until(1.1))` at 10 fps solves
  the group to frames 0–1, `Compiler.brief` leaves it out, and trunk freezes nothing there (V3's probe at 61cf8346a;
  logged on #2, issuecomment-7667639835). The head runs this scene on the pinned release and keeps the run; its `.until`
  is a pin, so `release_spans` is `Unknown` there (item 4).

## The pairing as it stands

The compile's own freeze is unchanged: on the default clock an object's followed expression is held while any holder
holds it (the composite's named difference). A stateful updater's split follows the release's spans. On an object whose
holders' spans differ by those two rules, the two kinds resume at different frames.

## Open, not this page's

1. **`Narration` and `Hold`.** Under the option the frame-clock plan's F2 refuses both. On the default clock the run is
   the engine's meaning (the lifecycle page's 3.6): a `Hold` or a narration clip is a span where no item holds any
   object, so every updater on the scene takes one step a frame through it, as through a `Wait`'s interior, and its
   ends follow the IR's convention for items with no counterpart (3.6's third bullet); as a member of a play it
   lengthens that play, whose group spans follow from the group rules already admitted. That is a definition, tested
   as one and not against a release run, and a later head admits it on its own terms.
2. An object carrying both a stateful and a stateless updater then resumes them at different instants, which is neither
   the release's picture nor one engine meaning. Whether stateless followers take the release's spans too, retiring
   the named difference, is a question of what the default clock means; it goes to main and the owner after this head
   lands, and nothing is built either way before then.
