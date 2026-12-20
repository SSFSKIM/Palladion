# Where a mean view can lose the highlight

The five area-opening jobs shaded 34,039 metallic representatives
but **none** merged unequal views. Of 143,010 all-owner slots,
4,361 coalesced exactly and 4,113 joined different lit directions.
The resulting 134,536 paid slots included 575 reduced groups with
opening members. The largest unequal-view change in integrated
light or edit fields was 2.6861e−11 or less, with zero rounded
endpoint changes. That tests the joined *dielectrics*, not the
metals. Source `603f71321`, receipt
`e288125d0:docs/doperpowers/ledgers/2026-12-20-classroom-opening/pairs.counts`,
`separateOpening` onward in each pair, not the prior replay.

[Private synthetic stress](glint.h), `13d0a3a2a`. Camera and
backing materials from NovaZeeke's Japanese Classroom via Benedikt
Bitterli (CC BY 3.0); keep `01fd2283d:perf/c11/library/classroom/LICENSE.txt`.
Use the same AgX assets and notice. No change to the authored scene.

## Isolate the response, not visibility

Hold the pixel partition fixed for frames 149–151, near the fastest
tilt of the smoothstep camera. Two vertical lit strips in pixel
(960,540) use the actual animated rays at their centroids. The
dielectric covers the left .4 of the pixel. A metal foil is centred
at x=.5. Both have the same float-upload normal, the half vector
for the foil at frame 150.5 and the authored sun. Their mesh IDs
remain distinct. Split the rest equally across the first 28 mesh
materials, each with direct lighting off, retaining independent
mesh keys. These are stipulated visible areas, **not** a projected
mesh test or a claim about the prevalence of this configuration.

Use the Classroom metalness .8 with synthetic base (.7,.55,.4).
Compare the authored roughness .32 with .04, at which the shader
clamps a = max(.002, roughness²). At the peak GGX D = 1/(π a²).
Set the foil fraction to 4π a² (about .132 and .0000503) so the
integrated peak stays finite and useful through the display transform
instead of saturating the whole pixel. This deliberately changes
area with roughness; compare arms **within** each stress. All arms
including the reference sample the same spatial centroids. The
unmerged reference checks view pooling, not centroid accuracy.

## How to read the rows

* M192 uses 28 constant + 384 lit slots per frame. Full R15 or
  midpoint uses 28 + 16. Both use fixed visibility and positive
  time weights. Each constant class has one view-independent value;
  evaluated once in the probe, charged to every arm. No geometry
  or picking work is inferred from these counts.
* `chord` calls the same Ward reduction as the area scheduler on
  the 16 lit entries with four free slots. `minimum` leaves two
  slots, one per lit key. `weighted` has the same four slots as
  chord but weights the chord variance by 1/a⁴. Scale mass and
  vector sum together, undo mass scaling at resolve. This changes
  competition for slots between keys, not the mathematical mean
  within a given cluster. Near a GGX peak, D has amplitude O(a⁻²)
  and angular width O(a), hence absolute curvature O(a⁻⁴). This is
  a sensitivity heuristic, not a bound; it can overpay for a shiny
  material far from its highlight. No reference colours enter it.
* `metalTotal` counts foil evaluations across three exposures;
  `perFrame` includes all classes. `time` is full eight versus
  M192, `merge` reduced versus full eight, `total` reduced versus
  M192. Subtract signed RGB errors of consecutive frames before
  taking a jump peak. Peaks are absolute maxima in continuous
  display codes except `mergeScene` (linear before film).
  `Changed8` counts exposures differing in any rounded channel.
  Peaks need not add; merge bias and time error may cancel.

Controls check the .32 formula against the original metal shader
model, the changed peak at the roughness floor, conserved mass per
lit class, slot counts, view dependence, and a nontrivial chord
failure at the floor. No advantage for weighting is asserted.
