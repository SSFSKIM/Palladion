# Separate ownership from the colour clock on opaque 3D

**Use Mid8 area as the next quality comparator**, not as a renderer
default. On these five pairs it reduces target edit-jump RMS against
M192 on every transition relative to R15 area. It does not minimize
the worst error at first reveal. Keep R15 where opening colour must
use the opening clock. Gauss–Legendre 8 wins on smooth walls but
loses the first reveal badly. [Method](README.md), [full CPU output
and pixel witnesses](pairs.counts), 0846d46a4. Japanese Classroom
by NovaZeeke via Benedikt Bitterli, CC BY 3.0.

## Same scene, same support, at most 32 shades per site

The measurement is the change from frame to frame of the displayed
difference between two colours of the eraser. RMS and peak are in
continuous display levels, the outlier count uses rounded jumps.
Reveal = starts 58 and 59 (304 transitions), later = 65,77,89
(2,548); 59 is shared. Linear Y is before film, not display luma.

| Rule | Reveal RMS | Later RMS | Pooled RMS | Peak | >1 level | Linear Y RMS | Paid slots |
|---|---:|---:|---:|---:|---:|---:|---:|
| R15 | .3740 | .0898 | .1487 | 2.086 | 24 | .000588 | 134,536 |
| Mid8 | .3323 | .0633 | .1239 | 2.393 | 9 | .000536 | 134,841 |
| GL8 | .5767 | .0699 | .1995 | 2.696 | 52 | .000908 | 135,315 |

At (961,501) the f59→60 peak increases for Mid8. Each clock also has
an aliasing counterexample: a unit-range cosine averaging ½ is read
as zero at 8 cycles by Mid8, and as one at 7½ by R15. GL8 leaves
a central gap of .1834 exposures. On all four translating half-plane
sweeps GL8 had lower summed integrated squared error than Mid8 or
R15. These controls explain why no one clock is promoted unconditionally.

## Two independent limits

* [Picks](PICKS.md) were charged once per endpoint for **every**
  option, not obtained from the colour cohorts. All 39,976 ordered
  face/depth queries matched the independent traversal. Signed
  spans took 12,560 box visits rather than 19,324,306; they also
  needed 483,836 range tests, 2,709,000 sign dots, 662,200 lane tests
  and 67,619 leaf checks. Up to 274,560 B scratch plus 73,216 B output.
  A tiny triangle absent from the positive-area schedule can still
  own a picking lane. Preserve the pre-area candidate list.
* No merged metal samples in the classroom imply nothing about
  metallic highlights. In the separate [synthetic glint](GLINT.md)
  at roughness .04, ordinary direction grouping changed rounded
  values in all three frames for both R15 and Mid8. At the same
  slot count roughness weighting reduced merge peak error from
  .583 to .074 (R15) and .569 to .078 (Mid8), no rounded changes.
  The stress is not a general guarantee or an on-scene win.

All arms pay for batched geometry, clipping and scheduling. A slot,
a box visit and a shader invocation are not interchangeable timing
units. None of this establishes native speed, a different preset,
or correctness with transparent or correlated overlay samples.
