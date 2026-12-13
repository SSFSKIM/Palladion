# When Manim suspends and resumes an object's updaters (C3 V3, 2026-12-12)

Pinned Manim CE 0.20.1 at 10 fps, `shapes.py` → `shapes.out`; `summarize.py shapes.out` → `shapes.summary`
(per run, the stretches of identical rows). Each tracked object carries a `dt` updater and a tracker follower
without `dt`; the two agree on every frame of every run. A holder is `AnimationGroup(Wait(n), group=obj)`.
Waits after a play are rendered (`frozen_frame=False`).

These are the release's facts that the frame-clock plan's part 2 (F4 under `frame_clock="manim"`) builds on,
and the evidence for the default clock's named difference ("held while any holder holds", the composite's
"What the timeline froze").

- **R1, families.** A begin suspends every member of the holder's family; a finish resumes every member
  (`resume_updating` is recursive). A holder of a child leaves the parent's own updater running (1a, 1b).
  A parent's finish resumes a child that another holder still plays (6b); a child's finish resumes the child
  while the parent stays suspended (6a). One flag per object: the first finish clears it.
- **R2, frame state.** A frame is suspended when the last begin or finish at or before it is a begin, so a
  span is [begin frame, resume frame).
- **R3, a play's members.** Every member of one play finishes at the play's end, so a shorter member never
  resumes its object early (5, 5b).
- **R4, `AnimationGroup`, lagged or not.** It begins every member at its own begin and finishes them all at
  its finish: in 4b the object is suspended from 0 s although the holder starts at 0.5 s; 4 resumes at the
  play's end. Inside a `Succession`, the group's finish is the hand-off (7).
- **R5, `Succession`.** It begins a member at the previous member's finish (3b: live until 0.5 s) and
  finishes each member at that member's end, the last included: the last finishes at the `Succession`'s end
  even while the play runs on (3, 3b). A later member suspends the object again (2).
- **R6, one frame in two branches.** Events run in the play's listed order, a branch finishing before it
  begins. Finish then begin gives one zero-step resume round, then suspension again (8a); begin then finish
  leaves the object live while the second holder plays (8b).

The two pinned cases of `V5`'s head 1 read: [pinned] suspended 1–2 s and 3–4 s (9a), [pinned-overlap]
1–3 s (9b).
