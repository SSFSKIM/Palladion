# Four release-side toys for the per-class narrowing of BAKE_ANIMATION_INPUT

V10 for V5 and C3, 2026-12-15. These are V5's four toys under the pinned Manim CE 0.20.1, plus a second Wiggle run with
the writer on the later member, which V5 asked for after reading the code. They ran once on palladion-cpu from
11:50:53Z to 11:50:55Z, at a one-minute load of 0.65 and nice 10, with drawing off (dry run) at 10 fps.
`toys4.py` documents every scene and row. `run.sh` started it, and `toys4.start` and `toys4.done` (exit 0) are the
run's markers.

In every scene a scene updater (the writer) writes something the play reads, and each write varies with the
writer's call number n, so a captured copy shows which write it holds. A row's `frame` is k, the number of renders
made so far. The writer of frame k runs after that frame's interpolate, so frame k draws write n = k + 1.

## What each pins

- **Succession capture frame (T1_Succession).** The second member, `sq.animate.shift(RIGHT*3)`, begins inside frame
  10's interpolate. Its starting copy is the live square at that moment, x = -2.10: that is write n = 10, made while
  frame 9 was being made. The copy stays the same (x and points hash) through frames 10–19. Its target copy is x = 3.0
  throughout. That target was built when `.animate` was called, before the play, so no write ever reaches it.
- **Transform target copy under writes (T2_Transform, T2_Replacement).** `target_copy` is b as it was at begin
  (x = 2.0, before any write), and it is the same in every frame, while live b moves from 2.01 to 2.10. After a
  Transform, a ends at the target copy (2.0). After a ReplacementTransform, the scene holds live b with every write
  in it (x = 2.10, its own points hash), not the copy that a was interpolating towards. The play's frames draw a,
  ending at 1.95 on frame 9, and the next frame draws the written b.
- **Wiggle's live centre (T3_WiggleGroup, T3_WiggleGroupS2, T3_WiggleOne).**
  - Order of operations: Wiggle steps the members with points in order, s1 then s2. Each step first puts the member
    back to its starting points, then reads the scale and rotate centres from the live group.
  - The member stepped first: in all 20 frames, s1's steps read s2 exactly as it was drawn in frame k − 1. In the
    s2-writer run that includes the writer's shift of s2, so s1's centres rise with the writes (centre y from 0.25 to
    0.75).
  - A write to the member being stepped never reaches a centre, because that member is put back first. In the
    s1-writer run, s1 in every centre read is within 0.093 of its start, while the drawn s1 reaches y = 1.0. In the
    s2-writer run, s2's own centres stay within 0.094 of the start.
  - A single shape: every centre is the start centre (-1.5, 0).
  - The drawn frame shows the current write, but it does not build up from frame to frame, because the next frame
    puts the member back first.
  - The finish's interpolate(1) does read the last write, but at alpha 1 the scale factor is 1 and the angle is 0, so
    nothing moves.
- **Wiggle depends on its own history.** This holds even with no writer. On a group, s1's steps at frame k read s2 as
  Wiggle itself left it at frame k − 1, so a frame depends on the frame before, not only on alpha. In the s1-writer
  run, s1's scale centre x moves between 0.183 and 0.305, against 0.183 at the start.
- **The `.animate` finish replay (T4_AnimateZ, T4_AnimateAttr).**
  - During the span, z_index is the writer's 5 in every frame, never the method's 2. The tag is the writer's `W<n>`
    in every frame.
  - `_MethodAnimation.finish` replays the methods on the live square: z_index becomes 2 (tag becomes `M`) and the
    shift moves it to x = 5.97.
  - interpolate(1) then writes the target copy's points: x = 3.0, the same points hash as T1's target.
  - After the play: z_index 2, tag `M`, x 3.0. The replay overwrites the last write to an attribute that the
    interpolate does not carry, and the interpolate overwrites the replay's effect on the points.
