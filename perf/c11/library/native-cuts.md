# Does changing the clock change the benchmark?

**It depends on what we count.** In Standing Wave the change of clock
changed 1,223 one-step keys but only 311 CPU pictures. In the row swap the
broad motion count and ink overlap miss a real paint-order error. Keep both
identity and picture checks. Neither times a renderer.

Nine shots of the library, from eight chapters, are **native cuts**:
`area_scale`, `linearity`, `mvt`, `projectile`, `recap`, `row_swap`,
`standing_wave`, `tangent` and `tetrahedron`. A native cut anchors its
actions in frames. Each took the place of a script timed by Manim's frame
clock, called the *original* on this page. The two have the same movie,
edit and length, and both are silent. This page compares eight of them;
the ninth is [recap](recap/README.md).

**The originals are at `60c9de8e6`,** the last commit whose SDK has that
clock. There `library/<name>/scene.py` is the original, and the native cut
is in `library/<name>/native/`. Records and pages made up to then mean the
original by `<name>` and the native cut by `<name>_native`. The library
takes both names for the native cut. An input digest covers the paths of
the files, so those records have the digest of `native/scene.py`: the
bytes of the eight scripts here are the same. In their docstrings
`../scene.py` is the original.

## Same index, different version

Count positions, not distinct values. The original and the native cut were
built by the **same Linux release**. So were their edited films, and all
three columns of differences are the same for those. No comparison across
edits in this table.

| Shot and record | Frames at 30 Hz | Different key, one step | Different CPU overlay, one step | Different key, eight steps |
|---|---:|---:|---:|---:|
| [area_scale](area_scale/comparison.json) | 625 | 0 | 0 | 0 |
| [row_swap](row_swap/comparison.json) | 1,412 | 223 | 222 | 226 |
| [standing_wave](standing_wave/comparison.json) | 1,518 | 1,223 | 311 | 1,255 |
| [mvt](mvt/comparison.json) | 2,115 | 0 | 0 | 0 |
| [linearity](linearity/comparison.json) | 2,394 | 0 | 0 | 0 |
| [tangent](tangent/comparison.json) | 2,400 | 2,028 | 2,028 | 2,029 |
| [tetrahedron](tetrahedron/comparison.json) | 872 | 860 | 860 | 861 |
| [projectile](projectile/comparison.json) | 3,025 | 2,879 | 2,181 | 2,879 |

The overlay probe compared transparent 1080p RGBA float bytes
only where one-step keys differ, assuming equal keys yield equal
overlays. It did not compare backgrounds, picking IDs, a shutter
integration, GPU results or compressed video. For Standing Wave we
also rasterized **all 6,072** positions across the two versions and
their edits. The per-position digest join checked equal keys and
confirmed the direct byte counts.

**Area.** In the release, the grid moves over the matrix header.
The SDK keeps paint order by default. Without explicit placement
the build had the correct duration and all eight action spans but
changed 509 one-step pictures on [113,622). Moving the group to the
front at the start of the transform gives the original's keys.
[Movie comparison](area_scale/motion.json): all 107 broad
transitions retained, one extra, 93.32% pooled ink overlap.

**Row swap.** The opposite ordering matters. An introduction of an
already visible arrow didn't move it above a new translucent polygon.
[Explicit placement](row_swap/scene.py) keeps the white turn
arrow on top through the swap. At 1377 the movie's peak Y′ in columns
[1151,1158), rows [734,740) is 240. In that patch the CPU peak returns
from 204 to 235;
it was 235 in both at 1189, before the swap. This accounts for the
picture change from 1190 to the end. At 712 the key changed without
changing pixels. Yet [before](../panel/chain/controls.json) and
[after](row_swap/motion.json) both have **zero** broad transitions
and the *same* pooled ink intersection and union (163,431,657 /
165,184,189). A mask cannot see this tint.

**Standing wave.** The [score](standing_wave/scene.py)
moves a phase tracker between the observed cue boundaries, including
repeated poses and the hold at [1105,1184). Each displacement arrow
is one silhouette. During fades the arrows hold their pose even as
the waves continue. The original sampled a clock, and its arrowheads
came off their shafts, so this isn't an isolated clock change. The next
shot picks up at phase 1,153/30 s. [Against the movie](standing_wave/motion.json),
1,093 of 1,094 broad transitions agree with no extras; ink overlap
98.17%. The broad counts are the original's too. Those aggregates would not check the hold, shapes or handoff.

## What a moving readout can hide

