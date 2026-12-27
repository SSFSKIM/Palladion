# How stiff bodies are worked out: the study

For [the plan of stiff bodies](../plans/2026-12-26-p3-stiff-bodies.md). By `P3-simulation`, 2026-12-27. The program is beside this page in `2026-12-27-stiff-study/src/` (one file for processors, with a small picture maker; `g++ -O3 -std=c++20 -fopenmp stiff.cpp`). **Status: the cloth's way is chosen; the solver on the card comes next.**

## The choice

**Explicit small steps, as cloth is worked out.** Every scene of the plan that the program has stands, tumbles and comes to rest by it, at any weight tried, without an order of contacts, a system solved, or a hull in place of a shape. The two rivals that the plan names were not built: nothing was found that they would be needed for.

## The method

*A body's skin is balls and rods.* From a body's mesh come balls of radius r (2 % of its size or so, less than half of its thinnest wall) that lie inside of the skin and touch it: one at each corner, some along each edge and over the faces; and rods between neighbours along an edge. What they are held against is the other body's **distance to its skin**. Since balls lie inside of their own skin, their middles stay outside of the other's, where nearest places are unambiguous; the edges of things act as if rounded by r. Both of two bodies are asked, each one's balls and rods against the other's skin.

*Rods are needed.* Without them two thin edges that cross pass between the balls, and a ball then finds itself deep inside. A rod keeps the place where it comes nearest, and in each step moves it once: to what of the rod is nearest to what is nearest to it now.

*The push hangs on where things are and on nothing else.* For a ball that is u radii deep: base x r x g x (e^(u/g) - 1), g = .1. Its stiffness grows with the load it carries, so a load of any weight stands: a tower under a weight of a hundred blocks buckles with plain springs, and stands with this. The base is (3000 a second) squared times the two bodies' joint mass, shared over the balls and rods of the body (6 / their number: about as many as a side has). **What a push must never hang on**: how many others push at the moment, or how long the step is. Both were tried, and both make towers sway and hop, as energy comes out of nothing each time that number changes.

*What is lost* is in proportion to the stiffness, with the swing's own rate, which is the sum over a body's pushes in the last step. A knock keeps the share of its speed that the stuff says (bounce .2, .8, near 1 are what they say); within 10 ms the loss goes back to what lets things lie still.

*Rubbing* is a spring from where a ball took hold, up to the friction's limit; past it the hold follows. On a slope of 15 degrees with friction .5 a block settles by .003 mm and then stays; on one of 30 it gathers .658 m/s2, and Coulomb says .657. A body may have a little against rolling and turning on the spot.

*Steps.* A period is 1/600 s. A small step is as long as the stiffest swing of the moment allows (its rate squared x step squared <= 1); if one in the period was too long the period is left off at once and done again with steps half as long, and after 12 easy periods they are longer again. **Who can touch whom** is asked once a period, by how far each body may go meanwhile; if one went further, as one that is hit does, the period is done again with those looked for anew. Nothing that could touch is left out.

## What was seen

| Scene | |
|---|---|
| tower of 20 wooden blocks | sinks .3 mm in all and is still after a second; then it moves by a hundredth of a millimetre a second, and less and less |
| the same under a block of 100 times the weight | stands; swings by a millimetre and quiets down |
| the tower hit by a ball | the part above the hit stays behind and drops, that below leans over and falls block by block |
| wall of 262 bricks, a ball of 120 kg at 9 m/s | a hole; bricks above it fall as a chain, then a stepped arch stays, as masonry does |
| 300 coins, rings and nuts dropped on a table | rings lie over nuts, coins slide off each other, nuts roll away on their edge; a heap at rest after two seconds |
| 162 beads into a cup, six rings onto a peg | fill the cup, some jump out and roll on; rings catch on the peg, tilt, and settle |
| a coin spun on its edge | spins for two seconds, lies down with the ring that quickens, still at 4 s |

*Deepest place:* .1 of r at rest, .4 to .7 of r in the hardest knocks: tenths of a millimetre.
*Distances:* exact ones, and grids of 32 to 96 cells along a shape, do alike. A place outside of a grid must be told from what is nearest to the grid's edge, never by the edge's own number.
*Work:* small steps of .02 to .17 ms, 12 000 to 24 000 a second of film; with 262 bricks 39 000 pairs of a ball or rod and a body near it are asked in each, of which a third touch. That is .6 to .9 thousand million a second of film, some 50 s on six cores of a busy machine; a card does about a thousand million a second.

## How it goes onto the card

- *State of a body:* place (two numbers a coordinate, a coarse and a fine one, as steps of a hundred millionth of a metre are lost beside metres), turn, speed, spin along its own axes, the sum of its pushes' rates.
- *Shapes:* one for all that look alike: its balls and rods, its grid of distances (cells of about r, from the gas's `distances.h`), its main axes and how it resists turning.
- *Once a period:* boxes with how far each may go; pairs of bodies whose boxes meet, in order; of each pair the balls and rods that are near, in order, with what they had (hold, place along a rod, loss) carried over by searching the last list, which stands in the same order.
- *Each small step:* pushes (one a touch), their sums a body (in a fixed order, 64 at a time and then those: no order that the card chooses shows), the move. Three dispatches.
- *Done again:* the state as the period began is kept; a mark on the card makes the rest of a period's dispatches empty.
- *What it gives:* a place and a turn a body a step, so each is drawn sharp, blurred and lit as the solid that it is.

## Open

- Cloth and stiff bodies in one run, each moving the other: both have the same small steps; the cloth's points against the bodies' distances, and what pushes them back, added to a body's sums.
- Breaking: a solid cut into stones beforehand, held together until a push is larger than what holds.
- Hinges, ropes, strings of beads: springs between two places of two bodies in the same loop.
- Bodies by the ten thousand: which boxes meet is asked of all pairs; a grid is wanted beyond some thousands. What lies still could sleep.
