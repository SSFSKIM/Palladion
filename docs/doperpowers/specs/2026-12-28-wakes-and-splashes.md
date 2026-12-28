# Wakes, rings and splashes in a sea

The design of step 6 of [liquids](2026-12-27-liquids.md), by `P3-simulation`, 2026-12-28. For reading by `C5-water` (whose tiles, foam and material this
adds to), `C3-Manim-Advisor` (words), `C5-cinematic-3d` (who asked for it). Status: **designed, nothing built.**

## What it is for

Whatever goes through a `P.Sea`, falls into it or comes up out of it leaves the water as it was. A boat has no wake, a whale no splash, a duck no ring; so
every shot with something afloat says at once that the water is a picture behind it. What a viewer looks for:

1. **The V behind a boat,** at its right angle whatever the speed, of crests that stand to it, with short feathered waves on its arms; curved where the boat
   has turned; longer as it goes faster.
2. **White water:** at the bow, beside the hull, and the band behind the stern that stays, thins into lace and rides on the swell.
3. **Rings** from what falls, rises or bobs, that spread with the long waves ahead.
4. **The splash itself,** close: a crown, a jet, sheets off a bow in heavy sea, water that runs off what comes up.
5. All of it from a duck to a tanker, and in calm as in storm.

The first three are waves that hardly know of each other: they have an exact answer. Only the fourth is a liquid.

## First: waves that things make, as a formula

A body that lies in water holds away as much as it weighs. As it moves, that goes from here to there: at each moment water is lifted before it and let go
behind it. Each such lift runs out as rings, every length at its own speed. Their sum over the way that the body has come *is* its wake: the angle, the
feathers, the turns and the rings of what falls are one law, and nothing is simulated.

For a lattice of waves `k` with the speed `w(k)` of the sea's own, a body whose shape under water is `S(k)`, which was at `X(s)` and lay `d(s)` deep:

    c(k, t) = integral over s < t of  cos(w (t - s)) exp(-(t - s) / T(k))  d/ds [ d(s) S(k, heading) exp(-i k.X(s)) ]

- **Exact between marks.** The way is cut into pieces in which the body goes evenly; over each piece the integral has a closed form, so a piece may be half a
  second long and hold a hundred of a small wave's lengths. 100 pieces over 512 x 512 waves are 26 million short sums in a frame: a millisecond of an L4.
- **What stands still makes none.** At rest nothing is lifted, so the hollow under a hull that lies there never shows.
- **No state.** Where the body was so long ago is `X.ago(place, seconds)`: any frame alone, whatever moves the body: a key, a formula, `float_on`, a bake.
- **How long it lasts:** short waves are stilled sooner, `T(k)`; so the tile is as long as the wake can be seen, and holds two sizes where the body is small
  against its way (as the sea's own tiles do).

It is one more tile of the sea's, whose middle goes with the body: how far water is moved, its slopes, how much it is squeezed, laid over the others with a
soft rim. So it is lit, mirrored, seen as roughness from afar and *breaks into foam by the sea's own rule*, with nothing told apart.

**The band behind it** is foam that a hull and its screw leave, and no wave: a second field over the same tile says how long ago and how near the hull passed
each place, and the sea's foam takes from it how much there still is. It lies in the places at rest, so it rides on the waves and its lace is the sea's.

**What a script says.** Nothing: what floats on a sea by `float_on` makes a wake by its own length, beam and depth, as it has a shadow. `wake=0` has none, `wake=2`
twice as high. What doesn't float but goes in or through says it: `sea.feels(whale)`.

**What `C5-water` measured and asks** (2026-12-28; the work begins from its `c5/water-faster`):

- *Nothing comes round.* The tile repeats, so of each wave only the time counts in which its group goes half a tile, `t - s < (L / 2) / cg(k)`, with a soft end.
- *Foam's past.* The sea's 16 past moments are cheap for ready spectra and not for these sums, so a wake foams by its squeeze now, `xx + yy`, which is added to the
  sea's one number, and by the band, which knows how long ago the hull was there.
- *Cost of a tile more:* .3 ms for its transform, twice with motion blur, .15 to .4 ms in the material; left out where a pixel is wider than a fifth of the tile. The
  shader names each tile that it reads: a loop over them by number costs .5 to 1.5 ms.
- *No circle:* what floats rides the sea's own waves and no wakes, its own or another's; the guide says so.
- The sheet's points follow the picture, so short feathers are seen by the slopes alone.

*Which general thing this adds:* waves of any medium from any source that moves, summed exactly over its way. A plate that is struck at a place that wanders, the
ring of a drop, a boat on a canal seen from above in a diagram, sound's cone behind a jet: the same maker with another `w(k)`.

*Where its structure caps a film:* small waves only, so nothing overturns, and it goes through walls and shores; a dozen bodies near one another share a tile, and a
hundred ask for a field that adds sources in place rather than waves.

## Then: the splash

The liquid's own solver in a region that goes with the thing, whose rim *is* the sea: at the rim's cells speed and height are those of the sea's formula
(its strongest waves and the wake, as `sea.point_at` has them), and within a few cells inwards what the solver has is drawn towards them, so waves come in and
what the splash sends out leaves without an echo. What it takes:

- the region's bottom is no wall: the pressure of the water below;
- the sheet is not drawn where the region is, and the region's mesh ends in the sheet's own height; both wear the sea's material, which reads the same places at rest;
- what is thinner than a cell and flies: spray, that is born where the surface is torn, falls back as foam. Points with a size and a speed, drawn as such.

It is a bake as every liquid's, seconds long and metres wide, for the shots that are near. The far view has the first part alone, and the two agree at the
rim since the first is what the second tends to where it is calm.

## Judged by

- *The angle:* 19.5 degrees to each side at any speed where the body is short against its waves, narrower where it isn't (Rabaud and Moisy, 2013).
- *A stone's rings* in deep water: a crest's place against the exact integral (Cauchy and Poisson).
- *Films:* a rowing boat across a calm lake from above and from the bank; a trawler in a fresh wind; a duck that turns; a ball thrown in. Beside footage.
- *Scenes it wasn't built for:* a flat map's ship, a painted sea.
- *Speed:* under a millisecond for a boat, at 1080p on an L4.

## Steps

| | What |
|---|---|
| 1 | The maker and its tile in the sheet's formula and material; the angle's and the ring's tests |
| 2 | The band of foam; `float_on` that says it; `sea.feels` |
| 3 | The region in the sea: its rim, its bottom, the hole in the sheet |
| 4 | Spray |