**Mean value theorem.** Removing only the old clock [retained 268 of
1,766 distinct keys](../../../docs/doperpowers/ledgers/2026-12-20-p1-c3-native-cuts.md#timing-edits-and-clock-migration).
The [native score](mvt/scene.py) keeps **all 1,766 at their original
positions** by separating the duration of the action from the length
of its frame window. The first and second contact each read 60 mph;
the speedometer rises past 100 mph between them. We checked 16 readings
in the actual package, including 59.8 just before the first flash.
This preserves a workload, not a perfect translation. [Movie ink
overlap](mvt/motion.json) is only 75.01%, as in the
[original](../panel/chain/controls.json). Neither side
crosses the broad-motion threshold even once.

**Local linearity.** The [camera](linearity/scene.py) takes
83 + 8/19 frames to zoom into a crossing. The sample before the end
is at 91.81×, then 94.81×. We check both and the restore, not only
the 84-frame window. The 251-frame pause before division is intact.
[Against the movie](linearity/motion.json) the same 92 of 97
broad transitions agree, with no extras, and the same 98.91% pooled
ink overlaps. The five misses are during the zoom and restore.

**Secant to tangent.** The [native cut](tangent/scene.py)
preserves the 22.57 m/s reading at frame 891 and morphs 20.10 to
20.00, where the original steps at the end. The handoff to the static
digits is visible in neither the CPU luma nor the movie crops at 1026
and 1027; the first decimal digit is mid-morph at 1042 and settled at
1057. Differences from the original start much earlier, at
372 as the panel appears. Across 2,028 different overlays at most
1,976 of 2,073,600 pixels differ in any one frame. Neither version
has **any** broad transitions. [Of 741 smaller movie transitions](tangent/motion.json),
the native cut also registers motion on 638, the original on 612. This
is not proof that all the changes improve fidelity. The ordinary
emphasis edit changes 47 positions and introduces 24 distinct
new one-step keys in each version.

None of these results transfer elapsed times. Two scripts with
the same keys need not cost the same to build or evaluate.

## Two motion clocks in the same picture

**Tetrahedron.** The [native score](tetrahedron/scene.py)
keeps two computed charge trajectories. A separate track advances
the turn only during motion, preserving the repeated poses even
after the angle settles. The readout follows the title through
the pulse and centres the hundreds digit. The angle is 90° at 321,
90.8° at 322 and 109.5° at 588. This is a depth-sorted **2D**
projection, not another renderer 3D case. [Movie ink overlap](tetrahedron/motion.json)
is 99.76%, against the original's 95.77%. Broad counts are the same: six matched,
two extra at 850 and 851 in the fade.

**Projectile.** The [flight](projectile/scene.py) has
a cubic trail one pose behind the ball, a tracker for the slow
replay and a range arrow that opens from the centre. The ball
really does appear at landing as the arrows reset, then jump to
launch at 1304. It also stays about 69 pixels short of landing
on [2701,2720). The package test checks the ball itself at both
cuts. The closed form preserves the film's vertical integration
offset (−0.006 m at landing); it isn't an ideal ballistic path.
[Movie ink overlap](projectile/motion.json) is 98.84%, against the
original's 98.80%, and 95.80% against 93.55% in the worst nonempty
frame. No broad transitions in either. Of 2,879 different
keys, 698 have identical overlays at the same position.

The ordinary colour edits change 756 and 2,978 one-step
positions respectively in either script. That is a different
question from the counts in the table.

## Would a populated cache help?

Standing Wave, one step, no evictions. Count distinct items **absent**
from the full first film, wherever they appear in the second. These
are two different comparisons:

| Transition | New keys | New CPU overlays |
|---|---:|---:|
| Original → native cut | 1,140 | 233 |
| The original's edit → the native cut's | 1,140 | 233 |
| Original → its width edit | 1,160 | 1,022 |
| Native cut → its width edit | 1,159 | 1,022 |

A change of script makes the gap between key misses and novel content look
large. At **912 positions**, a previously unseen key produced exactly
the old picture. For the width edit within either script this happens
at just **one** position. Most of the remaining difference between
the two distinct counts for that edit comes from multiple different
keys producing the same *new* content. A picture digest computed after
rasterization cannot skip that rasterization. Do not infer a cache
speedup, or price a typical edit, from a change of script.

## Reproduce

The comparison needs both scripts and both clocks, so it runs at
`60c9de8e6` or before. The records are from the Linux release at
`de04ca0a8` (determinant comparisons), `7d5644189` (movie comparisons
and wave comparison), `1a1abeca0` (wave reuse, same package hashes and
matching comparison). The calculus comparisons
and movie probes are from `7d6c52755` (mvt, tangent) and `fe6a6cc97`
(linearity); the molecule and projectile from `35aa3fd73` with
the same release tools. The movie probes run here too, and verify
the movie's SHA-256 from the shot's source.json. The 1080p
[luma probe](../panel/motion_pair.py) counts a broad pair when at
least 1% of samples differ by 16 codes or more. Ink is Y′ ≥ 60;
pool intersection and union before dividing.

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-picture-pairs
tools/env python3 -B -m perf.c11.panel.motion_pair "$BASE_SCENE_MP4" "$NAME"
# In a checkout of 60c9de8e6:
tools/env python3 -B -m perf.c11.cut_compare area_scale_native
tools/env python3 -B -m perf.c11.cut_compare row_swap_native
tools/env python3 -B -m perf.c11.cut_compare standing_wave_native --reuse
for name in mvt_native linearity_native tangent_native tetrahedron_native projectile_native; do
    tools/env python3 -B -m perf.c11.cut_compare "$name"
done
```
