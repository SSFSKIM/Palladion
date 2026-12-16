# Eliminating tile phase requires more than a different contact rule

The [phase witness](phase.md) used a drawing that only touches the
boundary of a pixel. **Even exact open-interior contact doesn't remove
tile-phase dependence when class selection follows a tile-wide opaque
cut.** The second dependency reaches pixels far from any tile boundary.

Private [cut.cpp](cut.cpp). Numerical model of the integer G2 spike at
`5bbf22547`, not G2_FLOAT (the latter expands the horizontal extent by
four grid units). No claim about today's Hybrid64 or a native run. In
`spikes/tier0n/g2/src/model.cpp:600–611,718–730` an opaque paint covering
a tile with no assigned edge discards earlier drawings **before** counting
touching entries. See also `shaders/g2_fine.slang` at the update to sCut
and the loop starting at that cut.

## Constructed counterexample

Put the white 50-code strict arc of [the previous experiment](phase.md)
at pixel (22,7), inside a 48×24 viewport. Remove the adjacent black
rectangle. Instead, **before** the arc draw a rectangle with left edge
x=22.5, y=2..14, then an opaque black rectangle covering
[15.5,34] × [−2,18]. The black one covers the interior of the current
tile [16,32] × [0,16], with no edge assigned to that tile. The hidden
rectangle can't influence the class. Pan everything +1 in x: that same
cover now starts inside the tile at x=16.5, while the target pixel
moves to (23,7), still fully covered before the arc. No uniform
tile cut, two touching entries, and now the white arc uses all 64
samples instead of area. The hidden work can be forced back by a
remote boundary crossing even though the visible input near the
examined pixel is unchanged. The same white arc therefore gives
133 → 183 over black by the previous construction.

## Five classifiers

All are over the same pre-flattened, snapped lines. Generate tile
candidate lists by floor/floor as in G2. At each tile's upper left
compute the winding by signed crossing deltas. The most recent opaque
drawing covering the corner with no binned edge is the cut. For each
contact convention it suffices to retain the last two **different**
touching draws at a pixel and compare the older against the cut.

1. **G2**: original bins and cut, closed pixel test over assigned edges.
2. **Closed**: expand the bins to every tile closed boxes touch, including
   predecessors. Recompute the cut with those expanded lists.
3. **Half**: use original bins and cut, but require some point in the
   left/top inclusive, right/bottom exclusive pixel.
4. **Open**: use original bins and cut, but require some point strictly in
   the pixel interior.
5. **Pixel**: use open contact for complexity. Discard everything through
   the most recent opaque paint with nonzero fill at the pixel centre
   and **no** edge in the open interior. The fill is constant on that
   connected open set. The eligible set of drawings no longer depends
   on the binner. This is not a shortcut based on all 64 point tests
   happening to be covered.

Half and open contacts are computed by intersecting exact rational
parameter intervals for the four inequalities; strict bounds matter
even when the interval degenerates to one point. Pixel cut uses the
draw's actual even-odd or nonzero rule. Test endpoint, corner,
edge-aligned and diagonal cases separately. The pixel cut is at least
the original tile cut, which in turn is at least the expanded bin cut.
Both relations are asserted at every queried position. Tile phase
changes cannot affect the last classifier by construction: compute
its inputs once, in the original coordinates, and use that invariant
as the control. Counts are **class choices**, not output deltas.
The test does not modify analytic integration, winding or edge lists
used to evaluate a paint.
