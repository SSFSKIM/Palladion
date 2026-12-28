# The liquid study (P3)

What was tried for [liquids](../specs/2026-12-27-liquids.md) before anything goes to the card. The program is `2026-12-27-liquid-study/src/liq.cpp`: one liquid on a dense grid, on the processor. All of it at cells of 5 mm, one litre in a round vessel of 12 cm, eight particles a cell; "slopes" is the root mean square of the surface's slope, in radians, where .01 is seen in a mirror. One run each.

## First day, 2026-12-27

**A vessel that stands.** Gravity isn't given to the speeds but to the pressure at the surface, as `density * g * height`, so a level surface makes no speed at all.

| | slopes after 1.4 s | litres, of .998 |
|---|---|---|
| walls of 20 mm, the surface kept, no correction by particles | .0000 | .997 |
| the same, corrected where particles lie further off than .35 of a cell | .0001 | .996 |
| walls of **3 mm**, the surface kept, no correction | .175 | 3.29 |

So the surface that is kept is as still as was hoped, and all that fails there is a wall thinner than a cell: whatever is mixed between places of the grid takes from both sides of it (the surface, speeds carried on, the way back along the flow), and liquid grows on the outside. Closing the faces between two cells was not enough.

**A vessel that tips by 20 degrees and back,** walls of 20 mm, after 4.2 s:

| | slopes | litres drawn |
|---|---|---|
| kept, no correction | .025 | .987 |
| kept, corrected by particles | .082 | .61 |
| made anew from the particles in each step | .28 | .008 |

- Made anew it is out: at rest it already has slopes of .04 to .07, and its volume is gone. *Not known yet:* how much of that is this program's own fault with its particles, below, and not the method's.
- **The particles are wrong here, not the kept surface.** They clump and some go at 1 m/s and more in water that is nearly still; the correction then carries that into the surface. To be found first.
- Kept alone it loses 1.2 % in the two tips, and its slopes stay at .025 once it stands again, where they should die away. Waves shorter than two cells of the pressure's grid are not seen by it and nothing damps them.
- The density's solve didn't come to an end (200 rounds) while tipped: probably pockets with walls all round, for which it has no answer. They must be found and left out.

An adviser's read of the design, the same day, points the same way: walls and which places are connected come first, before pressure and surface; no steady pull of the surface to the particles; volume held by a budget for each pool; honey by pressure and drag in one solve (Larionov and others, 2017).

## The same day: walls thinner than a cell

