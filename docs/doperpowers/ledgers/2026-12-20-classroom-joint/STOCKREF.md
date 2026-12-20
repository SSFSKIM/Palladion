# A reference conditional on certified Screen geometry

[Projected control](stockref.h), private pin `f7e363f72`.
NovaZeeke's Japanese Classroom via Benedikt Bitterli (CC BY 3.0);
retain `01fd2283d:perf/c11/library/classroom/LICENSE.txt` and the AgX
notice. This is a double-precision CPU comparison on sampled sites
with real overlay records, not a stock device render.

**What the comparison can answer.** Given a certified local line,
its actual paint opacity and an ordered packed overlay record,
how closely do the tested estimators approximate visible radiance
at the same eight poses? This does not validate the supplied
certificate. At an uncertified step, the reference deliberately
uses the ordinary whole pixel, not a reconstruction of unknown
overlay geometry. A mixed exposure or jump therefore compares
against a hybrid reference. Agreement there cannot establish
correct conditioning under curves, multiple inks, masks or text.

## Independent geometry

* Project the classroom at each pose and resolve the nearest opaque
  surface by polygonal depth competition, starting with sky. This is
  independent of the batched candidate's BVH, visibility proofs,
  clipping and work selection. It shares the camera, geometry and
  material inputs. The projection routine's existing 1e−14 positive
  fragment cutoff remains in force; the skipped-area counter is not
  a per-sample error bound.
* For every visible cell compute its uncut area and first moments
  from a boundary integral. Split certified steps at
  `line.x*u + line.y*v + line.b >= 0` in pixel-local coordinates.
  Accumulate area and first moments from the clipped triangle fans,
  checking their sum back against the unsplit cell totals per face.
  Include sky as face −1. No centroid is queried for a new owner.
* Independently integrate the line over the unit square. Swap axes
  so the vertical coefficient has larger magnitude. Between crossings
  at y = 0 and y = 1, an occupied section has affine height h. Its
  area and first moments per unit x are h, x h and h times the
  section midpoint. Simpson integration on each such interval is
  exact for these polynomials in real arithmetic. This check neither
  assumes the frozen (2,1) slope nor calls the candidate cap formula.
* Compare per-face mass and both raw first moments in L1, counting
  missing and extra faces. Compare the whole for every supplied
  candidate and both sides when it was given the cut. The thresholds
  (1e−9 for square totals, 1e−8 for summed per-face residuals) are
  diagnostics only. They do not set selection or shading weights.

## Reference lighting and accounting

A certified step uses the measured polygon mass
Z = outside + (1−opacity) inside, including sky. Divide each weighted
scene sum by Z, preserving the scene weight separately from sky.
Use zero Light at Z = 0. Do **not** divide by one minus packed alpha;
even compact records rounded to clear may have a geometric cut.
Uncertified steps ignore the line and opacity entirely. Packed
records still control all overlay compositing and maximal run
boundaries. No opening pick or overlay ownership contributes area.

The same reference fan integrator as the analytic study uses
three symmetric samples per triangle for low and twelve on its
four children for high. Compare the two as a sensitivity check,
not a rigorous spatial error bound. The oracle counts all supplied
sites, including ones hidden by packed opaque paint, separately from
candidate work. `stockRefControl` tests an oblique triangle, vertical
and horizontal edges, a 2⁻⁴⁷ cap, mixed sky and zero transmission.
`stockRef` counts requested sites, geometric cuts, cell clip attempts,
whole and side comparisons and peak errors. `splits` counts every cell
submitted to clipping at a certified step, even when one side is empty.
The following projection and lighting bills charge the shared depth work
and both quadratures.
