# Can a single velocity carry a transparent pixel?

**No, even with exact trajectories.** At one source ray the upper
layer can be stationary while transmitted material moves in either
direction. Even tracking every visible layer does not supply a surface
revealed from behind an opaque one. Neither failure requires lighting
variation, subpixel interpolation or previous-frame state.

[Private CPU diagnostic](main.cpp) at 7b9594384; [raw results](results.txt).
Linear flat values, no tone or transfer function, no new renderer modes.
All references evaluate the tested poses, not a continuous exposure
between them.

## Identical opening controls

A periodic 64-position row, constant-opacity bands, integer motion per
step, eight equal weights. For each pose, independently find all
covering bands and compose back to front, higher depth rank first in
visibility and later band winning a tie. [Comparison](gather.h) instead
starts from an opening list, moves records forward, sorts at destination
and resolves front to back. No texture filtering needed.

- Every opening value and front velocity agrees between stripes
  travelling right and left behind the same stationary 25% veil.
  At x=8, the exposure difference is .65625. **Any** function of
  those opening buffers alone must err by at least .328125 on one.
- Two black opaque bands initially hide a third whose ink is either
  white or black. The two visible prefixes through **one extra layer**
  are identical. A reveal at x=0 changes exposure by .875. Retaining
  16 or 32 opening records misses the reveal; 48 records, 384 moves
  and 184 blends suffice. These are information limits for the stated
  buffers, not for a reader that can query all the geometry again.
- Opposing transmitting bands also exchange depth. The layer method
  with updated order and 144 opening records matches all poses;
  retaining opening priority costs .375 at one pose and .1875 in
  exposure. A front-vector lookup loses .328125 in exposure. The
  shared-velocity control with a co-moving background is exact even
  for the one-vector method.

Mode −1 gives the flattened warp the *current* front motion for free,
one lookup per destination per pose (512), and no layer work. Modes
0/1/2 retain through the first opaque plus that many extra records;
3 has two extra but does not update order. A record here is a pair
of integers (rank and band ID) plus access to the motion/material
table. Counts exclude sorting, headers, opening classification and
clears. The per-pose reference does not rely on the retained records.
An uncovered destination defaults to black, stationary when looking
up the source. This matters at edges: the reveal case includes empty
areas, the transmission pair and depth exchange do not.

## Real geometry: motion disagreement and source availability

[Mesh test](mesh.h) using the same [W3d camera and intersection
model](../../shutter/gloss/world.h) as the other mesh probes. No changes
to geometry, opacity or tie order; no cards. At 320×180, choose (5,5)
then every tenth pixel in x and y with offset (.375,.125). Four frames
17, 51, 31, 83, each 576 rays at f+j/16 for j=1…7. The opening term of
this half-frame eight-pose comparison has zero error by construction.

At each destination intersect the actual posed triangles. Move each
contributing point through its inverse rigid transform into the opening
pose, project it, and intersect the opening scene at that precise
location. Verify the same triangle and depth, distinguishing hits
behind a nearer opaque draw from off-screen or back-facing points.
Weight by opacity times remaining transmission. No coverage from empty
space contributes to the motion metric. Per ray, the weighted mean
minimizes weighted squared displacement error for **any** one vector.
It is an oracle, not a new velocity proposal.

- 996–1,088 of 4,032 sampled rays per frame have multiple contributors.
  On 453–502 there is a pair each with weight ≥.05 separated by more
  than one pixel of motion. Maximum separation 6.58 px. Front vector
  RMS .569–.687 px, optimal single vector .432–.504 px; exact per-layer
  motion has no such disagreement by definition.
- Separately, use the mesh's constant base RGB as a diagnostic label.
  No emission or lighting calculated. Direct reference composes
  current hits at each pose. Single-vector warp uses the flattened
  opening stack under the exact nearest contributor displacement.
  Layer lookup is deliberately favourable: give it every destination
  correspondence, weight and order. Missing source contributes black
  without redistributing its weight. Empty destinations return black.
  `base` tuples are differing poses (>1e−8), peak pose-channel error,
  peak exposure-channel error and exposure RGB RMS.
- Single-vector peak exposure error .195–.306. Even with oracle
  correspondence, 16 contributions in f17 and 12 in f31 were hidden
  at the opening. The former needs as many as three additional records
  after the first opaque; exposure peaks at hidden capacities 0,1,2,3
  are .151875, .09625, .0336875, 0. In f31: .168438, .048125, .003094,
  0. No extra records were needed at the sampled sites in f51 or f83.
  These are sample counts, not a safe cap or a full-image frequency.
- This is **not a cheaper renderer**. For instance f17 used 143,567
  triangle candidates to obtain 5,353 hits on the 4,032 destination
  rays, then 565,832 more candidates to check the sources of 5,172
  contributions. Most source requests were not hidden. The hidden
  rank counts are at exact projected coordinates, not packed image
  texels; storing a discrete layer atlas does not provide those
  lookups for free. A practical rejection or repair method must
  discover the difficult sites without this oracle and charge its cost.

## Can we flag missing sources without destination hits?

[Guard](repair.h), [results](repair.txt) at 66503ceb8. Focus on the
k=0 source-availability question, **not** front-vector error. Before
any destination ray intersection, use only the ray, draw transforms
and object-space root boxes. Intersect the ray with each draw box.
Treat any potential non-floor opaque destination as uncertain (it
could have been back-facing). For each remaining segment, project
both endpoints into the opening pose of that draw. With positive
clip w the two projections bound all intermediate projected positions
and depths. Retry on possible clipping, viewport exit or screen overlap
with an opening opaque box that might be nearer. The frozen static
floor is special: the eye and a point strictly above it cannot be
separated by that plane. Treat uncertain floor crossings conservatively.
This assumes the supplied one-sided horizontal, non-overlapping floor,
not a general inference about planar meshes.

The guard marked 1,418 of 16,128 rays, including all 20 rays with
a missing source (28 contributions). **1,398 unnecessary retries.**
Even f51 and f83 with no misses marked 391 and 252 rays. Four cold
sets of 32 opaque box-corner projections, then 193,368 ray/box tests,
46,079 endpoint projections and 89,441 overlap checks. Direct replay
on marked rays would need 68,243 of the 559,169 target triangle tests.
The experiment evaluated all destinations and exact source queries to
audit the decision. No misses here is finite evidence only. Root boxes
were already resident in the reference; building the full mesh index
just to supply them would be inappropriate.

The guard does **not** reconstruct unmarked samples. It only indicates
when an ideal continuous layer source might lack a hit. Correspondence,
destination order, visibility weights and filtered access remain costs
of the oracle above. Do not interpret the reduced retry count as an
end-to-end performance result or as approval to warp flattened pixels.

Reproduce on the admitted CPU lane from the checkout root using
`bash cpp/render/view3d/tests/placement/layer_motion/run.sh build`
then the same command with `check`, `suite` and `repair` separately.
