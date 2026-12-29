# Wakes, rings and splashes in a sea

The design of step 6 of [liquids](2026-12-27-liquids.md), by `P3-simulation`, 2026-12-28. For reading by `C5-water` (whose tiles, foam and material this
adds to), `C3-Manim-Advisor` (words), `C5-cinematic-3d` (who asked for it). Status: **steps 1 to 3 are written** (`python/palladion/water/wakes.slang`, `cpp/sim/src/liquid`, `shaders/sim/liquid_sea.slang`, `sim::LiquidSea`), and of step 4 the drops; how the splash is built is under [The splash, as it is being built](#the-splash-as-it-is-being-built).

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
- **What stands still makes none.** At rest nothing is lifted, so the hollow under a hull that lies there never shows. What drifts and
  is never moved otherwise goes with the water, so nothing goes past it: it isn't summed at all, and such a sea keeps its plain program and makes no tiles (`riding.goers`).
- **No state.** Where the body was so long ago is `X.ago(place, seconds)`: any frame alone, whatever moves the body: a key, a formula, `float_on`, a bake.
- **How long it lasts:** short waves are stilled sooner, `T(k)`; so the tile is as long as the wake can be seen, and holds two sizes where the body is small
  against its way (as the sea's own tiles do).

It is one more tile of the sea's, whose middle goes with the body: how far water is moved, its slopes, how much it is squeezed, laid over the others with a
soft rim. So it is lit, mirrored, seen as roughness from afar and *breaks into foam by the sea's own rule*, with nothing told apart.

**White water** is no wave: a second field over the same tile says how much of it there still is at each place and how young it is. A hull and its screw leave a band behind the stern, that widens as
it stirs on; the crest that stands off the bow breaks for as long as it is steep and leaves lace beside the hull; what falls in or comes up leaves a round patch. The sea's foam takes from it how much there is. It lies in the
places at rest, so it rides on the waves and its lace is the sea's, and it lies in patches as large as what stirred the water, between which it goes first.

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

## The splash, as it is being built

*The solver.* A box of whole cells goes along with the thing (`LiquidSeaAt.at`).
- Two cells at its sides and at its bottom are the sea's anew in every step: surface, speeds, particles. Each particle lies anywhere in its eighth of a cell, elsewhere in every step: at the same places
  again and again, a slow flow brings none over at all, and a wave lost two fifths of its height in a second.
- Inwards from there a rim (.16 of the box) is drawn towards the sea, by the square of how near the side is.
- The pressure beyond the box is the sea's (Gerstner's: along each layer of water at rest it is even) and of the rest what a splash's pressure is in water without an end: it dies away by the square
  of the distance and more, so 2.5 / (distance to the middle) of it goes by a metre. No wall anywhere, and no surface held at a pressure: either sends the splash back.
- What the sea does under each second cell at eight depths is summed from its strongest waves once a step.
- A hull that is open above begins dry inside: water stands where it comes to under the level.
- What is drawn is a mesh without sides and bottom, cut in the middle of the rim (`seen0`, `seen1`), and a sheet of heights over the cells of the box that comes round as the box goes
  (a cell lies by its number in the scene, modulo the box), so that two moments of it can be mixed.

*The picture.* The sea's own sheet goes over into what was worked out, not the other way: between the box's side and the mesh's rim its height goes from the formula's, wake and all, to that sheet's; beneath
the mesh it sinks. So the two surfaces are one at the rim without the mesh having to know the sea, and the wake that ends in the solver's rim goes on as the formula's.
The mesh wears the sea's material: the water at a place is the one that is at rest where `x = rest + moved(rest)`; its normal is the mesh's with those waves added that are too short for the solver's cells
(as `shaped` seas have it).

*What is thin is clear.* A sea is dark because it is deep; a crown, a jet and drops are clear water, and drawn as dark as the sea they looked like plastic. So the run gives two bodies. Of each cell it is
known what share of all about it is water, by one bell that reaches sixteen cells to each side, taken along z, x and y: a half where a calm surface goes through it, a quarter in a sheet four cells thick. Many rounds of a short sum came to
the same in still water and lost at every brick that isn't there, so that what was beside a hole in the bricks looked thin. Where it is little
the surface sinks by up to six cells: what is thin is gone, what is thick has a round top instead, and that body wears the sea's material. The surface itself is drawn a second time where it has sunk, as clear water that bends
what is seen through it. The two are one where nothing is thin, so a jet rises clear out of dark water and nobody sees where the one ends. With a bell of two cells a crate's sheets, a hand's breadth thick, stayed as dark as the deep.

*Drops.* A particle that flies alone stands for an eighth of a cell, and water holds together in drops up to some 6 mm across. So where the cells are longer than a centimetre it is drawn as up to eight, of one mass together, each smaller than the one before, that
part from it as it flies.

*Foam* is a second sheet over the same cells, a part of the run's state: it goes with the surface's speed, is born where drops fall back and where the surface is torn or drawn together, and goes within seconds. The sheet's material and the
mesh's both read it by their place, and the band of `wakes.slang` takes over in the rim.

*The words.* `P.Liquid(sea, touches=[ball], finest=.015)`: the vessel is the sea. Its box is laid about what it touches, where that comes to the water; `around=` and `size=` say it otherwise. What is loose in a `P.Loose` floats in it.

*In the package.* `LiquidSolver.sea: LiquidSea {level, depth, high, wide, waves (six numbers each), lots (how many waves each), of (Trackers: the box's middle x, y; how far the sea has gone as a whole x, y;
then of each lot its amount and its seconds), top (the SampledField that it gives: over each cell how high the water stands, how much foam covers it, how young that is)}`. Its run gives three things: the dark body, that field, the clear one.

*Speed.* The run's solver stays on the card between the slices in which a bake is worked out, and its states are kept by what they cost. A sea's sheet has three programs over the same functions, chosen as the
film is built: `Water` for one that nothing goes through, `Stirred` with the waves of things, `Worked` with parts that are worked out as well; the skin of a part has one more, `Splash`.
What is in a sea is a constant of its program and no number that it asks: a card keeps registers for all that
a program could do. One program for all, and tiles for a boat that only drifts, had made `open_sea`'s first answers 2.5 times as dear (8.9 to 22 ms at 1080p, an L40S), and its tables 5 ms.

*More than eight things* in one sea: the eight largest make waves, and the script is told so.

*What a wake is not made of.* A tile has a wave only while its group is in it, and that window opens and shuts as time goes on. It weighs what each piece of the way lifts and is no part of what is lifted: with the two in one derivative a
hull that lay still made waves.

*What a loose thing leaves.* Where it goes is known after its run alone. So the field that holds how it went (`Followed`) is worked out a second time, by the build, once the run's rows are there (`ir::follow_runs`); up to then it lies where it begins.

## Left, in this order

1. **What is seen through clear water loses the sea's own look:** a crown or a sheet of spray in front of the sea is nearly black, where the sea beside it mirrors the sky. It isn't the splash's: a pane or a ball of `clear=` before any `P.Sea` shows it, and with the sea's shader taken off it is gone. Clear solids know of a surface that wears a package's shader only its plain colour (`shaders/view3d/met.slang`); of a place that the view shows they could take what it shows there. C12's, found on 2026-12-28.
2. Finer spray: drops smaller than a cell that are born where the surface is torn, as points of their own; and of one cell only a narrow band by particles, the deep by the grid alone.
3. A hull that is open above takes in water at high speed; what lies dry in it is known as it begins.
4. The wakes of `P.Copies` of a thing that floats haven't been looked at. More than eight things: a field that adds sources in place.
5. A part of a sea that fades, and one under a sea with `shape_by=`.
6. A camera that is led by a loose thing and looks straight down has its picture's upright from where that began (`Upright` is made before the runs, as `Followed` was).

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
