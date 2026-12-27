# Stiff bodies: the study to be made (P3, step 7)

By `P3-simulation`, 2026-12-26. Follows [the first slice's design](../specs/2026-12-25-simulation-design.md) (step 7) and [the bake job's plan](2026-12-26-p3-bake-job.md). **The study is made (2026-12-27, [its page](../ledgers/2026-12-27-stiff-study.md)): the way below stands, with rods beside the points and a push that grows with its load; neither rival was needed.** What is built now is under "In the engine"; the rest of this page is what was asked.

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

## In the engine (2026-12-27, being built)

*What a run gives* is one Table: a row for each body, with the columns place (Place, 3), turn (Turn, 4), speed and spin (Numbers, the rates of the two), a sample a step. Then the renderer learns nothing:
- a loose solid, mesh or group keeps its node, and its Translation and Rotation are expressions that read its row (`ExprOp.Column` with a fixed row);
- loose Copies take the four as columns of their own table's, by the same rows.

*What a run reads:* what stays or is moved by the scene (`touches`), as poses with rates at both ends of a step, posed skins included later by the cloth's body path; wind; pushes; and for each loose thing when it is let go. **Until then the scene moves it**, by its own tracks, and it goes on from there with the place, turn and speed that it had: so an animated throw, a hand that drops a cup and a shelf that tips are the same thing.

*Shapes:* a loose thing's shape comes from the meshes that it is drawn with (all solids and meshes below it, in its own space, welded). Things of one mesh share one shape. From the mesh: volume, middle, main axes; balls and rods; a grid of distances (`gas/distances.h`). An open mesh has no inside and is refused by name, or given a thickness by a word. The ball's radius: .02 of the thing's size, at most .45 of its thinnest wall.

*Stuffs* have names with numbers beneath, as fabrics have: how heavy, how much a knock gives back, how it rubs, how it rolls. Wood, oak, stone, brick, glass, steel, brass, rubber, ice, plastic, paper.

*Solver:* `cpp/sim/src/stiff/`, kernels `shaders/sim/stiff_*.slang`, behind the same `Plan`/`Solver` door as cloth and gas; names, kept states, redone steps and bounds of a dispatch as theirs. First on the processor's driver with the guard. The study's program is the reference: the same scenes, the same numbers within what single steps allow.

*The words, settled with `c3-core-advisor`* (2026-12-26):

