# How a cloth is worked out: the solver study

For [simulation's first slice](../specs/2026-12-25-simulation-design.md), "The solver study". By `P3-simulation`, begun 2026-12-25. Source beside this page in `2026-12-25-cloth-study/src/`. **Status: one method built and measured; no choice yet.**

## The method to beat: explicit small steps

No system is solved. The cloth takes steps as short as the fastest wobble of its mesh asks for, some 700 to 1,800 a frame of 1/60 s, each one kernel over tiles of 64 points that read their rim and add up nothing across tiles. Agreed with `Palladion-advisor` as the one to beat: rivals are tried where it is weak and not on every scene.

- *Stretch* along warp and weft and shear by triangle; *bending* by hinges whose weights are fitted once per mesh, so that a cylinder costs what the fabric's number says (within .5 % along warp and weft; up to 34 % too stiff on the bias of an even grid, 16 % on a free mesh).
- *Air* by triangle, normal and along; a wind that carries its own turning.
- *Contact:* pairs are found once a millisecond on straight ways; in each step they push and rub, added as whole numbers so that no order shows.
- *The bound:* no point goes further in one step than .45 of its distance to the nearest thing. Pushes alone let one pair of edges through in an elbow: up to 49 contacts share a point's force there, and each got weak.
- *A list that runs over* is made longer and the frame done again; no pair is left out.
- *Where a body's skin has folded into itself* it is no obstacle: a point is told by its winding number two gaps outside the skin.

## Measured

Seconds of an L4 for a second of film, with contact, three frames at each scene's start, other jobs on the card at the same time (upper bounds). Before the bound was added.

| | 10,000 points | 40,000 | 160,000 |
|---|---|---|---|
| flag, 3 x 2 m nylon | 2.9 | 3.2 | 28 |
| drape, 1.8 m linen | .6 | 2.6 | 23 |

What goes through, counted as edges that cross a face, in 64 bits, on the solver's own triangles:

| Run | Points | With the bound | Crossings |
|---|---|---|---|
| flag 3 s and 4 s, linen drape 2 s, silk drape 2.6 s (L4) | 40,000 | no | 0 at 8 or 9 moments each |
| elbow without room (L4) | 5,500 | no | 4, cloth in cloth, from 1.85 s until it straightens |
| elbow that closes tightly, to 2.7 s (processor) | 5,500 | yes | 0 at 54 moments |
| elbow without room, 1.65 to 2.05 s, folded skin left out (processor) | 5,500 | yes | 0 at 24 frames |

Stretch: 99 of 100 edges under 1 % in the drapes, under 3 % in the flag and the tight elbow; single edges to 10 or 12 %. A run stopped and gone on with gives the same bits, with contact and with lists that ran over; tested up to 1,000 points on a processor's driver, not yet on the card.

## What went wrong, and what it taught

- **A test that asked for the impossible.** The first arm folded through itself from 1.7 s on, and the cloth was blamed. The arm is now checked for crossing itself. Real elbows and armpits do this, so it stays as a test of its own.
- **Dropped pairs looked like a result.** The first sleeve ran with a list that had overflowed; the picture looked fine.
- **A card that failed, 2026-12-25 06:04Z** (Xid 109, a dispatch that held the card too long; one job of another session was lost). Changed kernels had run on a processor's driver only and then beside other people's jobs. The cause is not known yet. The same kernels with ceilings on every loop agree with the processor on the card, and the longest dispatch is .4 ms, without drawing. Rule since: a changed kernel runs alone first.
- **Speeds of one instant are not the speeds to store.** In resting silk single points quiver at up to 15 m/s within a frame and move by under .5 m/s from frame to frame. A sample has to store the mean over a short time, or motion blur shows the quiver.

## Not done

Refined cloth against refined body; how much softer each fabric's stretch may be before it shows; 40,000 refined points beside 160,000, close and in motion; the drape test against laboratories' values; rest, and when the bytes stay the same; the figure's shirt; the rivals; the flag and the drapes again with the bound; anything in the engine's own picture.
