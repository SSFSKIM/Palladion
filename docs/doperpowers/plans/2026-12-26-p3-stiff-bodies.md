# Stiff bodies: the study to be made (P3, step 7)

By `P3-simulation`, 2026-12-26. Follows [the first slice's design](../specs/2026-12-25-simulation-design.md) (step 7) and [the bake job's plan](2026-12-26-p3-bake-job.md). Nothing is built yet; what stands here is what is to be found out, and the way that is tried first.

## What it is for

Books slide off a shelf, a tower of blocks is knocked over, coins spill, dominoes run, dice roll out, a wall comes down in pieces, a vase breaks, beads fall into a bowl. An author says which things are loose, what they are made of and what hits them; the tumbling, the stacking and the coming to rest come by themselves. The general thing that this adds to the engine is **things that move as wholes and push each other**, any solid or mesh of the scene, by the same words and the same run as cloth, so that a cloth can be pulled from under them, a wind can roll them and a falling wall can raise its dust.

What a viewer sees first: things that sink into each other, a pile that creeps or hums and never lies still, a fall that looks light or floats, and an edge that rolls like a ball. Friction that really holds is most of it.

## What must be true

- What lies still lies still, to the bit, however long; a tower of twenty blocks stands.
- Any shape that a scene has, hollow ones too: a ring on a peg, a cup into which beads fall. Not its hull.
- Weight comes from what it is made of (wood, stone, glass, steel, rubber) and its size, and so do its bounce and its grip.
- The same bits in one go or resumed; what it gives is a pose a step and a body, so a film of a thousand bodies is small and each is drawn sharp, blurred right and lit as any solid.
- One run holds stiff bodies and cloth, and each moves the other.

## The way that is tried first: the cloth's

Many small steps, each explicit, each one kernel, with nothing solved over the whole. A body's skin is a set of points and its inside a field of distances (`cpp/sim/src/gas/distances.h` makes that from any mesh); a point of one inside another is pushed out by a stiff spring with a loss, and held by a second spring to the place where it took hold, as far as friction goes. Then a stack's forces are what elasticity makes them, a pile comes to rest by itself, no order of contacts exists that could decide anything, and cloth stands in the same loop.

What speaks for it: a block at the foot of twenty sinks a tenth of a millimetre where its spring's own rate is some 1000 to 6000 a second, which a step of .15 to .3 ms carries: 140 to 280 steps a frame, about as many as a cloth takes. At a thousand million points a second on an L4, ten thousand bodies of a hundred points each would be under .3 s a frame, before leaving out the points that touch nothing. What may speak against it: bodies far heavier than what they stand on, thin things that pass each other within a step, long chains, and how rubber and steel differ without steps shrinking.

## What it is held against

- **Impulses in small steps with soft contact** (Catto's Soft Step, in Box2D 3 and since June 2026 in Box3D): what games do best now, known to be still at rest, coloured by who touches whom, frozen contacts within a frame.
- **Augmented vertex block descent** (Giles and others, SIGGRAPH 2025): 110 000 blocks in 3.5 ms a frame on an RTX 4090 with four rounds and without collision, mass ratios of 50 000 to 1, chains; block by block in colours, with its own loss at larger steps.

Either is taken only where the first way fails a scene and it doesn't.

## The scenes

1. *Tower:* twenty blocks of wood, ten seconds untouched, then a ball. Then a heavy one on a light one, 100 to 1.
2. *Spill:* 2000 coins, rings and nuts out of a jug onto a table; they come to rest.
3. *Wall:* 600 bricks, hit by a ball; then the same wall as stones cut out of it.
4. *Coin:* spun on its edge until it lies; a book that slides and stops; a hammer thrown, whose way of tumbling is known.
5. *Together:* a cloth pulled from under cups; a ball rolled up in a cloth.

Judged by eye on consecutive frames, and by: how deep the deepest point lies, how far things have moved in ten seconds of rest, energy that appears from nowhere, seconds of card a second of film.

## The author's words, to be settled with `C3-Manim-Advisor`

A first form: `P.Loose(things, of="wood")` around solids, meshes and groups that are in the scene already, after which nobody else says where they are; `touches=` for what stays as it is, `P.push(thing, ...)` or a speed at the start; `thing.break_into(40)` later. Fabrics' way of numbers beneath names holds here too.
