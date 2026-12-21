# Can a quick preview become a better exposure without starting over?

The [flight crops](HOLDOUT.md#inspection-at-output-resolution)
show why the question matters. Moving eight samples to their centres
aligns the image better but leaves visible bands. Sixteen smooths
them substantially, at the cost of a second, disjoint set of times
if the user already has the eight-sample preview. This test is for
a **progressive preview**, not a replacement for a one-pass export.

## Frozen before the refinement run

Use the [same five pairs](HOLDOUT.md) and fixed SDK. Colour samples
are midpoints; picks stay at the actual opening. For a shutter of
length L, the centre of bin j out of 8 is also the centre of bin
3j+1 out of 24. This even survives floor-to-integer Flicks:
(2(3j+1)+1)/48 = (2j+1)/16. The remaining 16 instants are **not**
16mid. Preserve all 24 logical weights and order, including runs
crossing a borrowed sample. Never average finished display codes.

For each frame separately, mark exactly those 4×4 blocks where any
pixel's eight packed half words vary across the eight pilot poses.
Include point-only changes. No dilation, content-specific thresholds,
previous or next frame, future poses or reference hints. Request
only the marked positions at the 16 missing times. Keep complete
64×4 footprints when rejecting contributors; stock classification
and winding must survive. The candidate pays for obtaining the
pilot, retaining its samples, finding changes, constructing the
additional strips, replaying and folding, and updating delivery.

## What would change the decision

1. **Exactness within the policy.** Seal both pictures and openings
   before dense audit. The pilot must match 8mid. The update must
   match independent chronological 24mid on marked sites and 8mid
   elsewhere at every continuous code bit and rounded byte. Opening
   labels must match the true one-step control. Refuse a resource
   whose representation would silently depend on the time partition.
   Verify a recipient can reconstruct the update without resending
   the opening or reading a future frame.
2. **Quality of the policy.** Compare the pilot, update and full
   24mid against 64mid, not against each other alone. Report misses,
   signed jumps, narrow extrema and boundary/switch behaviour, not
   just a global RMS. Compare also the existing 16mid results; the
   64mid reference is finite and not nested in this schedule. An
   unobserved transient can be absent from every pilot sample.
3. **Work.** The alternative for someone who already has 8mid is
   another sixteen fresh display poses, or twenty-four from scratch.
   Neither comparison assumes the pilot itself was free. Report
   selector, storage, additional preparation and replay and actual
   transfer, distinguishing logical operations from wall time. A
   full display update can be cheaper than a sparse message; retain
   the losing cases.

This is a test-only Screen policy on a fixed background, using the
private Linux CPU guard. No production cache, mixed 3D estimate,
new preset or native performance assertion.
