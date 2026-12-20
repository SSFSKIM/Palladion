# Is the large mixed error a missing state or wrong lighting?

At 1920 f11 (800,405) [the first comparison](RESULT.md) reports
the same 3.14157545-code miss for R15, R15C and Mid8. Even M96
and M192 disagree by .994021 there. This does **not** show that
all three schedules suffer the same lighting error. The displayed
peak discards both sign and colour channel. And a time-average of
a single changing signature is not the same as the average of
several different signatures with unknown dwell.

[Independent discriminator](mixed.cpp), private `d10be0eb9`.
Single standalone TU in place of shutter.cpp with the same
[geometry extraction and compile flags](README.md), no arguments,
from the checkout root. No additional clock selection or geometry
approximation. Keep the four spatial rays fixed. No claim of
integration over the whole pixel square.

## What the output would distinguish

Within one lane, let state s name the **entire ordered signed draw
sequence through the first opaque hit**, including multiplicities.
The empty state is valid. Let p_s be its total fraction in the
dense reference and μ_s its conditional mean scene signal, with
the stack's premultiplication and transmittance already applied.
q_s and ν_s are the sparse counterparts. For each lane,

    sparse − reference = Σ(q_s−p_s) μ_s + Σ q_s (ν_s−μ_s).

The first term changes only **how long** each visible stack
contributes. The second changes the light **while that stack
is present**. The latter includes moving across triangles with
the same signature; it is not purely a change to a lamp or
material. Constant opacity means conditional scene weight is
fixed within a state, which the comparison checks. Coalescing
visits to the same state does not assume the shading is constant.

Average the lanes before film. For a signed RGB attribution, start
at the dense result, change dwell first (including scene weight),
then replace just the within-state specular term, then remaining
light. Print the three successive display differences. This
telescopes for this order; the nonlinear transform would give
different attribution in reverse order. Do not add peak norms.

* `peak` is error relative to 24,576 midpoints. `oldPeak` uses
  M192; the f11 R15 witness checks agreement with the first run.
  `phaseGap` compares the alternating halves of the dense sequence
  (quarter- and three-quarter-bin positions on the 12,288 grid).
  Also compare M1536. A small phase gap cannot prove there was no
  even narrower event.
* `changes` counts adjacent signature switches in the arm, summed
  across lanes. `tv` is mean per-lane total variation distance of
  the two state distributions. `absent` is mean dense mass whose
  signature was never observed on that lane by this arm. The
  converse mismatch refuses attribution: there is no dense mean
  to borrow there.
* `withinPeak` compares sparse light to conditional dense lighting
  at sparse dwell. `oracleDwellPeak` does the reverse experiment:
  keep the arm's own conditional lighting but grant it the dense
  durations. If any needed state is missing, report `missing`,
  **not** a fictitious reconstruction from zero or a neighbouring
  colour. A synthetic two-state negative with common front and
  a missing rear state checks that distinction. The actual f17
  (810,365) torus is the independent constant-dwell control.
* Cost fields are poses, face candidates, triangle tests and lane
  shades for each query set. Reweighted arms share their base's
  input. The phase controls reuse the dense rays. Include the
  per-signature maps, lane comparisons, oracle conditioning and
  additional film evaluations as diagnostic costs; this is not a
  runtime gate. Mid8 still lacks an opening pick, as before.

Use this only to decide what information is missing at the four
mixed coordinates and the one control. If an unobserved stack
dominates, no reweighting of represented states can reconstruct
its unknown light in general. If all states are represented but
the oracle duration substitution still misses, investigate
within-state response and coupling before spending more work
on visibility alone. Neither conclusion generalizes from these
selected witnesses to all pixels.
