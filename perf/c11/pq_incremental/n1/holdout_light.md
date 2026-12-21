# Screen-only shutter work

Private CPU controls on the unedited SDK scenes. No mixed 3D and no
timing or native claim. The separate opening label does not enter
the colour runs. Use the snapshot's actual encoded float background,
not black by default. The driver must check an unchanged background
and no scene-light input across every batch of the exposure.

## Dense baseline

`3b1c43786` holdout_light.h on `78ed0847e` mirrors the signed sRGB
upload in cpp/render/regions/src/composite.cpp (double decode, float,
half, float). Precompute the ordered background additions for every
possible run length. Compare all eight binary16 words of packed
Tier-0 stock, including the four point alphas. Close a consecutive
run of m steps exactly as in motion_fold.h for eight, generalized
to share m/n. Preserve clear and opaque identities. Partial opacity
composites over encoded background before decoding. Only the final
display-linear sum is clamped, encoded and multiplied by 255, all
in float, then widened for the score. Round by adding .5f in float
before floor. The counter for differences from double rounding is
a diagnostic, not a different output mode.

A 32-byte Fold per pixel is 66,355,200 bytes for 1920×1080, plus
the frame-level backdrop table. A held interval must be proved
identical; repeat consumes its full logical duration and never
breaks a run at a batch boundary.

## Sparse 16mid

`d07bb5109` skip_light.h over `9cdf9538d`. A new Stream starts each
frame at transparent stock everywhere. The driver must resolve
every initially nonempty lane, then every unproved transition at
the original address, including erasure to zero. A changed program
can still give identical raw stock; that event advances the order
check but does not close the run. On a real split at j, the old
run receives duration j−start. The final run receives 16−start.
Thus skipped poses require neither a per-pixel visit nor a repeated
addition to an intermediate display colour.

Each 64-pixel block allocates 1,152 bytes on its first event and
768 bytes on its first split. The directory is two pointers per
block; fully populated payload plus directory on a 64-bit host is
62,726,400 bytes before the Stream object and allocator. One final
scan writes all pixels (49,766,400 bytes). Never-submitted lanes
share one blank result. Counters price logical field transfers;
not included are cache effects, directory pointer traffic, allocator
overhead, and upstream proof and strip data. Input bytes may be
register handoff, not memory writes. Physical overflow work is a
separate resolver quantity.

## Lower bound on what event skipping can save

`678a5c12e:docs/doperpowers/ledgers/2026-12-20-classroom-joint/holdout.counts`,
two frames per scene. In illustration 116 the dense 16mid stream
has 7,351,725 runs including 208 point-only splits. In linearity
522 it has 4,403,419 including 202 point-only splits. Even if
every hold is proved, nonclear closures for 16mid vs 8mid remain
5,212,889 vs 3,708,258 and 300,918 vs 211,000 respectively.
Of these, partial over operations are 793,158 vs 425,077 and
234,967 vs 147,356. This cut skips repeated resolution, not those
transfers. Compare logical exposures, actual submitted pixels,
proof cost, resident state and closed-run work separately.
