# Simulation, first slice: the bake job, and cloth

The design of `P3`'s first slice. Written 2026-12-25 by `P3-simulation`. For reading by `Palladion-advisor`, `palladion-architecture-design` (the record, and where a cloth doesn't fit [the contract of a bake](2026-12-25-bakes.md)), `C5-3d-content` (what a cloth writes), `C3-Manim-Advisor` (words), `PC-characters-3d` (a body in the way). Status: **read by all of them, their changes in; the solver is chosen (explicit small steps, 2026-12-26, [why](../ledgers/2026-12-25-cloth-study.md)); steps 1 and 2 are done.**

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

## What the contract says to a cloth

Settled with `palladion-architecture-design` on 2026-12-25 and written in [the page on bakes](2026-12-25-bakes.md), the record with it: what a step was given is read at fixed `moments` of a step and named as a frame names it; `settle` steps come before the first sample, at the moments before `begin`; `space` and `carry`; several cloths in one run where the script says that they touch. This page adds what the solver makes of them.

- **Between two moments** the solver follows the cubic through both places with both speeds, so its substeps are its own.
- **`carry`:** in the space of a ship that moves, a point of the cloth feels what is left of the ship's own motion: its acceleration, its turning (Coriolis, centrifugal, the change of the turning) and the way that "down" turns, all times `carry`. The wind is the world's, seen from the ship, times `carry` too: the ship's own way makes wind at 1 and none at 0.
- **The sample's step** is the film's frame. The solver knows its own middle between two samples, measures how far the drawn curve misses it, and the build says so where a sample more would show.
- **The spacing comes from the fabric and the thing's own size,** never from the picture: a camera that moves must not start a new run. For a close shot the author says `spacing=`.
- **At rest it is at rest.** A sample whose points all lie within .02 mm of the last stored one is that one: the same blob, and the frame is not drawn again. When that has held for a second and nothing given to the run changes, its steps aren't worked out any more; the state stays, and the first change of anything given wakes it. Linen over a table gets there after 6 s, silk after 4.5.
- **Contact counts at the surface that is drawn.** The card makes a cloth finer between its points ("triangles by the picture", `gpu-driven-rendering`), and a figure's body too. So the distance that contact keeps is the fabric's thickness and what both refined surfaces can lie off the solver's triangles. First rule for a figure, with `PC`: its cage divided once and moved to the places of the limit surface, and a gap of at least half a millimetre.

The solver's own tables, for schema with step 3:

```
table ClothSolver { parts:[ClothPart] (id: 0); spacing:double (id: 1); air:double (id: 2); }
table ClothPart {
  pattern:ResourceRef (id: 0);  // places in the plane of the cloth, warp along x, given by face corner, so that a seam may join two edges
  faces:ResourceRef (id: 1);
  start:ResourceRef (id: 2);    // the points in space at the first step
  fabric:Fabric (id: 3);
  rest_bend:ResourceRef (id: 4);// pressed creases, a curled edge; absent: flat
}
table Fabric { weight:double; stretch_warp:double; stretch_weft:double; shear:double; bend_warp:double; bend_weft:double; thickness:double; friction:double; damping:double; }
```

Fabric in SI units: kg/m², N/m, N·m, m.

## What an author writes

The words are `C3-Manim-Advisor`'s (2026-12-25).

```python
scene.add(P.Wind((7, 0, 0), gusts=.5))                                  # metres a second; blows on all that gives way

flag   = P.Cloth(width=3, height=2, fabric="nylon", pinned=P.LEFT)
spread = P.Cloth(width=1.8, depth=1.8, fabric="linen", touches=[table, floor]).move_to((0, 0, 1))
sail   = P.Cloth(outline, fabric="canvas", pinned=P.UP)                 # any closed 2D shape, or a mesh, as the cut
sail.pin(corner, to=yard, slack=.02)
shirt  = P.Cloth(pattern, fabric="cotton", worn_by=girl, settle=2)      # two seconds to fall into place before the film
```

The first slice's three scenes, whole, as a new author would write them from the guide alone. What each leaves out, the engine has to choose well: spacing, steps, contact, light, the start.

