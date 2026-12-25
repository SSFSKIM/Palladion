# Simulation, first slice: the bake job, and cloth

The design of `P3`'s first slice. Written 2026-12-25 by `P3-simulation`. For reading by `Palladion-advisor`, `palladion-architecture-design` (the record, and where a cloth doesn't fit [the contract of a bake](2026-12-25-bakes.md)), `C5-3d-content` (what a cloth writes), `C3-Manim-Advisor` (words), `PC-characters-3d` (a body in the way). Status: **draft for reading; the solver study runs meanwhile.**

## What it is for

An author writes a few lines and a flag flies, a tablecloth falls and lies still, a sail fills. Whoever watches sees folds of the size that this fabric makes, small wrinkles that live, and nothing that shivers or goes through anything. Today such a thing is made in Blender and carried in as arrays, by an expert, in 11-minute runs of which the fifth is usable.

What must be true:

- **It looks right at once.** `"silk"` hangs as silk and `"canvas"` as canvas, without a number from the author, at any resolution.
- **Every wish is a line:** wind, a pin, a push at second 4, "ends in this shape". An edit works out again only the steps that it changes.
- **Something moves within seconds.** A coarse run is there at once, then the first seconds of the final while the rest is worked out.
- **Whoever poses a body is served alike:** a formula, a skin, samples, another cloth.
- **The job knows no meshes.** Smoke and water come through the same door.

## The job

One loop for every solver. The job owns names, list, blobs, going on after a stop, taking turns with previews, and what is reported. A solver owns its state and answers six questions:

| | |
|---|---|
| `given(n)` | which of the scene's values step `n` reads, as names by content (below) |
| `begin()` | the state it starts from |
| `step(n)` | one step on the card, as submissions of a few milliseconds each, so that a preview waits for one of them at most |
| `samples(n)` | what is drawn, packed on the card in the common forms: blocks of posed points, bricks of a field, rows |
| `keep()`, `restore()` | the whole state, to the bit |
| `measures(n)` | numbers that say whether the step is sound: largest stretch, deepest contact, energy, rounds, seconds |

- **The card goes on while blobs are written.** Samples come back through a ring; a thread hashes and stores them, and the list's entry is written when they are safe.
- **State is as little as it can be.** A cloth's is the places and speeds of its points, in the solver's own floats, and whatever multipliers the chosen method carries from step to step; lists of neighbours and contacts are made anew from that at every step, in an order that depends on nothing else. 100,000 points then are 2.4 MB, so a cloth can keep a checkpoint every half second and an edit at second 9 goes on from second 9.
- **The same bits:** kernels built `NO_CONTRACT`; no sum by float atomics; a list that several threads fill is counted first and written second; sums over all points by one fixed tree; how many rounds a step takes hangs on such sums or is fixed. The standing test stops a run at a random step, goes on in a fresh process and compares hashes.

## What is asked of the contract

Six places where a cloth doesn't fit [the page](2026-12-25-bakes.md) as it stands. The steward rules.

1. **What a step was given is taken at moments that the run fixes, not at the substeps.** The page has both "the name of every step is known before it has been worked out" and "each value that it read, at the times of its substeps", while substeps are chosen from the state. Together they can't hold. *Proposed:* a step is divided into `moments` equal parts, a number of the run (1 for a skin at 48 a second, 4 for a shaken pin); reads are taken at their ends, with their rates where they have one, and the solver goes between them along the same cubic by which posed points are read. Substeps are free, and names are known at once.
2. **By value, but named as a frame names it.** Hashing 50,000 posed points a step would mean bringing them back from the card. A frame's key already names posed points by content: program, constant parts by hash, and the controls' values at that moment. *Proposed:* `Kₙ` takes that name of what was read. Two recipes that give the same points have two names, which costs a run and never a wrong picture.
3. **Steps before the first picture.** A flag flies already when the film begins, and a shirt has to fall onto its wearer first: 70 frames of it in the study's shot. *Proposed:* `settle` steps before sample 0. They have names, entries and checkpoints and no samples. The scene stands meanwhile as at its first moment; a figure comes from its rest pose to it, and how is told by whoever gives the posed points.
4. **In whose space it is worked out.** A flag on a ship, a scarf in a moving car, a curtain in a room that turns. *Proposed:* `space` names a node, the world if none; the samples lie in that node's space. `carry`, from 1 to 0, is how much of that space's own motion the cloth feels. At 0 the ship can be moved about without a new run, and this is what an animator wants half of the time; at 1 its motion is one of the things given.
5. **Several things in one run.** Shirt and apron push each other: one run, two entries of `gives`. Cloths that never touch are runs of their own, so an edit of one doesn't cost the other. The SDK decides by what the author says touches what, and never by looking at the result.
6. **The step may be finer than the film's frame.** The curve through two samples with their speeds misses what happens between them, and a flag's end snaps. The solver knows its own middle, so it measures that miss, in metres, and the build says so if a sample more would show. No change to the page; the default is the film's frame, halved below 48 a second.

