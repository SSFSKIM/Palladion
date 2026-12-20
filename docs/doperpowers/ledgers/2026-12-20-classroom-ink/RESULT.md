# Condition on what the ink leaves visible

**Do not composite the whole-pixel area average under a partial
overlay.** The [analytic](analytic.counts) and [packed](packed.counts)
passes at df7d026e4 agree on the failure. Even high-order shading of
that average leaves essentially the same error. Measure the visible
parts on either side of the edge before reducing each face to a
centroid. For half opacity retain half of the covered contribution.
See [transfer](TRANSFER.md) and [geometry](CUT.md). This is a private
opaque classroom comparison, not a new sample rule or a timing result.

## What changes on the two-frame reveal

All eight [frozen cases](README.md), 1,088 pixel transitions with
a partial geometric cut. The same pixels can appear in multiple
cases. Error is the change between frames in displayed eraser-edit
RGB relative to independent high-order clipping **at the same eight
instants**. No temporal convergence claim.

| Packed overlay | RMS | Peak channel | Over one rounded level |
|---|---:|---:|---:|
| Four ordered points, normalized transmission | .505 | 5.255 | 97 |
| Independent whole-face moments | .205 | 3.146 | 11 |
| Independent high-order whole-pixel lighting | .205 | 3.146 | 11 |
| Transmission-weighted moments | <2e−8 | <2e−7 | 0 |

With conditional moments the original and recoloured **pictures**
also matched every rounded channel, across both complete crop
endpoints. The analytic pass had 95, 15, 15 and 0 edge outliers
respectively. The cases share geometry across arms for comparison:
one conditional case shaded 5,613–27,047 owners, versus 73,728
four-point calls, but needs the ordered visible partition and up to
911 additional splits at the ink edge. A texture, shadow or narrow
glossy highlight can break a one-centroid approximation.

## Which record drives a run

[Stock 2D comparison](../2026-12-20-screen-edge.md) checks
[the same packing helper](packed.h) against Tier 0 at 91e3d5e2a.
The experiment changes only the premultiplied Screen record used
for run partitioning and transfer. The point alphas already have
exact half representations. The continuous transmitted integral
still divides by its actual mass. Using 1 minus **packed** alpha
there could divide by zero on an actual uncovered sliver.

Across both frames, all 7,344 run boundaries survive packing here,
and all 36,114 zero-transmission point fallbacks remain. Only
the visible subset drops from 518 to 304 because 214 partial
geometric records round to opaque. Neither
pass pools nonconsecutive matching records. Doing that changed a
channel by 18.51 levels in the synthetic control. The reference in
each pass uses its own overlay records; matching it does not mean
the two passes give identical images, or that native 3D has run. Conditioning uses the retained edge,
which the [equal-record counterexample](../2026-12-20-screen-edge.md)
shows is not recoverable from a packed overlay alone.