```python
import palladion as P

scene = P.Scene(sky="noon.hdr")                                         # a flag in the wind
pole = P.Cylinder(radius=.03, height=6, color=P.GREY_B)
flag = P.Cloth(width=3, height=2, fabric="nylon", pinned={P.LEFT: pole}, color=P.ImagePaint("flag.png"))
flag.next_to(pole, P.RIGHT, buff=0, aligned_edge=P.OUT)
scene.add(P.Wind((7, 0, 0), gusts=.5), pole, flag)
scene.camera.set(look_at=flag, distance=7)
scene.wait(6)
P.run(scene)
```

```python
import palladion as P

scene = P.Scene()                                                       # a cloth falls over a table
floor = P.Box(6, 6, .1, color=P.GREY_D).shift(.05 * P.IN)
table = P.Cylinder(radius=.5, height=.75, bevel=.02, color="#6b4a2f").next_to(floor, P.OUT, buff=0)
cloth = P.Cloth(width=1.8, depth=1.8, fabric="linen", touches=[table, floor], color="#d9cfb8")
cloth.next_to(table, P.OUT, buff=.3)
scene.add(floor, table, cloth)
scene.wait(3)
P.run(scene)
```

```python
import palladion as P

scene = P.Scene(sky="noon.hdr")                                         # a sail: it fills, the wind turns, a corner tears loose
mast, boom = P.Cylinder(radius=.05, height=6), P.Cylinder(radius=.04, height=3, direction=P.RIGHT)
sail = P.Cloth(P.Polygon((0, 0, 0), (2.8, 0, 0), (0, 0, 5.4)), fabric="canvas", pinned={P.LEFT: mast})
boom.next_to(mast, P.RIGHT, buff=0, aligned_edge=P.IN)
clew = sail.pin((2.8, 0, 0), to=boom, slack=.05)
wind = P.Wind((3, 6, 0), gusts=.3)
scene.add(wind, mast, boom, sail)
scene.wait(3)
scene.play(wind.animate.set(velocity=(-2, 8, 0)), run_time=2)
sail.release(clew)
scene.wait(3)
P.run(scene)
```

Ruled by `C3-Manim-Advisor` (2026-12-25) after these scripts:

- **How a cloth stands is said by its measures,** the kit's own: `width` along x, `depth` along y, `height` along z. `width, height` stands with its front to the viewer, `width, depth` lies; one or three are refused. A shape or a mesh as the cut stands where its own points say. `pinned=` says nothing about it, for a hammock or a sheet held at four corners would lie the wrong way.
- **`pinned={P.LEFT: pole}`** holds that edge to the pole and goes along with it; `pinned=P.LEFT` alone holds it to the group it is in; a list pins several places.
- **`pin` gives back the pin.** `release` takes a pin, a corner or place, or nothing for all; `clew.animate.set(slack=.3)` and `clew.to` belong to it. `P.Do` is for a cue inside a play.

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
- **Resolution isn't asked for.** The run has a spacing from the size of the fabric's own folds and of the thing itself, coarse for a preview. `spacing=.008` says it.
- **The coarse run is shown while the final is worked out,** and the picture says which it is. A build can be told to stop at the coarse one.

## The solver study

What a viewer sees first is the size of the folds, life in the small ones, and no shiver at rest. All three are lost by what solvers do to be quick: rounds too few leave stiff cloth stretchy like rubber, large steps damp it like honey, contact that answers late makes it hum.

**The methods,** each in Slang through the same kernels for stretch, bending, air and contact, so that only the way of solving differs:

| | Why it may win |
|---|---|
| **XPBD with small steps** (20 to 100 a frame, one round each) | simplest, lively, no sums over the whole; stiffness holds only as steps shrink, which finer cloth makes worse by the square |
| **Vertex block descent** with contact by offset geometry (2024, 2025) | no point ever goes through, by bounds on its way; nothing global; same trouble with fine, stiff cloth |
| **Explicit steps at the speed of sound** in the cloth (some hundred a frame, nothing solved) | each step is one kernel over tiles of 64 points; exact, lively, nothing damped, the same bits for free; whether a card is fast enough for so many steps was never asked by those who write solvers. It is the converged run of the others in any case, so it is built first |
| **Newton with conjugate gradients** and a preconditioner of several levels | the one whose rounds don't grow with resolution; needs sums over all points, by a fixed tree |
| **A mixture:** several levels for the smooth part, blocks for the fine and for contact | what the numbers may ask for; tried third |

