# N4 follow-up: small display marks no longer vanish

**Decision (advisor, 2026-12-22):** card support is the default. The opt-in `.plane` group of
`4118aca73`–`c62f2e87b` is gone, with its second set of pipelines. The render epoch holds the
engine build, so no implementation id changes.

## The fault and the change

A display card's coverage filter sees a whole pixel, but a fragment runs only where a sample
enters the quad that `prepare.cpp` pads in path coordinates. That padding is capped at half the
longer path dimension, so a mark under about a pixel can lose lanes or vanish, and the same
square written in another basis gets a different mask.

`cover_cards` (`cpp/render/view3d/src/prepare.cpp`, bounds in `card.cpp`) runs once per frame
after Tier 1's records are complete:

1. **One test per card and step.** If the ordinary padding of all its marks absorbs the largest
   displacement the filter needs anywhere on the card, the card keeps its glyphs to the byte.
2. **Otherwise one box per mark, for all steps.** The quad does not depend on the step: the card
   moves through its matrix. Bound the path's controls in the card's plane once, take the largest
   displacement over the steps, round outward. A turned or sheared mark is bounded in its path's
   axes too: it keeps its own quad where that has room, else takes the smaller of the two boxes, so
   a long line never grows to the size of the viewport.
3. **Upload is untouched.** Every step copies the same prepared glyphs, as before the fix.

Lit cards interpolate world position and read the path transform's handedness, so they keep their
glyphs: **a small mark on a lit card can still lose support.** So can one whose view, at any step,
has a horizon within reach, or whose expanded corners would cross a depth plane or lose the
1/8-pixel slack in the vertex stage's float arithmetic. The opt-in version decided this per step;
with one box, a mark that fails at one step now stays ordinary at all of them.

## The bound

F is the inverse projection from centred pixels to the plane, with affine denominator h of
gradient g. The filter point F(p) + DF(p)t, |t|∞ ≤ 1/2, equals F(p + t h(p)/(h(p) − g·t)). For
m = min h on the viewport and a = ‖g‖₁/2 require m > a: the screen displacement is at most
m/(2(m−a)), plus 3/8 for the furthest lane and 1/8 of slack. For u = F(q) with clip W,
F(q+v) = (u + W A v)/(1 + W g·v), A the numerator slopes. Subtract each edge before bounding. The
pad is convex in the edge and grows with W, so the bound on a card's whole region covers each
mark in it. This is a geometric enclosure, not a proof about fragment arithmetic.

## Evidence

**CPU, release.** The five bases of #612 get mask 15 (Tier 1's padding: 0, 9, 6, 15, 6) in a
2.34375-pixel box. All 42 of W-3d's labels keep their exact bytes at frames 317 and 321, as do
marks 8 pixels wide, turned and tilted. A property test projects points around 1,800 random
marks at two steps and checks that every one within 7/8 pixel of ink is inside the quad; it fails
with a smaller radius and with a more lenient card test. Trace covers the graph and the control.

**L4, the opt-in version at `69d4eea4f`** (run `20261222-005024-advisor-635-gate-69d4eea-44195`):
2,304 cards of 16 marks 11/32 pixel wide, 8 steps, 3840×2160. GPU +1.4 to +1.9 ms in about 370.
Upload 21 → 87–90 ms of CPU, because it bounded each mark again at every step. The second group's
pipelines took 0.54 ms to warm. This version removes both; its own times are in the
[cost ledger](../2026-12-22-view3d-card-cost.md).

**Cards read as pictures** (the 50th landing, off by default) have no glyphs, so this pass does not meet
them. Display cards that lean, that move or that the 2D front passes refuse are still drawn from their
paths, and are what it is for; lit cards are too, and keep the fault. It also heeds the depth that the
order among cards gives them.

**A card that changes its size a lot in one shutter**, as one that grows out of nothing. One box for all
steps would take its padding from the step at which the card is smallest: 6,000 px around a 13-px letter
where the scale runs from 1e-4 to 0.3. A step that asks for more than 4 times the least displacement of any
step is therefore left out of the box, and may lose samples as before; it shows the mark at about a quarter of
its size or less in some direction. A step with a scale of zero is skipped. In perspective a card that turns
through edge-on brings its horizon into the frame, and keeps its ordinary quads at all steps.

Left as they are, each rare and no worse than the ordinary quads: steps narrow along different axes can all be
left out (a fast spin of a card seen at a grazing angle); a step at which the mark is already out of the frame
still counts as the largest; and with the horizon within a thousandth of a degree of the guard, a small mark's
quad reaches tens of pixels.
