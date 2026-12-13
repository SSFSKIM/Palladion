# The release's suspension flag, per frame, in the shapes `release_spans` is held to (C3 V3, 2026-12-13)

Pinned Manim CE 0.20.1 at 10 fps, `release_spans_runs.py` → `python/palladion/timeline/tests/release_spans_runs.json`
(the record the tests read, kept beside them so no test reads this directory). Per shape and tracked object: the
flag (`updating_suspended`) at the update pass of every drawn frame, read when the frame is rendered; the frames on
which its updater is called by that update pass (`Scene.update_mobjects` from `update_to_time`, with dt or at dt 0)
and on copies (resume rounds, the after-loop update and wait entries are not recorded); every top-level
`suspend_updating` / `resume_updating` an animation makes, with its frame and which tracked flags it changed; and the
spans `[start, end)` with the tags of the animation that opened and closed each. The SDK side of each shape is
`SHAPES` in `test_release_spans.py`, by the same name. A holder is `AnimationGroup(Wait(t), group=obj)`.

Run: `env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 <pinned venv>/bin/python -P -s
release_spans_runs.py > release_spans_runs.json`.

The shapes: the suspension runs' 1a–9b in forms the SDK writes (`2026-12-12-p1-c3-v3-suspension-runs/`; the lagged
structural groups of 2, 4 and 4b are ordinary lagged groups here, since the SDK has no structural lagged group), the
architectural read's runs of 2026-12-13, V5's head-1 shapes (`2026-12-12-p1-c3-v5-head1-runs/holder_ends.py`), and
trunk's one-frame hole.

What the runs show beyond R1–R6:

- **One frame, a resume and a suspend.** Where a hand-off finishes one holder and another begins on the same frame
  (8a), the flag is set at the update pass: the span runs through, and the call the release makes there is the
  resume's zero-step round, not an update.
- **Who opens.** A group with no `group=` suspends the group of its non-introducing members' mobjects before any
  member begins, a nested group's own group included, so it opens the span (2l, `lagged-animate`, `nested-*`); the
  first member to finish closes it, though the group still holds the object, since one flag serves every holder
  (2l, 4b, `nested-implicit`).
