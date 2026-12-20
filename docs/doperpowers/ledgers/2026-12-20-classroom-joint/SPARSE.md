# Decoded-edge consumer and visibility bill

[sparse.h](sparse.h) uses only the requested sites, decoded
pixel-local half-planes, geometry and pose. A constant signed line
denotes all or none. The producer's normals, trajectory, original
coverage, edit label, lighting and independent reference are not
eligibility inputs. NovaZeeke’s Japanese Classroom via Benedikt
Bitterli, CC BY 3.0; retain the full staged conversion and notice.

## Where geometry is actually needed

For a sparse patch, the caller can compact decoded cuts where the
packed record still admits backdrop. A packed zero does **not**
justify dropping a geometric cut. For a fused area pass, give this
same solver all requested sites, marking uncut sites with constant
lines. Skipping a packed opaque site for colour must not drop
opening ownership or a state transition.

Rebuild [row spans](../2026-12-20-classroom-pool/BATCH.md) over the
requested bounding rectangle at each pose. Charge the gaps in a
diagonal list too. At a requested site, examine every active triangle
**before** any positive-area threshold. The `uniform` flag is a
sufficient condition for one source owner over the **whole** pixel:

* No candidate means sky. Otherwise require a triangle passing
  the three signed edge inequalities and both slab conditions
  everywhere. A lower bound on an affine form is its constant plus
  the negative parts of its two slopes. Require strict slack, using
  the same coefficient-scaled allowance as span discovery.
* Try the full triangle with highest lower reciprocal depth. Its
  reciprocal depth minus each other candidate's must be strictly
  positive across the square, including where the other triangle
  might not actually cover. Guard by 1e−10 times one plus the
  rival's absolute coefficient sum. If not proved, take the mixed
  path, even if only one owner is left after clipping.

A proved whole face needs no polygon construction. For its optional
shifted centroid, reflect and swap coordinates so the smaller cap is
ax + by ≤ h, 0 ≤ a ≤ b. For h ≤ a integrate the corner triangle;
otherwise the upper limit on y is h/b − (a/b)x across the square.
With k=a/b and m=h/b−k/2 the latter moments are
(m, m/2−k/12, (m²+k²/12)/2). Undo the coordinate changes.
This also handles axis-aligned cuts. Uniform **ownership** is not
uniform light: ignoring the centroid shift remains an approximation.

On uncertainty, use [per-face subtraction](../2026-12-20-classroom-moments/GEOMETRY.md).
Reject disjoint masks before splitting. For each remaining polygon
test its vertices against the decoded line. Route its existing moment
directly if it cannot straddle. On a crossing, stream vertices to
the fan on their side and intersections to both, with no new overlay
polygon lists. Accumulate each side directly; reducing to a centroid
before testing the edge would lose disconnected regions. The caller
weights these raw moments by actual transmission, not by a packed
normalization denominator.

## Limits and negatives

There is no positive sliver cutoff in this consumer. Numerical
fragments can increase work even on apparently simple pixels.
A synthetic 2⁻⁴⁷ px² triangle lies between all four standard lanes.
All four point owners are the rear plane; the proof must refuse,
and a vertical cut must recover half that tiny triangle on each side.
Moving the same triangle behind the plane must allow the shortcut.
The 1/4096 caps, reversed normal and axis controls compare closed
forms with direct clipping. These are engineering guards for the
bounded analytic double model, not a hardware edge convention.
Negative fan terms are charged as roundoff, large negatives and
capacity failures stop the study. Compare against the projected
oracle per face as well as in total; a small aggregate mass error
does not establish identical owners.

`sparseDiscovery` counts the query, slots and span processing;
`sparseProof` counts local setups and full-face/depth comparisons.
`unresolvedSingle` counts conservative extra work, not proof wins.
`sparseVisibility` counts only unresolved geometry; `allFanVertices`
also includes streamed ink moments. `sparseCut` distinguishes unit
formula, candidate polygon tests, actual straddlers and generated
intersections. `both` counts owners on both sides, not polygons.
Do not equate any of these counts with independent shades. Payload
peaks exclude temporary fragments, allocator, recursion, input lists
and the caller's stream and mapping data. Compare sparse and fused
work separately, never add two alternative discovery bills.
