# Can the eraser be proved hidden before the first sampled reveal?

[Original control](README.md), coordinator CPU pin `c3b875fc5`, receipt
`b2fe406038e6743b1c360fdb2539822f9eaa83de:docs/doperpowers/ledgers/2026-12-20-classroom/emergence.counts`.
The first input guard in `006253dd0` had rejected a floor coordinate
over 100. The coordinator's corrected check is ‖vertex‖<190 m.
The camera stays within 10 m, preserving the actual 200 m proof.
This pin uses that exact corrected source.

Opening centre counts match the archived three checkpoints. The
continuous upper is empty on the opening hold, f30–35, 37–42 and
58. It still admits **957** pixel-frames on f36 and 43–57.
Neither the opening centres nor the two 32-ray sets saw the
eraser there. These frames are **unknown**, not proved hidden.
At f59 the opening centres still miss. The upper admits 33 sites;
U8 rays see 17, interleaved offsets see 22, clipped M192 geometry
sees 28, of which 23 change rounded colour. At f60 the analogous
counts are 290, 215, 237, 276 and 255. Same geometry at the shared
endpoint of both adjacent comparisons. No edit support can be
inferred from a final-frame key alone.

## A contradiction on a cone, not a depth sample

[absence.cpp](absence.cpp) keeps all earlier exclusions and
only examines the upper set. A mesh boundary in the cell prevented
the coarse winding certificate even if **other faces in that mesh**
could have covered the entire cell.

1. Requery the retained BVH against the residual rectangle. Before
   making any inference, require the **whole** chosen foreground
   triangle over the **entire shutter** strictly beyond near and
   strictly ahead of the global lower bound on eraser depth. Use
   the same camera-space chord pad as the original proof. Omit
   degenerate blockers, near contacts and depth ties. Missing
   blockers only reduce proof power.
2. Encode each ordered edge AB as the sign of
   F = ray · ((A−eye) × unit(B−A)). Share a variable only for the
   same two world endpoint triples (reverse order negates). No
   approximate weld, projection coincidence or frame-to-frame ID.
   Before normalization these three cyclic numerators are the
   barycentric weights up to a common factor: for a hit at
   positive depth their signs agree weakly. Conversely if they
   agree weakly with at least one strict, their unnormalized sum
   cannot vanish and the ray meets the closed triangle. This
   follows by expanding the determinant or taking their weighted
   vertex sum. An all-zero grazing configuration proves nothing.
3. At each time endpoint F is affine over the raster box, so its
   extrema are the centre value ± absolute gradient times half
   extents. In dolly progress u, ‖ray‖<1.21, ‖ray′‖<.24,
   ‖ray″‖<.05 (rotation rate 11π/180). Thus
   |F″| ≤ .05·200 + 2·.24·12 + 1.21·28 < 52.
   Enclose the whole box by the two endpoint ranges expanded by
   52(Δu)²/8 + 1e−9 m. Classify only strict signs outside this pad.
   As in the base control this is an analytic enclosure with a
   numerical allowance, not directed-rounding interval arithmetic.
4. Suppose a ray reaches the eraser. It must have missed every
   eligible blocker. Two strictly positive sides of a blocker
   force its remaining side **strictly negative**, since equality
   is covered; likewise with signs reversed. Propagate these
   necessary conditions until no new sign follows. Three strict
   signs agreeing refute the hypothesis. So does elimination of
   every eraser face by opposing strict signs. The implications
   need not hold for all rays, only for a hypothetical surviving
   one. Forget them on descent. A face pruned on necessary
   conditions cannot have been the exposed target in a child.
5. Share work on bounding rectangles of remaining keys. At a
   single pixel, bisect only unresolved boxes, choosing the axis
   with most remaining edge variation. Both closed children must
   prove absence. Limit 127 nodes per pixel, minimum width and
   height 1/16 pixel and time span 1/32 frame. Failure or a cap
   leaves the pixel **unknown**. No centre hit, finite sample
   miss or majority vote clears a cell.

This argument uses inclusive, two-sided triangles in the analytic
camera model. **It is not a hardware fill or tie convention.** The
controls require success across a shared diagonal, but not for a
single half, two copies on the same side, one endpoint moved by
one ULP, a nondegenerate edge-on silhouette or a corner graze.
Depth and near equality must be ineligible. After selection the
independent projected nearest-plane partition checks lanes and
positive areas over the old f59/60 upper masks at 8+192 poses.
The positive controls repeat geometry, not lighting or clock scoring.

The incremental bill includes a second BVH query, full slab checks,
edge indexing, camera/form caches, rectangle partitioning, sign
intervals, triangle classifications, implications and all retries.
`noSubdivision` counts pixels certified without subpixel/time
bisection, including whole groups. Node counts include partial work
even on a failed proof. Cache bytes exclude the edge map, lists,
camera structures and recursion. The original mask and the two
positive geometry audits are reported separately; no rate claim.

## One coordinator CPU invocation

Same staged input and full original notice as [before](README.md):
NovaZeeke's Japanese Classroom, Mitsuba adaptation by Benedikt
Bitterli, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/).
Preserve `01fd2283d:perf/c11/library/classroom/LICENSE.txt` beside
the geometry. This geometry-only TU reads the **same** verified
room.txt; no AgX evaluation. From the staged root, private TMPDIR:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p/absence.cpp" -o "$TMPDIR/absence"
"$TMPDIR/absence" < "$TMPDIR/room.txt"
```

## Result

[All 957 formerly uncertain pixel-frames](absence.counts) were
excluded. The 16 root rectangles sufficed without subdivision:
ten by direct containment and six by implications. The extra
pass visited 13,868 BVH boxes and classified 3,196 intervals.
Together with the first bound, this places the first exposure
with nonzero eraser visibility at **59** in the analytic model,
not 60 as an opening-centre test would suggest. At 59 the pass
kept 30 of 33 possible pixels including all 28 positive M192
squares; at 60 it kept 287 of 290 including all 276. Trying to
remove three pixels on those exposures cost 269 and 1,835 nodes.
Prefer the cheap rectangle test on a likely hidden object. This
does not imply that the full refinement pays on a visible one.