**Every fault of the first day came from the walls.** What ended them, all of it together (`liq.cpp` as it is now; the card's kernels `shaders/sim/liquid_*.slang` do the same):

- *A place stands for one side.* A place of any grid (surface, faces, cells) stands for itself, or where it lies in a wall for the nearest place outside. Two places are joined where no wall is between what they stand for. Nothing mixes places that aren't joined to the one it asks for: particles to faces and back, speeds carried on, distances, the skin by particles, the counting of density.
- *What is left of the eight is fitted, not only weighed.* A plane through those that are seen, so what changes evenly (a level surface, a turning flow) stays exact beside a wall; no further beyond them than half of what they differ by.
- *Ways are gone along with the wall.* From a place at one part of the step it is first carried as the nearest wall carries it, which is surely on its own side; from there its way goes to where the liquid takes it, up to a wall and then along it. The same backwards for the surface.
- *A place whose particles are out of the surface flies by itself*, and takes no speed from the grid until it is dense enough to be liquid again (.35 of full) or meets the surface. The surface is taken away where no particle is left. Each pool's surface goes outwards or inwards, at most .02 of a cell a step, until it holds what its particles are.

| walls of 3 mm, cells of 5 mm, 1 litre | slopes | litres | particles that ran off |
|---|---|---|---|
| upright, 1.5 s | .0000 | .997 | none, at rest to 1e-12 J |
| tipped by 20 degrees and back, 7 s | .006 to .035: the slow sloshing of the whole, some 1 mm | .998 | none at 1 m/s any more; the density's solve ends in 6 rounds |

A jug that pours through a gutter: a stream, a sheet over the lip, drops; 1.0 l until it leaves the jug, .995 with the drops while it falls.

On the card (first on the software driver) it does the same: .0004 to .0012 at rest with the vessel as a mesh.

## On the card, 2026-12-27 and 28

**Two solves that never ended** were one fault: a cell with walls all round was asked something and had nobody to press on. Asked nothing, the solve of density takes 8 to 10 rounds from the first spill on (it had run to its limit of 200).

**Tension** (the curvature of the kept surface, as pressure at the surface in the same solve; with walls, the distance goes on into them at the angle in which the liquid wets them). A long drop of 2 cm radius that nothing pulls swings through a ball's shape and back in .75 s; Lord Rayleigh has .736. Steps are held to .4 of the time in which a ripple goes a cell: 5 ms at 2.5 mm, 1.3 ms at 1 mm. It is what turned needles and grain into sheets and drops.

**Drag** (a variational solve on the faces after Batty and Bridson, 2008, conjugate gradients prepared by the diagonal; for thick liquids in three turns with the pressure, each asked what the other left). The same drop at .05 Pa s swings .76 to .85 as far at its half turn as the thin one, by cell; Lamb has .79. Pressure and drag one after the other alone let no rope of honey stand.

**Films thinner than a cell** have no pressure of their own and once stood still where they were, as nothing told them to fall. Now they go by their weight, are held back by 3 nu / t^2 of the wall they lie on (t: how thick they are), and their rims are drawn in by what more surface costs. Where a resolved surface ends at a wall it holds on there, by .3 of its tension: without that, beads on a level table slid about for ever.

**What is let go:** what comes further than 3 m, or twice as far as all that it fills and goes round is wide, beyond the box of those.

## A jug into a glass, on the card, 2026-12-28

**Making the kernels** took 105 s on an L4. Each question about walls (nearest skin, way out, is a wall between) had been copied into every place that asks it. Asked at one place in a loop, the kernels are 5 to 8 times smaller, and made beside each other the slowest takes 1.7 s.

**The pour at 5 mm to 3.5 s,** 578 steps, 6000 to 7200 bricks, every dispatch by itself on an L4:

| | s in all | ms a dispatch |
|---|---|---|
| the surface brought to its particles | 35.5 | 60: each place looked for its particles |
| the solves (relax 8.1, down 4.0, sums 1.5, apply 1.0, bottom 1.0, to coarser .5) | 16.1 | .1 |
| the surface carried | 4.6 | 7.9 |
| rows of the solve | 1.9 | 1.6 |
| particles moved | 1.7 | 3.0 |
| particles to faces | 1.2 | 1.0 |
| all | 68.4 | |

The first has since been turned round: each particle writes to the places about it, in group memory. The solve (conjugate gradients with one sum a round, a block smoother in group memory, one group of 512 for the coarsest level) had already gone from 9 or 10 rounds to 7 or 8 with half the dispatches.

**What a jug and a glass brought to light:**

- *A particle in a wedge*, between the foot of the glass and the table, is put out of one wall into the other, and the way it was put, over the step, had been taken for speed. It grew until the step's length broke down. What a wall puts out is no speed: a particle leaves a wall with no more than it came with and the wall's own.
- *The first moment* had a surface that ended at the glass, all later ones go .1 cell into it: ragged streaks at t = 0 only.
- *Glass and water with the same place for a skin* give no clean picture whatever the mesh. The water goes a little into the glass and gives way to it: the glass's own skin is the one between the two (in both renderers, `docs/doperpowers/specs/2026-12-24-3d-light-definition.md`).
- *A hollow narrower than some cells* had no seed of the grid inside. The seed is the nearest grid place that is seen from the hollow.

**Why the pour broke down at 2.6 to 3.2 s,** found by printing the grid about the fastest particle whenever that got 1.4 times as fast: under the foot of the glass, where the gap to the table goes to nothing, two particles got 1.45 times as fast in every step, whatever the step's length. Two loops fed them, each through what particles and faces give each other:

- *Asked beyond the places that are seen,* a plane fitted through them may say half as much again as any of them. Right for a distance; for a speed, which goes back to the same places in the next step, it is growth. So no speed that is asked is faster than the fastest it is made of, nor by its slopes at any place it is given back to.
- *Through a slit* the pressure rightly sends the liquid many times as fast as beside it. Particles there took that speed and brought it to the wide faces, and the next solve sent more through the slit. Now a face that a wall takes a part of says how fast its liquid goes times the part that is open, and for the rest what is about it, along the wall; and in both it counts for as much as it is open.

`AGapThatGoesToNothingMakesNoJets` holds it: a block of water that falls apart round such a foot, 1.0 m/s at most.

The whole pour, 5.2 s of film with its pictures at 1280x720, takes 54 s on an L4 at 4 mm, which it shared with other work: steps are no longer cut short by what isn't there.

**Drops that fly together** were drawn as rubble: each now is drawn nearer to the middle of those about it, so a sheet of them is a sheet (after Yu and Turk, 2013, the part of it that moves the places).

## Honey, on the card, 2026-12-28

A jar of honey is tipped 14 cm above a cake on a plate, cells of 2 mm, 223 pictures; the falling thread's speed holds a step to about an eleventh of a picture. Each picture was dear in the solves of drag:

| of 66 steps late in the film, every dispatch by itself | ms |
|---|---|
| drag: its rows applied | 1713 |
| pressure and drag in turns: sums and steps | 1444 |
| pressure's smoother | 1386 |
| what each particle meets (walls that it hangs together with) | 1300, 20 a step |
| to coarser levels | 694 |
| rows | 538 |
| particles moved | 435 |

What made it faster, all of it together 1.5 times late in the film (9 pictures in 10.4 s against 6, on a card that others kept busy, so to be taken again on a quiet one):

- *Drag is prepared brick by brick:* each solves its own faces alone, in group memory, 11 half sweeps over six colours. The diagonal alone took several times the rounds.
- *Inner turns stop roughly.* Of the three turns of pressure and drag only the last has to be right; those before stop at 10 times its tolerance (drag) and 100 times (pressure).
- *The coarse rows are made once a step,* not in each turn, and the number of rounds is guessed for each turn from the same turn a step before.
- *What hangs together with a particle* is one flood over a block of 64-bit words, and is asked only where a wall is nearer than the particle's reach.

*Open:* thick liquids could go further than 3 cells a step, as nothing in them changes quickly; it would save about two fifths more.

**A group has at most 256 threads and 32 KB** on the Macs we mean to run on. Every kernel of the liquid now keeps to it: those without group memory do an eighth of a brick, those with it two places a thread. No slower on an L4 that could be told.

**Drops that fly alone** were all of one size, which reads as beads. Each is given a number as it comes free, and is drawn between .55 and 1.43 of the mean radius by it.

## What floats, and what comes out of a tap, 2026-12-28

On the processor's driver, cells of 1 cm:

- *A block of half its weight* in a can 24 cm wide, let go a millimetre high, bobs by 1.3 mm about 12.00 cm, where the surface is, and doesn't lean. From 6 mm high it is still bobbing by 4 after a second: in a can its waves come back.
- *A ball a tenth as heavy as water* goes up at 13.2 m/s², where a wide sea would let it at 14.7 (.9 g over .1 + .5) and a solver that doesn't know that the water must give way at 87. A can of four times its width holds it back a little more than a sea.
- *A ball of glass* lies on the bottom, 25.0 mm for a radius of 25. Stopped after every few pieces and gone on with, all are the same bytes.

**A sheet thinner than a cell took in all that came.** A tap of 1 cm radius runs into a tub 18 cm wide, half a litre in half a second: at the end .003 litres were drawn, with all its particles in a layer 2 mm thick on the floor. A stream that lands spreads thinner than a cell; no cell's middle lies in such a sheet, so no cell of it was liquid, nothing was solved there, and what came to it had no reason to rise. What a pool lacks is given at its surface, and it had none in sight. So a cell is liquid by its particles too: with a quarter more in it than goes into what walls leave of it. Then .529 litres are drawn of .503. The same must have thinned every puddle on a flat floor.

## Next

1. Cells of 2.5 and 1.25 mm on a card; the coils of honey against their known width.
2. A pool shut in with no surface; a budget where a thin stream hangs together with a large pool.