*Taken as read:* the published comparisons are by each method's authors, on their scenes and larger cards. Newton's (the physics library's) VBD and Style3D solvers and the cubic-barrier solver are run on the same scenes as they come, as a check that ours aren't straw men.

**The scenes,** ten seconds each, at 10, 40 and 160 thousand points:

1. *Flag:* 3 x 2 m of nylon in 7 m/s with gusts.
2. *Drape:* 1.8 m of linen falls onto a round table and lies on itself and on the floor.
3. *Sleeve:* a tight sleeve on an arm that bends to 140 degrees, twists and straightens, so that cloth is caught in the bend of the elbow, where there is no room for it. Then a figure's own shirt.

**What films ask that none of the three scenes shows.** The scenes are there to find errors by and to choose with; they aren't the aim (the owner, 2026-12-25). The method that is taken has to leave room for these, and for each it is said what that room is:

| | What it asks of the method |
|---|---|
| a dress in a dance | layers over layers in quick turns, cloth driven by a body at several metres a second, seams and gathers in the cut |
| a tent in a storm, a sail that bursts | stiff cloth under great load, ropes and poles in the same run, a tear: faces that part while it runs |
| a knot, a scarf that is wound | contact under pull that holds for seconds, rubbing that sticks and doesn't creep |
| a bag, a balloon, a cushion that fills | pressure from a closed volume, shared by all its faces |
| paper, foil, leather that keeps its crease | a bend that stays once it was bent too far; nearly no stretch at all |
| knitted things, fur-lined, quilted | another answer to stretch than woven cloth, more than one layer sewn together |
| a cloth that somebody grips and pulls | a hand as a body and as a pin, by turns |

**What is measured:**

| | |
|---|---|
| looks | film beside a converged run (steps and rounds until the picture stands), judged blind on consecutive frames |
| right folds | their number and the shadow's area in the *drape test* of textile laboratories: 30 cm of cloth over a disc of 18 cm, against published values by fabric |
| stretch | the largest and the 95th percentile, against what the fabric's number gives |
| through | edges that cross a face at the end of each step, of the refined cloth and the refined body: 0 is asked |
| shiver | speed left and its share above 12 Hz, two seconds after a drape came to rest; from which moment on the bytes stay the same |
| cost | seconds on an L4 for the ten seconds |
| change of resolution | number and size of folds and the outline, 10 against 160 thousand |

The method that is taken is the quickest of those that pass by eye and let nothing through at 160 thousand points; the converged run stays as the reference. What a method gives beyond cloth counts too: stiff bodies that stack, roll and knock come after it, and a contact and a way of solving that serve both are worth something against one that is only quicker on sheets.

*Order:* the sleeve at 40,000 points first, since it knocks methods out; a method that loses where it has to win is dropped; 160,000 points only for what is left.

**Two known traps** (from the literature and the shots, to be looked at first): straight triangles that can't stretch can't fold either, and the cloth turns to cardboard unless the pattern's triangles are chosen for it or bending is spread over more than two; and a flag in an even wind streams out flat, so what makes a flag live is the wind's own turning, on the scale of the flag, carried along with it.

## The first slice, and how it is judged

1. A new author, an agent that has our guide and nothing else, makes the flag, the drape and the sail in one scene each, a few lines for the cloth, and two scenes of its own choosing in fabrics that weren't tuned on; ours look right beside footage of the real thing on consecutive frames, to somebody who didn't build this, then to the owner.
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
| 7 | **Stiff bodies** that stack, roll and knock; before or after smoke, as the study leaves it | 3 |
| 8 | **Splashing water** | 6 |

## Open

- Thickness: the producer of the finer points makes it later (`C5`), not the solver. **A hem, seam, collar or cuff** is the solver's: layers along an edge or a line, as numbers beside the cloth's own (`Palladion-advisor`, 2026-12-25; built in the study). Its words are asked of `C3` with step 5.
- **Thin cloth passes light.** The fabric's card states how much, so that nylon, silk and paper glow before the sun without the author asking. Needs the surface light of `3d-light`.
- Whether the final must look like the coarse run. The study says how far the two agree by themselves; if not enough, the coarse run becomes a guide, which the contract allows.
- Whether a flag needs air that answers it: answered, no. Plain drag with a wind that turns by itself looks better than a flow that the sheet parts (the study).