- `P.Loose(things, touches=, held=)` is a Group of them; loose things meet each other without a word. `.release()` lets go of what is `held`, `P.Do(x.release).at(cue)` too; `.hold()` takes a thing into the hand from where it is, after which it moves by hand again. A move by hand of what is loose is refused, and the message names `hold`; its size too. Colour, opacity, light and names stay free.
- `kind="oak"` says what things are, or a dict by thing, `kind={ball: "steel"}`; beside it `mass=` (kilograms, of one thing; else the kind's times the volume), `bounce=` 0 to 1, `friction=`. A start is `velocity=(x, y, z)` and `spin=` (radians a second, about a vector). `P.Push` as for cloth.
- Loose Copies: `P.Rows` columns `velocity`, `spin`, `mass`, `kind` give each its own.
- `P.Scene(gravity=9.81)`, a number downward or a vector, for cloth and smoke as well.
- What rests, rests: a stacked tower stands to the bit as it was placed, and what is `held` pushes others from the first frame. Two that overlap where the scene begins: a warning that names both, and they are parted without being shot apart.
- Later: `P.Shards(vase, 40, seed=)`, a group like any other, and `P.Loose(P.Shards(vase, 40), together=…)`; drawings (letters of a title, along -y in the picture's plane, by their outlines): a body with one free axis of turning and an outline that is filled in depth. Refused by name until then.

*Order:* 1 the solver with the study's scenes as tests (**done**, see "The solver as built"); 2 schema, the job, the table that is given; 3 the words, the guide, scenes on the card; 4 cloth and stiff bodies in one run; 5 broken things; 6 hinges and strings.

## The solver as built

`cpp/sim/include/palladion/sim/stiff.h`, `cpp/sim/src/stiff/{solid,stiff}.cpp`, `shaders/sim/stiff_{scene,touch,move}.slang`; tests `pld_sim_stiff_test`, `pld_sim_stiff_gpu_test`; `pld_sim_stiff` works out a scene that the study's program writes (`dump=`), which draws what comes of it (`poses=`). What differs from the study, and why:

- **What touches is balls as large as the skin holds, rods, and arcs.** A rim is eight arcs of a circle and a rounded skin a few inscribed balls, so cans, coins, marbles and eggs roll instead of clattering from corner to corner; flat faces have none, as of two skins that meet one is always an edge, a corner or round. A box has 40 parts where the study's had over a hundred.
- **Rubbing is a way added up, not a place kept**: the material of a rolling ball stands still where it touches while that place goes on, and a spring from the first place would brake it. A ball that is thrown skidding ends with five sevenths of its speed.
- **Shapes** may be of several pieces that reach into each other (a stool) and have hollows (a pot with a lid); an open sheet gets a back, away from the side on which the loose things begin.
- **Rest.** What has gone slower than 1.5 mm/s for .4 s rests, and nothing of it changes, to the bit, until something faster than 5 mm/s touches it or the push on one of its touches changes by .5 m/s². While all rest a step costs nothing. Before the story's first moment 24 steps are tried: what is still where it was put rests there as it was put, and all else begins from its place anew.
- **Who may be hit** by something fast is looked for as far as that goes, or in a dense fall most periods would be done twice.
- The small steps of all periods of a step are sent at once; after one that was too long, a body that strayed or a list that ran over, the card does nothing of the rest, and the processor goes on from the last good period.
- **Overlaps** at the start push softly and are parted at a tenth of a metre a second. Two that reach far into each other may stay so: which way is out can't be told from corners. Hence the warning.

Speed on an L4 beside other jobs: twenty blocks and a ball, 4 s of film in 2.5 s; 313 bricks and a ball, 3 s of film in 3.7 s.

## The schema, the job and the words as built (2026-12-27)

- `StiffSolver`, `StiffThing` (`of`, `within`, `to`, `rows`, `lead`, `goes`, `masses`, `middle`, `size`, `starts`, the stuff's numbers), `BakeBody.friction` and `.bounce` in `package.fbs`. What a run gives is one Table with the Sampled columns place, turn, speed and spin; the build cuts the samples that there are into pieces of 64 moments, and writes where the things begin where there are none yet.
- **A node's value may be a row's of a table** (`cpp/eval`: `ValueSource.rows`, `RowTables::evaluate`): any property, of a column that the table holds itself, along the scene's time. A formula's column and a table with a `sample_time` are refused still.
- **A thing keeps its node.** As the wire is written (`core/bakes.py`, `_let_loose`), its translation, turn and angle, with their clips, go to a node beside it that draws nothing, its *lead*, and its own are "the lead's while its pin holds it, else the row's". So everything that a script did by hand stays a hand's, and what reads the thing (`.live`, the camera, a cable) reads where it is.
- The row's place is that of the thing's middle where its origin is far from it: between two samples a place goes on a curve, and one far beside a turning thing would wobble.
- Held: `BakePin` with rows. A step is led if the pin holds just before its end. Let go as fast as it was led; `goes` says another speed (`StiffLed::How::Thrown`). What isn't on yet, or is off again, isn't there (`Away`). What is moved by hand while it is loose is refused with the time.
- Balls, cans and boxes are told by their points, so that they touch as what they are.
- `BAKE_OVERLAP`, a warning, names pairs that begin in each other and how deep.
- Words (`three_d/loose.py`): `P.Loose(*things, touches=, held=, together=, kind=, mass=, bounce=, friction=, velocity=, spin=)`, `.release(*things)`. Made after a play, things are loose from that line on. A group is its members, each loose by itself, however deep; `together=` names groups that hold together as one.

- **Loose copies.** Their own table gets four Sampled columns ("loose place", "loose turn", "loose speed", "loose spin") and the Copies goes by them; the columns that the author wrote stay what they were at the start. What the whole was moved, turned and sized by goes into each row. One `StiffThing` for each look (which thing, and its shape but for how large it is) with `starts`, `sizes`, `goes` and `masses`; bodies have a size of their own in the solver (`StiffBody.size`), so a thousand sizes share one shape. Copies are held and let go together.
- **What goes by a table's row varies with time** (`rows_that_move` in `validate.cpp`, `TimeChanges`), and such a value is worked out where the tables are, not in the batched formulas (`Formulas::program_of`). To gain later: a table says from when its rows rest, and frames are shared from there.
- **A knock** gives back what was said (`stiff_touch.slang`, "A knock:"): the full spring until the two turn round, from then on `bounce`² of it, going over into an ordinary touch with a loss as it lasts. What touches slower than 5 cm/s, or begins in the other, lies. Measured .06 from what is said, .11 at 0. Damping by a guessed swing, as the study had it, made a flat box give back three times too much.
- **`P.Scene(gravity=)`** for all three simulations, a number or a vector; smoke rises against it.
- **In a layer that goes slowly** a run goes in the layer's time.

**What a run is worked out from.** All is read from the scene as it is before anything of the run is there, so nothing of it may go by what a run gives (`check_bake_reads`, by steps, reads and rows of tables). One way round is right and allowed: while a thing is held it is where its lead is, so its lead may go by it (`ball.animate.move_to`), and by others of the run that are held as long (`led_by_others`, which the job asks). What takes steps (a spring that follows, an updater) is worked out before any run, so it can't follow what a run gives; it is refused by name, in the check for what the package declares and at the step stage for what a script asks as it runs. **The gain ahead:** run these tracks after the rows are filled; then springs and updaters follow what falls.

*Not done yet, each refused by name:* `.hold()` after a release, things that touch figures or copies (`touches=P.Copies`, a Galton board), things in a space that moves, `together=` after a play, parts that move or change their shape within a loose thing, a size that changes, followers that take steps. *Not done and not said:* a wind doesn't move them; a copy of a loose thing isn't loose.

## Cloth and stiff bodies in one run (step 4, on `p3/together`)

**The solver is built** (`cpp/sim/include/palladion/sim/together.h`, `cpp/sim/src/together/`, tests `pld_sim_together_gpu_test`). Both go in the same small steps: all pushes of a small step come first (cloth's, then the bodies'), then all ways. The cloth's periods cut the step, and small steps are as short as whichever needs them shortest.

- **The cloth meets a body by the body's own faces**, through the contact that it has with anything (points and faces, edges and edges, sides, rubbing), where the body is in that small step; what has no mesh gets faces as fine as the cloth's points. What a pair gives a point of the cloth it takes from the body, at that place. Nothing passes through: corners don't come out between points, as they would if points alone were held against the bodies' distances.
- **The law of such a pair** (`cloth_touch.slang`, `between`) hangs on how near the two are and how fast they part, and never on how many push or how long a step is. It grows without end as they come together, so a chest of 120 kg stands on a cloth on a table. All pairs of such a run go by it, those of the cloth with itself too, as layers may lie between.
- **A point between a cup and a table** would swing a hundred times in a small step, as it weighs a ten-thousandth of what leans on it. It gives way as far as it would have by the step's end (`eases`, a 3 x 3 a point, solved in `clothMove`), across what it touches and not along it.
- **What slides past an edge is pushed on as it goes as it was pushed back as it came.** Cloth doesn't bounce, and with that rule alone each row of points that is pulled from under a cup kept what it cost to get it under the edge: a cup was dragged along at three times what friction does. And only the way across is limited by how near something is.
- A body that touches a cloth has no rest to the bit; it stands still to a hundredth of a millimetre. What a cloth doesn't touch rests as ever, and a tower on or beside a cloth is tried without the cloth before the story.
- Order before the story: what stays where it was put (without the cloth), then the cloth comes to rest among the bodies as they stand there (`settle`), then both.

*Known, and to be gained later:* a step whose small steps were too long is begun anew as a whole, where stiff bodies alone go on from the last good period. Cloth under a load stretches four times too much (`kSoft`, chosen for cloth that carries itself): a tablecloth of cotton pulled from under cups snaps back and throws them; one of silk works as it does in life.

**What is tied together pulls both ways** (`ClothPin.stiff`, `kTied`). A pin's places may be those of a body: a point that is held there gives the body all that pulls at it, at that place, and one on a rope what the rope pulls with. The held point goes with the body in the same small step, so a crate under a parachute, or a flag on a pole that falls, needs nothing of its own. Where a cloth is tied it is no more than a mark on that body's skin: near there a pair pushes the less the nearer it is to the tied point (`bare`), as two things that stand on each other touch by themselves, and an edge tied right between them was crushed in ever smaller steps until it flew off. A point tied without slack adds nothing to its body's inertia, which nobody sees while what is tied is light beside what it is tied to; its weight is left out for the same reason, so that a sheet doesn't make a box fall faster.

**Which state a card holds must not hang on how long its lists are.** Three faults of that kind came up in the review, and are what to look for in any change here: whose dispatches come (`Card::of`) outlives a new card; both partners are asked how a step went before either's word counts, as a list that ran over spoils the other's step too; and a state that is brought in makes room for both at once, before anything of the old card is read.

**The schema, the job and the words as built:**

- *Schema:* the cloth's Bake names the Bake of the stiff bodies in whose run it is worked out (`Bake.with`), and both give what they give: samples of a shape, and a table. Those of the bodies' things that the cloth names in its own reads are what it meets; what only the cloth names stays an obstacle of its own. A `BakePin` whose `with` goes with one of the things is a tie to it.
- *The job:* one run of two Bakes (`ClothRun` and `StiffRun` in `cpp/daemon/jobs/src/bakes.cpp`), worked out in the bodies' space and shown as "Cloth with Loose". The cloth's start, pins and winds are brought there by where its node lies, which must stand still in that space; what is drawn goes back into the node's own space as a sample is packed (`Cloth.home`). The run's name hangs on all of both, so a new colour works nothing out and a heavier cup works out both.
- *Words:* none new. `P.Cloth(..., touches=[cups])`, where cups are loose, `P.Loose(cups, touches=[table, cloth])`, or a pin to a loose thing: any of them makes it one run (`core/bakes.py`, `_together`). Both steps are one, the finer of the two, up to 60 a second.
- *Kept between steps*, beside places and speeds: how each led body was led and where it stood (`Stood`), and the last sample that was told, as a run skips what rests by counting samples that are the same. A body at rest wakes when what it rests on goes.

*Refused by name:* several cloths in a run, a cloth that meets two `P.Loose`, a cloth whose own node moves, one hung from points of a loose skin.

*Known, and to be gained later:* what hangs from a cloth bobs on without losing height, since nothing in the cloth loses what a load puts into it (with `kSoft`, one piece of work).

## What bends, copies, joints and what breaks (2026-12-27, on `p3/together`)

**What bends pushes loose things** as stiff pieces (`cpp/daemon/jobs/src/pieces.h`): a figure, a formula's surface and a mesh of samples are cut into regions whose
points go about as one, each a body that the run leads by the rigid motion that fits its points best. The job knows no bones, only where the points are. How far
points may lie beside their piece goes by how small the smallest loose thing is. A cloth of the same run meets the surface itself, not the pieces.
**Copies in the way** (`touches=pegs`) are a body each, where their rows say.

**One primitive holds bodies together: a joint of ties.** A tie leads a place of one body to a place of another as a stiff spring. One tie is a shoulder, two a hinge,
several spread over a break are glue, one that is slack a rope. A joint breaks as a whole, once and for all, where what its ties take passes what it bears; pressing counts
.15 of pulling. While it holds, its two don't touch (unless it says so). A body's ties together never swing it faster than √2.5 of a touch, so the small steps are never
shorter for them; the price is that something heavy hung by something very light sags, by g over that swing squared. The state that a run goes on from has which joints broke.

**Glue is told as the speed of a knock** (`StiffJoint.knock`): the force follows from what a piece weighs and from how large each break is beside the others, and a factor found by trying
(twenty-seven blocks in a cube, on a corner: at `knock` 2 nothing breaks at 1 m/s, two thirds at 4, nearly all at 9).

**`P.Shards`** (`python/palladion/three_d/shards.py`, `shatter.py`) cuts a closed skin by the nearest of some seeds, in a space that is bent a little. The skin keeps its points to the bit, so that no
crack shows before it breaks. `P.Loose` takes the breaks as glue.

**Known limits.** What is see-through shows its breaks before it breaks: a thing would have to be drawn whole until then, which a run knows only once it is worked out. Glued things give back more
of a knock than their kind says, for the glue is a spring. Five balls that touch as a cradle's do pass a knock on spread over all; a gap of half a millimetre makes it the real thing. Cutting 160 crooked
pieces takes Python some 5 s, once.
Two pieces that break apart meet each other from the next period on: until then, some thousandths of a second, they may go a little into one another.

**`.hold()` after a release is put off.** Where a thing is as it is taken hold of comes out of the run, so a hand's way that begins there hangs on results before there are any, and a run's names are known before
it. Ways relative to where it was taken could be done, and are of little use.

**Ropes** (`python/palladion/three_d/rope.py`) are nothing of their own to the solver: a row of short rods (a shape of its own, `StiffShape::Kind::Rod`: a ball drawn along a line), which are `P.Copies` that
aren't seen, each held to the next by three ties about its middle. How far beside the middle these lie says how stiffly the rope bends and turns. What is drawn is one mesh that a rig bends, as a figure's skin,
with a joint a rod; the rig is told the rods' rows of the run's table, which a rig could not be before. The same way any thing can be drawn as one skin over loose ones: a chain's sleeve, a caterpillar, a limp doll.
A rope's ties *ease* (`StiffJoint.eases`): they pull at once with all their stiffness and give way further within .03 s, which is what a rope loses by rubbing in itself. Without it a lantern on a rope bounced for
seconds, as what the small steps lose is lost at the rods' own swing, a hundred times faster than the lantern's. It hangs at its start as a row of even links hangs, exactly. A rope with a thing of the run
at an end has a slack tie from end to end beside it, so that a heavy ball doesn't stretch it.

**Not done of ropes:** one that tears (its skin would be drawn across the gap); one that begins loaded where it comes to rest; a rope tied to one of many copies; a cloth of the same run that meets a rope.

**Breaking makes no speed** (found 2026-12-27, when a ball at 6 m/s made pieces of a tower fly at 260). A touch is a spring, so one that begins deep in the other begins loaded, and hundreds at once threw apart
what had just come loose. So *every touch pushes from as deep on as it was when it began*: the way to there cost its bodies nothing, whether they came or were put there. That depth is then let be less at .1 m/s, and only while the
touch bears next to nothing of itself (`kLift`), so what can part does so slowly and what can't, a support with a load that was put a tenth of a millimetre in, bears its load where it is.
Those that begin deeper than their bodies came in the last small step were *put there*: as they may be hundreds at once, they begin the softer the more they are (`Motion.into`), do nothing in their first step, and get no more
energy as others part and they get stiffer (`Touch.base`). No small step gets shorter by them, but where one gives way under a load, and then only down to `kShort`. Without that end pieces that lie in each other at many places pushed ever harder and flew at 260 m/s;
without the shorter steps a heavy load sank through.
**A knock turns the spring, not the push.** As two that knock turn round, their spring keeps the share of what is in it that leaves the stuff's share of the speed (`depthOf`), and pushes from there on without a loss. When they
turn is known by all that pushed the two in the last small step (`Motion.gain`), and in that step the push is what still takes their speed: by itself each of a box's many places thought that it had to do it alone, and the box hopped.
Speeds live between the small steps. Where these get shorter or longer, or the scene pushes otherwise, the last step is first ended by what pushed then (`caughtUp`); without that a knock whose period was done again gave back 15 % more or less,
and a push lost its last half step.
Two ways that failed, so that nobody tries them again: to work on speeds instead of springs where something was put in (a load sinks through), and to share the last push of a knock by how stiff each place is (a box came back faster than it fell).
Three things that made pieces reach into each other where they don't: an edge of a crooked piece is walked in chords that stay by it (they reached out of the body); the sign of a distance beside a sliver, as
every cut leaves some, is taken from the solid angle of the whole skin, as a sliver's own normal is a rounding; what hangs together by joints that are no glue and begins inside of each other, a rope's end in the ball that it carries, never touches.
**A break holds as stiffly as it is wide**, up to the middle one's area. All as stiff alike, a sliver took what the faces beside it should have borne, and a tower at rest lost fifty of its joints as its scene began.
**Balls that lie in one plane share how stiffly they push**, six between them, and what doesn't touch doesn't count: a standing tower of 150 pieces went from 1/96000 s to 1/12000 or 1/24000.
Measured on an L4 beside others' work: that tower with a wrecking ball, 117 steps of 1/30 s in 13 s, .03 s a step until the hit; a vase in 70 pieces, 2 s of story in 2.6; a wall of 160 pieces that a ball goes through, 3 s in 10.

**Periods get shorter with the small steps** (`kFiner`): what goes fast is looked for as far round it as it gets in a period, and a hit made lists of a million places of which some thousands touched. A step of a falling wall takes half as long since.

**What comes next:** wind on loose things and `P.Push`; several cloths in a run; limits and motors of hinges.
