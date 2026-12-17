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

## Result

**The main phase dependency was the tile cut, not the boundary-only
contact.** At f51 in W-illus-flat, 1080p, one class changed before
the cut on a horizontal +1 translation. After the cut, 2,532 changed.
Expanded closed binning, half-open contact and open contact still changed
2,531 each. For the +4 shift the same counts are 7,477 / 7,476 / 7,450 /
7,424. W-math at the same position had no changes under these shifts.
At +16,+16 all compared classifications returned to their original state.

Private `2c1afb3fc`, runner argument `cut`, GCC 11.4 (first TU had
a type collision, renamed before measurement). In the hidden-rectangle
witness the flags changed from 0 to 15: all four tile-based classifiers
switched from simple to complex. The open pixel-cut classifier stayed
simple. It is invariant by construction because the test translates
already-snapped segments and the compared pixels together and computes
open intersections once in local coordinates.

This is **not a free policy change**. At parallax phase zero the pixel
policy would classify 112,575 pixels as complex instead of 144,560.
With the original tile cut, open contact alone would change just 22
decisions. The alternatives have different work profiles:

* 683,666 original vs 683,751 expanded segment-tile incidences. Merely
  expanding the bins isn't enough to make the output independent of them.
* The diagnostic's pixel support test visited 168,034 opaque centre-ray
  crossings and found 6,918,396 covered draw-pixels, vs 10,740 tile
  crossings and 27,072 covered draw-tiles at phase zero. Those are not
  minimum costs: the existing predicate for uniform cells could supply
  the information. An implementation still must propagate the cut to
  every eligibility decision before selecting the analytic path.
* Alternatives that choose to count even fully hidden geometry must
  carry the needed evidence across the tile cut. Removing all early
  cuts instead would raise complexity to around 202,724 pixels here.

Raw counts. Contacts: closed/half/open. Bins: original/expanded.
Post: G2/expanded/half/open with their tile cuts. Pixel: closed/half/open
above the new pixel cut. Phase: differences vs the same arm at (0,0)
for those four tile arms, then open pixel cut. Original counts include
all binned tiles in the diagnostic viewport (it grows to accommodate
each positive translation), while class differences always compare
corresponding pixels of the same-size crop.

```
hidden flags=0/15
math contacts=21752/21717/21682 centerCross=6854 centerFill=19129 centersCut=12320
math shift=0,0 bins=6940/6940 tileCross=444 tileFill=68 pre=1582 post=1582/1582/1582/1582 pixel=1571/1571/1571 vsG2=0/0/0/11 extraPixelCut=11 phase=0/0/0/0/0
math shift=1,0 bins=6948/6948 tileCross=444 tileFill=70 pre=1582 post=1582/1582/1582/1582 pixel=1571/1571/1571 vsG2=0/0/0/11 extraPixelCut=11 phase=0/0/0/0/0
math shift=4,0 bins=6952/6952 tileCross=444 tileFill=49 pre=1582 post=1582/1582/1582/1582 pixel=1571/1571/1571 vsG2=0/0/0/11 extraPixelCut=11 phase=0/0/0/0/0
math shift=0,1 bins=6912/6912 tileCross=416 tileFill=75 pre=1582 post=1582/1582/1582/1582 pixel=1571/1571/1571 vsG2=0/0/0/11 extraPixelCut=11 phase=0/0/0/0/0
math shift=7,9 bins=6980/6982 tileCross=478 tileFill=46 pre=1582 post=1582/1582/1582/1582 pixel=1571/1571/1571 vsG2=0/0/0/11 extraPixelCut=11 phase=0/0/0/0/0
math shift=16,16 bins=6940/6940 tileCross=444 tileFill=68 pre=1582 post=1582/1582/1582/1582 pixel=1571/1571/1571 vsG2=0/0/0/11 extraPixelCut=11 phase=0/0/0/0/0
parallax contacts=1783641/1781718/1779797 centerCross=168034 centerFill=6918396 centersCut=6760374
parallax shift=0,0 bins=683666/683751 tileCross=10740 tileFill=27072 pre=202723 post=144560/144561/144554/144538 pixel=112583/112579/112575 vsG2=1/6/22/31985 extraPixelCut=31963 phase=0/0/0/0/0
parallax shift=1,0 bins=685884/685964 tileCross=10740 tileFill=27248 pre=202724 post=144548/144548/144541/144525 pixel=112583/112579/112575 vsG2=0/7/23/31973 extraPixelCut=31950 phase=2532/2531/2531/2531/0
parallax shift=4,0 bins=686920/686999 tileCross=10740 tileFill=27368 pre=202724 post=144941/144941/144908/144866 pixel=112583/112579/112575 vsG2=0/33/75/32366 extraPixelCut=32291 phase=7477/7476/7450/7424/0
parallax shift=0,1 bins=683123/683187 tileCross=10584 tileFill=27035 pre=202723 post=144367/144368/144361/144346 pixel=112583/112579/112575 vsG2=1/6/21/31792 extraPixelCut=31771 phase=2917/2917/2917/2916/0
parallax shift=7,9 bins=687938/688005 tileCross=10522 tileFill=27653 pre=202723 post=145235/145236/145229/145213 pixel=112583/112579/112575 vsG2=1/6/22/32660 extraPixelCut=32638 phase=14421/14419/14419/14419/0
parallax shift=16,16 bins=689144/689232 tileCross=10746 tileFill=27384 pre=202723 post=144560/144561/144554/144538 pixel=112583/112579/112575 vsG2=1/6/22/31985 extraPixelCut=31963 phase=0/0/0/0/0
```