- **A Succession's `group=` reaches the group holding it.** `AnimationGroup(Succession(Wait(1), group=d))` suspends d
  for its whole play, by the outer group, whose group holds the Succession's `group=` though the Succession suspends
  nothing itself (`nested-succession-group`, V3's case).
- **A Succession under a lagged group begins early.** `LaggedStart(Wait(1), Succession(H(1), Wait(.5)), lag_ratio=1)`
  begins the holder at the group's begin, a second before the Succession's window, and the holder resumes x at 2 s
  inside the group's hold (`succession-early-begin`).
- **Frame-time hand-offs.** `Succession(H(1), Wait(.9))` resumes at frame 11 and `Succession(H(1), Wait(1),
  run_time=1.9)` at 10; a `squish` rate over two holders finishes the last at half the play (`squish-early-finish`).
- **No frame, no span.** A zero-length member in a `Succession` begins and finishes before frame 0's update pass
  (`zero-member-succession`); beside a holder in a plain play it holds its object to the play's end
  (`zero-member-beside`).
- **The release draws a frame the solve does not.** A play of 0.05 s or 0.01 s is one frame in the release and none
  in the solve (`subframe-alone`, V5's `brief-ii`): the read's frame-count `Unknown`. A 0.01 s holder under a later
  `.until` (trunk's hole) is solved to one frame, and the read gives the release's `[0, 1)`.
- **A pin's form decides it.** V5's `pinned-dropped` in V5's own release form (a lagged group) holds x to the play's
  end; in the read's form of a pin (a `Wait`-led branch, as 9a and 9b) the Indicate resumes x at 1.5 s. No Manim
  script writes a pin, so the page's item 4 makes the second the definition; both runs are kept.

## Read a17c742f's scenes (2026-12-13)

Each scene of the read is in the record under `read-*`, run as the reader built it. What the release does there:

- `read-2a`, `FadeOut(x, suspend_mobject_updating=False)` beside `Wait(2)`: the release calls x on 0–19, never
  suspended.
- `read-2b`, `Parallel(Sequential(FadeOut(x), Wait(1)), Wait(3))`: x is held 0–10 and called 10–29.
- `read-3`, `Rotate(y, 1)` between waits: frame 10, the rotation's play's first frame, is a dt-0 frame for x.
- `read-4`, `ReplacementTransform`, `TransformMatchingShapes`, `FadeTransform(x, y)`: the release calls y's copies
  during the play.
- `read-5`, `ChangeSpeed(FadeIn(x), ...)` in a group: the release suspends x over the group and calls no copies.
- `read-6`, a zero-length group with a rate of its own (with `rate_func=lambda t: t`; Manim's `linear` clamps, and
  then the members run): no copies called.
- The `lagged-animate` shape: the release calls x's copies on 1–11 (the `.animate` target made at construction, live,
  beside the frozen starting copy).
- `animate-target-hand-suspended`, C3's counter-scene to the `.animate` fence: x suspended by hand, then
  `Succession(Rotate(x), x.animate.shift(RIGHT))`. The target is copied frozen at construction; Rotate's finish
  resumes x, so the starting copy is live, and the release calls copies on 11–19 (the flag is the hand's from frame
  0, with no animation opening it). The run models the starting copy alone, which is why an `.animate`'s copies are
  answered only in a form the grid holds equal. The SDK has no hand suspension; its nearest form,
  `animate-after-holder`, is no such form.

## Read afeee00fb1e391826's scenes (2026-12-13)

Under `read-c*`, as the reader built them (C4's class has no release form; the reader's run holds y over 0–10):

- `read-c5-*`, `Rotate(g)` and `Indicate(g)` on `g = VGroup(Dot(), Dot(LEFT))`, listed: g and both members are held
  0–10, their copies called 0–9, the objects 11–19 with dt 0 at 10; g's own updaters are called as its members' are.
- `read-c6-nested-parallel`: `FadeOut(x)`, then a play of `Parallel(Indicate(x), Wait(1))` beside `Wait(1)`. x is held
  0–20 (opened by the FadeOut, closed by the Indicate) and never called on itself: the structural group adds its own
  empty group to the scene, not x.
- `read-c7-pinned-root`, `FadeIn(x).at(1)` with y alone listed: x is held 10–20 and its copies called 10–19.
- `read-c8-*`, `Indicate(y).at(1)` and `.at(2)` after a wait: x is called every frame, dt 0 at each play's and wait's
  first frame (0, 10, 20; and 30).

## The forms (C3's consequence rule on read afeee00fb1e391826)

The read answers concretely only for a scene whose every play is a form `python/palladion/timeline/release_forms.py`
holds, derived from V10's grid by `test_release_spans_grid.py::derive`, and only for objects standing where an equal
case had x; every other scene is `Unknown` for every object. Of the shapes above, the forms admit `r1a` (c1), `r1b`,
`live-second`, `fadein-group`, `succession-wait-.9`, `succession-rt-1.9`, `v5-brief` (x), `v5-live` (x),
`v5-beside-succession` and `read-c5-indicate-vgroup` (its member at x's place); the tests hold each of those to its
run and every other answer to `Unknown` with its reason.

## V10's grid under the forms (`grid.out`)

`test_release_spans_grid.py` over `tests/parity/release_parity.py` and its goldens at 7d655236c (2,864 scenes), on
palladion-cpu with trunk's `pld-ir`. The adapter's rule: each case is compiled first with no probe, and only the
default clock's refusal of `Wait(frozen_frame=...)`, on a case that writes it, counts as a refusal; every other case
is compiled again with the read asked, and any exception there fails it. `grid.out` holds the counts per column and
route, and every `Unknown` and refusal by reason.