### The record

```
table Bake {
  solver:BakeSolver (id: 0,1);  // a union: ClothSolver now; GasSolver, LiquidSolver, BodiesSolver as they come
  reads:[BakeRead] (id: 2);
  space:uint = 4294967295 (id: 3);   // the node in whose space it is solved and stored; the world if none
  carry:double = 1 (id: 4);
  begin:long (id: 5);           // flicks of the scene at sample 0
  step:long (id: 6);
  steps:uint (id: 7);
  settle:uint (id: 8);          // steps before sample 0
  moments:ubyte = 1 (id: 9);    // parts of a step at whose ends its reads are taken
  gives:[uint] (id: 10);        // nodes whose samples it writes
  // filled in by the build
  run:Hash (id: 11);            // K₀: which list; the solver's own text is in it, so not in the wire
  done:uint (id: 12);           // samples that this package has; the film is whole when it equals steps + 1
}
table BakeRead {
  what:BakeWhat (id: 0);        // Body, Wind, Force, Pin, Push, Guide, Drag...: what it is to the solver
  node:uint (id: 1);            // posed points, a field, a column's table, another bake's samples
  value:uint (id: 2);           // or an expression, of time and for Wind and Force of place too
  to:uint = 4294967295 (id: 3); // which of `gives` it concerns; all if none
  numbers:[double] (id: 4);     // of its kind: a body's friction and thickness, a push's strength
}
table ClothSolver { parts:[ClothPart] (id: 0); spacing:double (id: 1); gravity:Vec3 (id: 2); air:double (id: 3); }
table ClothPart {
  pattern:ResourceRef (id: 0);  // points in the plane of the cloth, warp along x, and the faces
  start:ResourceRef (id: 1);    // the same points in space at the first step
  fabric:Fabric (id: 2);
  pinned:ResourceRef (id: 3);   // a weight a point, by Pin read; absent: nothing is held
  rest_bend:ResourceRef (id: 4);// pressed creases, a curled edge; absent: flat
}
table Fabric { weight:double; stretch_warp:double; stretch_weft:double; shear:double; bend_warp:double; bend_weft:double; thickness:double; friction:double; damping:double; }
```

Fabric in SI units: kg/m², N/m, N·m, m. Numbers without `BakeRead` hold for the whole run and enter `K₀`.

## What an author writes

The words are `C3-Manim-Advisor`'s (2026-12-25).

```python
scene.add(P.Wind((7, 0, 0), gusts=.5))                                  # metres a second; blows on all that gives way

flag   = P.Cloth(width=3, height=2, fabric="nylon", pinned=P.LEFT)
spread = P.Cloth(width=1.8, height=1.8, fabric="linen", touches=[table, floor]).move_to((0, 0, 1))
sail   = P.Cloth(outline, fabric="canvas", pinned=P.UP)                 # any closed 2D shape, or a mesh, as the cut
sail.pin(corner, to=yard, slack=.02)
shirt  = P.Cloth(pattern, fabric="cotton", worn_by=girl, settle=2)      # two seconds to fall into place before the film
```

And what a director says next, each a line:

```python
scene.play(wind.animate.set(velocity=(12, 3, 0)), run_time=2)           # it freshens
scene.play(P.Push(flag, (0, -40, 0), near=corner, radius=.3, run_time=.2).at(voice.cue("snap")))   # a tug, in newtons
sail.release(corner)                                                    # at a line, or P.Do(sail.release, corner).at(cue)
scene.play(flag.animate(run_time=3).guide_to(folded, strength=.7))      # in this shape when the play ends
```

- **Moments are the timeline's:** a film hangs on spoken words, so a tug and a guide are played and can wait for a cue.
- **Wind is like a lamp:** what is added to the scene reaches everything that feels it, cloth, strands, smoke; `only=` and `exclude=` on the wind narrow it.
- **`touches=`** names whatever a cloth can't go through; `worn_by=` also says how it begins. A solid that stands within the cloth's reach and isn't named gets a note at the author's line.
- **In a group it is worked out in that group** (`ship.add(flag)`), which is `space`; `inertia=` is `carry`: 1 as in nature, 0 if the ship may be moved without a new run.
- **Its own time** has the kit's words (`speed`, `delay`, `time`): it plays its samples and needs no new run.
- **Fabrics have names:** silk, chiffon, nylon, cotton, linen, wool, denim, canvas, leather, rubber, paper. Beneath a name are measured numbers, printed by `P.Fabric("silk")`; `P.Fabric("silk", weight=.12)` changes one. Drape is checked against what textile laboratories publish for such cloth, below.
- **Resolution isn't asked for.** The run has a spacing from the size of the fabric's own folds and of the thing in the picture, coarse for a preview. `spacing=.008` says it.
- **The coarse run is shown while the final is worked out,** and the picture says which it is. A build can be told to stop at the coarse one.

