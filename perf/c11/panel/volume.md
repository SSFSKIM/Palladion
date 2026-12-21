# Camera motion can hide geometry changes in a frame-key count

The [whole release shot](../library/volume/README.md) now runs separately.
Over the same 911 positions its one-step frame count by runs differs by
only three, while its overlay changes 362 times instead of zero.

A CPU mechanism control from the development shot
[`linalg-u4c01-determinants / S15_Volume`](manifest.json), not a timed
renderer, a holdout or a complete port. [volume.py](volume.py) builds
Palladion packages. It needs no reference archive or daemon.

```sh
tools/env cmake --preset release
tools/env cmake --build --preset release --target pld-ir
tools/env python3 -B perf/c11/panel/volume.py
```

Pass `--out NEW_DIRECTORY` to keep the wires and packages locally. Run
from the repository root. Build the tool and use the SDK at the same pin.

## What was kept

The source is a lesson on why transposing a matrix
preserves volume. Between the entrance and exit of its solid, the camera
orbits, the solid becomes a unit cube, then stretches and shears back into
the original basis. It changes from the rows to the columns as basis vectors
before a final camera hold. A narration wait can still have moving geometry
on screen.

- Source `scenes.py:1536–1640`: nine tracked values, the author's endpoints,
  six translucent quadrilaterals, scale, offset, 0.18 opacity and nominal
  0.05 rad/s camera rotation at a 68° polar angle. Each face is a 2×2
  parametric grid. Same rig for held, orbit only, deformation only and both.
- Positions **[162, 1073)** out of 1,103 at 30 Hz. The movie's random-access
  frames at 0, 48, 84, 126, the `CUTS` in the script, and 1100 match the
  source's plays and waits. The render log's progress totals confirm 15
  of 16 spans (the stationary wait 918–1073 has no progress bar).
  The transforms end at 430, 474, 510, 558 and 888. The last 155 positions
  retain the final camera. The 60 Hz version doubles positions, not speed.
- This isolates the solid: no axes, text, outlines, height line, base
  highlight, fades, audio or final compositing. The camera is orthographic,
  turns continuously until its stop rather than simulating the reference
  renderer's updater ticks, and shading uses environment light. No image
  match claimed. This is deliberately a tiny draw set, not coverage of an
  opaque many-instance asset or a substitute for W-3D.

## Counts

Observed on the SDK and CPU evaluator at `9cab1df93`. For every package
the timing solve matched the prescribed boundaries, the built and verified
hashes agreed, and evaluating positions in reverse reproduced the same
snapshot hashes in timeline order with self-check enabled. With one shutter
step, each 30 Hz key matched the corresponding even position at 60 Hz.

| Motion | 30 Hz × 1 | 30 Hz × 8 | 60 Hz × 1 |
|---|---:|---:|---:|
| Held | 1 / 1 | 1 / 1 | 1 / 1 |
| Deformation only | 258 / 259 | 261 / 262 | 516 / 517 |
| Orbit only | 757 / 757 | 757 / 757 | 1,513 / 1,513 |
| Both | 757 / 757 | 757 / 757 | 1,513 / 1,513 |

Cells are **distinct frame keys / contiguous runs**. The one extra run
for deformation is a revisit, not another unique key. The two orbiting
cases have identical counts yet different keys at 449 of 911 positions
(451 with eight steps; 900 of 1,822 at 60 Hz). In the eight-step combined
case the CPU snapshot at local position 0 had eight camera states but one
geometry parameter slice per face. At position 240 it had eight of each.
At 756 both collapsed to one. The Tier-1 section also moves with the
camera because transforms are view-relative. Keep the isolated controls
and inspect actual per-stage preparation and reuse, not just whole-frame
hashes. None of these counts measure pixel changes, GPU speed or delivery.
