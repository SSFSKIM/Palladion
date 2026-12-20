# Does centering still help over an entire authored shot window?

**Frozen before the full-frame measurements.** The moving glint was
deliberately aimed at an earlier residual. The same pair cannot decide
a general shutter policy, and a cropped ray plan cannot price a full
opening. Test five other two-frame windows at native 1920×1080, in
the original, unedited SDK scenes. This is a Screen-only generalization
check; no artificial chair, 3D surface, or fixed glint crossing.

| Input under perf/c11/library | Frames, inclusive | Reason |
|---|---|---|
| illustration | 116–117 | the earlier parallax flight, outside the lift edit |
| linearity | 522–523 | inside the camera zoom, thin counter-scaled strokes |
| standing_wave | 158–159 | a continuously driven pulse, including the low-contrast ghosts |
| standing_wave | 640–641 | the updater table indexed by rounded frame time, not a smooth sweep |
| illustration | 11–12 | held opening control |

The unit of replication is a window, **not** a pixel; these are five
windows from three scenes, not a representative distribution. Do not
replace a static or adverse case with something easier to score. The
only script files in question, relative to `perf/c11/library`, SHA-256:

```
629979eacb15f94907436908cf945f162c5805d4727d661991133f04396b7dff  illustration/scene.py
9f20ed2b2a493c13228e671931429ce49db21e827e320af9e15add3acfe192ad  linearity/scene.py
d8c107b168f06b0229fb8238c6b6623f71a0746b5daf7978199a5bac09a17701  standing_wave/scene.py
```

## Comparison

Eight original left edges, eight and sixteen synchronized midpoints,
and a common 64-midpoint comparator. Respect each frame's actual
duration. Midpoints are the odd times returned for twice the display
count, not interpolated pictures. Preserve the authored background,
stock precision, run ordering and actual exposure start. Use an
independent opening solve for MID; compare every opening label against
the left-edge image and count errors from substituting the first
midpoint. No label or comparator may select the colour samples.

Compare continuous endpoint and signed jump RGB, changes of spatial
contrast, and rounded differences at all pixels, including those
unchanged in the control. Also examine loss of narrow local extrema,
not just a mean divided by millions of untouched pixels. Distinguish
an input which holds for a frame from a frame whose motion the
candidate missed. The 64-midpoint comparison is a finite sensitivity
test; a tie against it does not establish continuous integration.
Weighted aggregation across shots is not an acceptance test.

The monolithic reference exceeded the 1 GiB guest ceiling in the
[earlier study](PHASE.md#cost-of-a-dense-control). Keep that ceiling
and all self-checks. Realize the same requested instants in bounded
groups where the snapshot representation permits it, and report any
window that cannot be admitted. No wall-time or native performance
claim follows from this controller.
