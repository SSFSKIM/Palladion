# Does changing the clock change the benchmark?

**It depends on what we count.** In Standing Wave the migration changes
1,223 one-step keys but only 311 CPU pictures. In the row swap the broad
motion count and ink overlap miss a real paint-order error. Keep both
identity and picture checks. Neither times a renderer.

These are new versions of three development shots from **two** existing
chapters. Select one version per timeline. The default inventory and
historical inputs are unchanged. Together with the [recap](recap/native/README.md)
there are now four native replacements for the eleven [historical
clock users](../../../docs/doperpowers/ledgers/2026-12-20-p1-c3-native-cuts.md#timing-edits-and-clock-migration).
The native scores anchor actions in frames, not by switching clock
flags or rounding each wait. They preserve the old edits and total
lengths. All are silent.

## Same index, different version

Count positions, not distinct values. Compare the original on the
historical clock with the replacement on the **same Linux release
build**. Repeat for the edited film: all three columns of differences
are the same for those versions. No comparison across edits in this table.

| Replacement and record | Frames at 30 Hz | Different key, one step | Different CPU overlay, one step | Different key, eight steps |
|---|---:|---:|---:|---:|
| [area_scale_native](area_scale/native/comparison.json) | 625 | 0 | 0 | 0 |
| [row_swap_native](row_swap/native/comparison.json) | 1,412 | 223 | 222 | 226 |
| [standing_wave_native](standing_wave/native/comparison.json) | 1,518 | 1,223 | 311 | 1,255 |

The default overlay probe compares transparent 1080p RGBA float bytes
only where one-step keys differ, assuming equal keys yield equal
overlays. It does not compare backgrounds, picking IDs, a shutter
integration, GPU results or compressed video. For Standing Wave we
also rasterized **all 6,072** positions across the two versions and
their edits. The per-position digest join checked equal keys and
confirmed the direct byte counts.

**Area.** In the release, the grid moves over the matrix header.
The native SDK keeps paint order by default. Without explicit placement
the build had the correct duration and all eight action spans but
changed 509 one-step pictures on [113,622). Moving the group to the
front at the start of the transform restores the historical keys.
[Movie comparison](area_scale/native/motion.json): all 107 broad
transitions retained, one extra, 93.32% pooled ink overlap.

**Row swap.** The opposite ordering matters. An introduction of an
already visible arrow didn't move it above a new translucent polygon.
[Explicit placement](row_swap/native/scene.py) keeps the white turn
arrow on top through the swap. At 1377 the movie's peak Y′ in columns
[1151,1158), rows [734,740) is 240. In that patch the CPU peak returns
from 204 to 235;
it was 235 for both at 1189 before the swap. This accounts for the
picture change from 1190 to the end. At 712 the key changed without
changing pixels. Yet [before](../panel/chain/controls.json) and
[after](row_swap/native/motion.json) both have **zero** broad transitions
and the *same* pooled ink intersection and union (163,431,657 /
165,184,189). A mask cannot see this tint.

**Standing wave.** The [new score](standing_wave/native/scene.py)
moves a phase tracker between the observed cue boundaries, including
repeated poses and the hold at [1105,1184). Each displacement arrow
is one silhouette. During fades the arrows hold their pose even as
the waves continue. This replaces a sampled clock and fixes detached
arrowheads. It isn't an isolated clock change. The next shot picks up
at phase 1,153/30 s. [Against the movie](standing_wave/native/motion.json),
1,093 of 1,094 broad transitions agree with no extras; ink overlap
98.17%. The broad counts are identical to the historical adaptation.
Those aggregates would not check the hold, shapes or handoff.

## Would a populated cache help?

Standing Wave, one step, no evictions. Count distinct items **absent**
from the full first film, wherever they appear in the second. These
are two different comparisons:

| Transition | New keys | New CPU overlays |
|---|---:|---:|
| Historical original → native original | 1,140 | 233 |
| Historical edit → native edit | 1,140 | 233 |
| Historical original → historical width edit | 1,160 | 1,022 |
| Native original → native width edit | 1,159 | 1,022 |

A migration makes the gap between key misses and novel content look
large. At **912 positions**, a previously unseen key produced exactly
the old picture. For the width edit within either score this happens
at just **one** position. Most of the remaining difference between
the two distinct counts for that edit comes from multiple different
keys producing the same *new* content. A picture digest computed after
rasterization cannot skip that rasterization. Do not infer a cache
speedup, or price a typical edit from a code migration.

## Reproduce

Linux release at `de04ca0a8` (determinant comparisons), `7d5644189`
(movie comparisons and wave comparison), `1a1abeca0` (wave reuse,
same package hashes and matching comparison). The movie probes verify
the input SHA-256 from the historical shot's source.json. The 1080p
[luma probe](../panel/motion_pair.py) counts a broad pair when at
least 1% of samples differ by 16 codes or more. Ink is Y′ ≥ 60;
pool intersection and union before dividing.

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-picture-pairs
tools/env python3 -B -m perf.c11.cut_compare area_scale_native
tools/env python3 -B -m perf.c11.cut_compare row_swap_native
tools/env python3 -B -m perf.c11.cut_compare standing_wave_native --reuse
tools/env python3 -B -m perf.c11.panel.motion_pair "$BASE_SCENE_MP4" "$NATIVE_NAME"
```
