# D — hollow outlines before raster

Follow-on to [C](results.md), frozen 9d20fa4a6. This doesn't change C's recorded
results or any production files. Counterexample to treating a moving box as
unavoidable repaint: an open-ended path spelling the two nested rectangles
of a thin frame, implicit closing segment, crossing the left clip. At 1080p
its box exceeds strip height capacity even before combining old and new.
The control failed on C (no admission). D checks both fill rules against
fresh resolved pixels on a .25 × 3.9999 move, below 1,024 override cells,
and still refuses a nearly full solid interior.

Proof for this particular renderer:

* Input is a valid, expanded, immutable draw, standard first sample and
  Hybrid64. Curves and transformed values outside ±16,384 keep the box.
  Walk only lines, preserving Move, explicit and implicit Close and a
  continuation from the start after Close, just like curve::flatten.
* Mark each segment's whole guarded x interval for every 4-row bucket
  it could enter, **including horizontal edges with no winding**, overlaps
  and degenerate contours. A wide cell outside those intervals has no
  piece inside; it cannot change another draw's complexity. No need to
  evaluate any coverage there. Within a marked cell re-run ordinary Hybrid,
  including every static overlap, with all lateral edges left in place.
* In each untouched interval the only possible command for this draw is
  a gap FILL. In strips.cpp sweep, the Hybrid gap decision uses bit 0 of
  Wm[0]. Place each segment's signed half-open crossing of y = 4r+1/128
  at the **end** of its guarded x span. For an untouched wide tile this
  includes exactly the segments that could contribute to the left, even
  those wholly offscreen; relocating a crossing inside the marked span
  changes no gap outside. The sample is exactly representable at these
  extents. Nonzero/even-odd prefix winding gives the gap test. This is
  analytic support from path coordinates, not a pixel read or a reuse
  guess from mask occupancy. No such shortcut is asserted for another
  sample pattern, the analytic preview or the area reference.
* Try refinement only for boxes at least floor(grid/64) cells; smaller
  boxes already bound the work. Budget 32 × grid units total per comparison,
  counting verbs admitted for inspection, box cells for prefix work and
  nondegenerate segment-row visits. Exhaustion takes dense. Additional
  scratch payload up to one int per cell and one 64-bit word per strip
  row (vector capacity growth and allocator overhead extra). C's geometry
  comparison and marking/intersection limits still apply. In D a patch
  selecting every draw can still reduce writes if at most a quarter of
  cells need replacement. This second change does **not** save preparation;
  report these cases separately. Unchanged full-motion refusal.

## Results

[Counts](outline.tsv) at 9d20fa4a6, complete 1080 standing_wave, physics,
vertex_form, linearity; complete 2160 vertex_form and recap. Same keys,
dense control, serial budget and checks as [C](results.md); reduce with
`table.py R D D4`. All fresh commands, masks, paints and geometry checks
passed. Additional pixel checks in cold windows: 1080 standing_wave
727..790 (57 full-prep locals, six debt rebases, one cold), and 2160
vertex_form 60..75 (15 locals, one cold). No throughput measurements.

* 4K vertex_form is the decisive gain. **206 extent refusals to zero**,
  7,309,869 → 1,046,892 writes of 15,778,800 hold-aware dense;
  1,545,310 → 859,459 segments; 260,862,580 → 88,613,232 wire bytes;
  5,016,612 outline units, 501,378 row probes. No full-prep admissions.
  At 1080p on the same timeline, 546,552 → 312,424 writes. 4K recap
  stays identical (no outline visits at all).
* standing_wave: 9,936,861 → 2,019,034 writes vs 11,461,500 dense,
  **but** 1,042 full-prep admissions and 65,874,876 extra proof units;
  segments rise 13,054,736 → 13,086,335. A poor reason to buy a costly
  CPU proof without also removing the throwaway preparation. On linearity
  2,723,606 → 2,503,963 writes but occupied cells rise 377,593 → 380,610.
* physics: 1,094 extent refusals persist after 153,083,356 outline units.
  Only one additional full-prep hit. Twenty or so overlapping crests cover
  much of the wide grid. Do not chase this with ever more detailed support
  under the same strip height. Consider early refusal or backing off after
  consecutive extent failures; measure the missed opportunities too.
* D is a **diagnostic**. It is not automatically preferable to C, and it was
  not run across the other timelines or on device.
