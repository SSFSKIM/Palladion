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

## Next, in this order

1. Which places are connected: of each place near a thin wall, on which side it is; every mixing, carrying on and way back asks that. Test: 3 mm walls as still as 20 mm ones; none through.
2. Why particles speed up and clump in the vessel that tips.
3. Pockets without a surface in both solves.
4. A budget of volume for each pool; what damps the ripples that the pressure doesn't see.
5. Then the jug, the gutter, the glass and the ball.
