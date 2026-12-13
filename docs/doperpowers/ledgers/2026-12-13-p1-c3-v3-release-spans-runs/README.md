# The release's suspension flag, per frame, in the shapes `release_spans` is held to (C3 V3, 2026-12-13)

Pinned Manim CE 0.20.1 at 10 fps, `release_spans_runs.py` → `python/palladion/timeline/tests/release_spans_runs.json`
(the record the tests read, kept beside them so no test reads this directory). Per shape and tracked object: the
flag (`updating_suspended`) at the update pass of every drawn frame, read when the frame is rendered; every top-level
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