## The solver study

What a viewer sees first is the size of the folds, life in the small ones, and no shiver at rest. All three are lost by what solvers do to be quick: rounds too few leave stiff cloth stretchy like rubber, large steps damp it like honey, contact that answers late makes it hum.

**The methods,** each in Slang through the same kernels for stretch, bending, air and contact, so that only the way of solving differs:

| | Why it may win |
|---|---|
| **XPBD with small steps** (20 to 100 a frame, one round each) | simplest, lively, no sums over the whole; stiffness holds only as steps shrink, which finer cloth makes worse by the square |
| **Vertex block descent** with contact by offset geometry (2024, 2025) | no point ever goes through, by bounds on its way; nothing global; same trouble with fine, stiff cloth |
| **Newton with conjugate gradients** and a preconditioner of several levels | the one whose rounds don't grow with resolution; needs sums over all points, by a fixed tree |
| **A mixture:** several levels for the smooth part, blocks for the fine and for contact | what the numbers may ask for; tried third |

*Taken as read:* the published comparisons are by each method's authors, on their scenes and larger cards. Newton's (the physics library's) VBD and Style3D solvers and the cubic-barrier solver are run on the same scenes as they come, as a check that ours aren't straw men.

**The scenes,** ten seconds each, at 10, 40 and 160 thousand points:

1. *Flag:* 3 x 2 m of nylon in 7 m/s with gusts.
2. *Drape:* 1.8 m of linen falls onto a round table and lies on itself and on the floor.
3. *Sleeve:* a tight sleeve on an arm that bends to 140 degrees, twists and straightens, so that cloth is caught in the bend of the elbow, where there is no room for it. Then a figure's own shirt.

**What is measured:**

| | |
|---|---|
| looks | film beside a converged run (steps and rounds until the picture stands), judged blind on consecutive frames |
| right folds | their number and the shadow's area in the *drape test* of textile laboratories: 30 cm of cloth over a disc of 18 cm, against published values by fabric |
| stretch | the largest and the 95th percentile, against what the fabric's number gives |
| through | edges that cross a face at the end of each step: 0 is asked |
| shiver | speed left and its share above 12 Hz, two seconds after a drape came to rest |
| cost | seconds on an L4 for the ten seconds |
| change of resolution | number and size of folds and the outline, 10 against 160 thousand |

The method that is taken is the quickest of those that pass by eye and let nothing through at 160 thousand points; the converged run stays as the reference.

**Two known traps** (from the literature and the shots, to be looked at first): straight triangles that can't stretch can't fold either, and the cloth turns to cardboard unless the pattern's triangles are chosen for it or bending is spread over more than two; and a flag in an even wind streams out flat, so what makes a flag live is the wind's own turning, on the scale of the flag, carried along with it.

## The first slice, and how it is judged

1. A new author, an agent that has our guide and nothing else, makes the flag, the drape and the sail in one scene each, a few lines for the cloth; ours look right beside footage of the real thing on consecutive frames, to somebody who didn't build this, then to the owner.
2. The edits: the gust from second 8 to 9; another colour (no step is worked out again); linen to silk; the table moved.
3. A run that was killed goes on and gives the same bytes.
4. *Goals from today's knowledge, on an L4, to be corrected by the study:* the coarse run in under 5 s for ten seconds of film; the final of 40,000 points faster than it plays; 160,000 in some minutes.

## In steps

| | What | Needs |
|---|---|---|
| 1 | The study: kernels, scenes, a plain picture maker; the choice | nobody |
| 2 | Ten seconds of the chosen flag and drape handed to `P.Mesh.from_samples(24, dict(place=points, velocity=v), faces)` as arrays: the first pictures in the engine, and the first test of the block by real cloth | `C5`'s step 1 |
| 3 | The job in the daemon, the store's list, the record, the kernels through the pass graph; the flag and the sail | the steward's ruling on the six points; schema |
| 4 | Posed points of any mesh as bodies; self contact; the drape; the figure's shirt | `gpu-driven-rendering`: posed points on the card; `PC` |
| 5 | Words, guide, fabrics' table, new author, edits | `C3` |
| 6 | **Smoke:** bricks carried by their flow, given to the marched bodies of `C12-densities`; `moments`, `settle`, `space` and wind are the same | 3 |
| 7 | **Splashing water** | 6 |

## Open

- Who smooths a cloth between its points for a close shot: at 1 cm its folds are right and its outline shows corners. A finer mesh in the sample costs 4 to 16 times the bytes; a rule in the constant part, as a figure's subdivision, costs none. For `C5` and `gpu-driven-rendering`.
- Thickness and hems: a sheet is drawn from both sides now. A few edges seen against light may want a rim.
- Whether the final must look like the coarse run. The study says how far the two agree by themselves; if not enough, the coarse run becomes a guide, which the contract allows.
- Whether a flag needs air that answers it (its own eddies), beyond a wind that turns by itself. With smoke the air is there anyway.
