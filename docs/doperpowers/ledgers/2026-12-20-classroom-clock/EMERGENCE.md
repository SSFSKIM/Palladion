# Visible aliasing before changing the classroom clock

**Test timing first, not just more spatial precision.** At the
second reveal the reference says the eraser edit should change blue
by −55 rounded levels between the two frames at (962,499). The
authored eight instants give −68. This error occurs where the
eraser is detected at **both** frames, not just where it first
appears. Conversely the worst jump error in the revised picture
across the full footprint is outside the visible edit.

[Classroom fixture and notices](README.md) (NovaZeeke, Japanese
Classroom, CC BY 3.0). Prior joint pin `c3b875fc5`, [motion method](../2026-12-20-classroom/MOTION.md).
Serial CPU receipt
`b2fe40603:docs/doperpowers/ledgers/2026-12-20-classroom/emergence.counts`,
overview and both complete pairs PASS. This is an analytic CPU
observation, not the output of a native shot.

## Presence vs appearance

The overview's first sampled target hit is f59, not proof of
continuous absence at every earlier exposure. The conservative
support excludes f58. The f59 **opening** misses the edit
throughout the union, whereas the integrated reference already
changes 23 rounded pixels. f59 appears in both pair logs; count
it once for exposure, twice only as an endpoint of different
transitions.

| Exposure | M192 area sites / rounded edits | U8 four lanes | U8 clipped areas | M192 four lanes |
|---|---:|---:|---:|---:|
| 58 | 0 / 0 | 0 / 0 | 0 / 0 | 0 / 0 |
| 59 | 28 / 23 | 17 / 17 | 20 / 19 | 25 / 24 |
| 60 | 276 / 255 | 215 / 215 | 232 / 221 | 260 / 255 |

Of the 11 and 61 U8 geometric misses, eight and 45 respectively
are not seen by the dense area rule until after 7/8. But the
largest **rounded edit losses by continuous magnitude** begin
at the last sample's edge: M192 first sees both at u=.872396.
At f59 (960,500) U8 rays report no eraser, U8 area .000592,
M192 .060635. The rounded edit disappears instead of (+2,−5,−5).
At f60 (983,511) the fractions are 0 / .000531 / .055971; the
lost edit is (+2,−4,−7). Even integrating space exactly at these
eight times would yield zero rounded change on both.

There is also a bias on detected pixels. At f60 the eraser
occupies 84.84088 pixel-exposures by M192 but 74.43750 by U8
rays. Entirely missed sites explain 1.31481 of that 10.40338
deficit. U8 **area** integrates to only 73.80685. More faithful
spatial integration alone removes some accidental compensation.

## Matched signed jumps

Continuous code RMS, across all three channels on targetJump.
Base and coral are separate renders. Edit is the displayed coral
minus the displayed base. Timing alone compares U8 area to M192;
space alone compares four lanes to area at U8. They are signed
components, not independent variances.

| Pair / n | U8 base | U8 coral | U8 edit | Edit: time / space | Dense four-lane edit |
|---|---:|---:|---:|---:|---:|
| 58→59 / 28 | 2.47282 | 2.89070 | 2.49294 | 2.37987 / .74358 | .66794 |
| 59→60 / 276 | 2.25822 | 3.39112 | 3.49012 | 3.41103 / .92496 | .37691 |

At (962,499), U8 edit bytes are (+5,−13,−13) then (+24,−65,−81)
vs M192 (+7,−17,−18) then (+23,−60,−73). Four lanes understate
the first frame's exposure and overstate the second's; errors
reinforce in the jump. Peak continuous edit jump discrepancy is
12.2838. By contrast, at (986,511) there is no M192 eraser hit
in either frame, yet the revised picture's jump residual reaches
12.3579. Attributing every moving edge to the edit would conflate
these failures.

Both BVH/projection lane comparisons had zero ID disagreements.
Across both pairs, maximum same-time spatial quadrature sensitivity
is below 3e−12 codes; the interleaved 96-node halves differ by
up to .790 code in edit response. Neither is a bound on continuous
error. A difference comparable to that scale needs more care
than the missing changes and large jumps above.
