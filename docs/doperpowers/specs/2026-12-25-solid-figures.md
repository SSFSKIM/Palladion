# Solid figures: a rig that is evaluated, and words that move it

The design of `PC`'s first slice. Written 2026-12-25 by `PC-characters-3d`. For reading by `Palladion-advisor`, `palladion-architecture-design` (record and phases), `C2-rigs` (words), `C5-3d-content` (where a skin writes its points). Status: **read by its four readers the same day, their changes in. Steps 1 to 3 are built and hold on `pc/skins`: the evaluator, the words, the second figure, the engine's own record, `P.Figure` in a scene moved by `P.Act`, and hands that take things. The guide has [a section for authors](../../authoring.md#a-solid-figure-that-acts); a new author who has only that is at work, and files (step 4) are next.**

## What it is for

An author writes "she hears it, looks up, and begins to smile", and a solid figure does it, in close-up, at the level of a film. In the study of 2026-12-24 an agent reached that level with an artist's rig in Blender: some 40 controls of its own naming, 45 minutes of learning the rig, a table of keys, and a mesh for each frame carried over. This page is what makes the same thing a script of ours, with a guide instead of the 45 minutes.

What must be true:

- **An author speaks of the figure, never of its bones.** The words are [the drawn figure's](2026-12-23-c2-rigs-authoring.md#the-same-words-for-a-solid-figure): `P.Act`, poses, expressions, `look_at`, `blink`, `reach`, `alive`.
- **An edit is a line.** The package carries the rig and what its controls do over time, not the points that come out.
- **An artist's rig moves as it does where it was made,** closer than a viewer can see in the closest shot.
- **Any frame alone,** at any moment, also between two frames.
- **Nothing assumes two legs or a face.** A rig is bones, steps and controls; "right hand" is a name that a figure's card gives.
- **Import fidelity is not native-architecture mimicry.** Matching Blender's evaluation closely (check 1) is strictly an *external-asset import contract* so artist-authored `.blend` rigs deform faithfully when brought in. It is neither a blueprint nor a ceiling for Palladion's native rig and deformation model, which is designed generally as a composable step-program and GPU deformer chain supporting code-authored procedural rigs, non-humanoid bodies, and stylized or non-Blender deformers alike.

## What the film rig is

Measured on Rain (Blender Studio, version 4; its `.blend` read by script in 5 s, `tools/figures/`):

| | |
|---|---|
| Bones | 2,166, of which 392 bend skin; 303 of those are curved ones of 2 to 16 pieces |
| What a shot uses | 57 controls moved in the study's shot; since the pelvis is one of them, 2,030 bones and all 2,349 constraints that matter move with it. So nothing is saved by cutting a rig down to a shot, and the whole is evaluated |
| Constraints that are on | 2,465 of thirteen kinds: action 457, copy rotation 453, armature 410, damped track 361, stretch to 335, copy location 278, transformation 72, and copy transforms, copy scale, three limits and four two-bone IK with poles |
| Drivers | 771, of which 762 are short formulas (89 different shapes: a product, a clamp, a power, a comparison) over a control's channel or a custom property; 205 drive shape keys, 134 a constraint's influence, 278 a curved bone's ends. None needs Python |
| Actions that a constraint plays by a control | 19, of 36 to 238 curves each: this is where the artist's face is. Moving the lip corner plays the sculpted way of thirty bones |
| Skin | shape keys first, 139 on eleven meshes; then linear blending (dual quaternions on the shoes alone); then on the head a lattice of 2 x 2 x 3 with five hooks, a corrective smooth of 1 to 4 rounds on head, scarf, top and jeans, a thickness on the top, Catmull-Clark once or twice, some edges half sharp |

So a film rig is not exotic. It is some 5,000 small, known steps in a fixed order, and thirteen kinds of them make this one.

**Measured: our own steps give her as Blender does.** `tools/figures/` holds the evaluator in numpy and what holds it against Blender 5.2.6, over the study's acting (bones at 37 of its 217 frames, points at 7):

| | Largest difference as drawn, all stages on |
|---|---|
| Head, brows, lashes, corneas | .002 mm |
| Top (sculpted folds, a thickness) | .005 mm |
| Body | .07 mm, at the right elbow |
| Eyes, teeth, scarf, jeans, shoes | .08 mm, at a few border points |
| 166 poses far beyond any acting, each control at an end | .11 mm for a bone's place; six or so curved bones that such a pose squashes to a fifth lie up to .14 rad off in their turn, not looked into |

A pixel of the shot's closest frame is .4 mm on her face (.86 m away, 42 mm, 1920 wide). So everything is under the bars set below. What the body differs by comes from the arms' two-bone solve: Blender finds it by trying and stops a little short, and ours is the exact one. (The first measurement had .26 mm there: its hands were told .86 m too low by a fault of mine, and the arms were pulled straight.) One point of the hair that the artist modelled, which the study didn't use, is off by 1 mm; not looked into.

What the comparison taught, which no reading of the rig shows: a point's place along a curved bone follows its shape keys, so it is found at every moment; an action plays only the curves of the bone's own group, where it has one; a hidden driver sets how a hand's turn is read, and in Blender shows one pose late.

## The record

**One native record, evaluated when the frame is described.** Not nodes of the scene: 2,166 of them would each carry an id, a transform and a place in the paint order that nobody reads. And not formulas of ours all through: 5,000 matrix steps are half a million scalar operations. Its *inputs* are formulas of ours.

**A program is recorded from the plain form, not written a second time.** `python/palladion/figures/tape.py`: the numpy evaluator is run once with numbers that remember how they were made, and what comes out is a list of steps. So a constraint, a driver or a word of the card is said in one place, the engine works out what was held against Blender, and the engine's part is small and closed: 24 steps over scalars (`ExprOp`'s, by the same rules) and some 28 over blocks of 3, 4, 9 or 12 doubles (a turn from angles, a product, axes made square, the pieces of a curved bone). Built 2026-12-25 for Rain's bones, shape keys, joints and lattice: with 674 of her controls told, 83,300 steps that differ from the plain form by .14 µm at most over 166 poses; recorded in 3 s.

What follows from it:

- **What isn't told is a number, not a step.** A program is made for the controls that a scene's poses, acts and trackers say, so a scene in which she only looks costs what looking costs.
- **The words go into it too:** hands on goals, the look, the lids, the face by the card. What a scene tells the rig is a pose's own controls (`brows.sad`, how much of the right hand is at the chin, where the clock is), and a hand that lies on her chin follows it at every moment.
- **One form of code runs over any program,** so many figures with one program are many sets of inputs side by side, on the card one day: a square full of people must not cost by the head.

It is in the schema (`package.fbs` `Rig`, `RigReading`, `SkinnedMesh`, `ReadChannel.RigNumber`; `resources.fbs` `RigProgram`, `SkinData` and its stages), whose comments are the contract. In short:

- `Rig`: a program, which of its inputs are told, and an expression for each; every other input is at rest. It draws nothing, and stands where the figure stands.
- `Rig.readings`: what may be read of it, by name, each so many numbers and the told inputs that reach them. A bone is read as its place, its turn (a quaternion) and its size.
- `SkinnedMesh`, a fourth source of a surface: a skin, the rig, which of the program's parts bends it, and the triangles.
- `SkinData`: points at rest and the stages in order: shape keys, joints (mixed as matrices or as turns, bones that bend by their pieces), a lattice, smoothing, thickness, points by shares of others, and the division of the faces.

**A bone in the scene is a Group whose place, turn and size read the rig,** beside it under one parent. So a letter in her hand, a hat, a camera at her eyes and a lamp that she carries are what they are anywhere else, a child of a node; nothing of the reads, the tracks or `World` had to learn what a bone is.

**What divides faces is said as the faces, and worked out when the package is opened** (`eval/divide.h`): each point of the surface as shares of the cage's, some 14 of them, all levels and the way to the limit in one table. So a package has the cages alone, what moves is only ever a cage, and whoever draws knows one kind of stage for it.

Four sentences are settled with the schema's owner (2026-12-25):

- *Whose space.* A skinned surface's points lie in the surface's own space, as the rig gives them. Under the rig it stands where the figure stands; anywhere else it is the same pose at another place, a statue of her.
- *The inputs are the only way in.* No step reads time, a node, a column or a field; what does is refused in a program. So what a bone waits for, what a frame's hash holds and what a crowd shares follow from the inputs alone.
- *A crowd.* Below a `Copies`, `values` may read the copy's row, a phase or a height of its own: one program, a set of inputs a copy. Until the engine works that out it is refused by name.
- *`boxes` never say too little.* They hold with every stage at its most, keys, lattice, smoothing and thickness included, since culling and shadows believe them.

A program and a skin lie in the package as a mesh does. Rain's act of eight seconds is a program of 2.4 MB and skins of 7.2 MB, Seed-san's skins are 2.3 MB. Should a figure's come to more than some 10 MB, they go into the store as blobs, as samples do: an edit of a scene must not carry them again.

**A bone waits only for what its own steps read.** She looks at the letter in her hand, and the letter stands in the hand: for the rig as a whole that is a circle, and in truth it is none, since the hand's steps don't read the head's inputs. The steps say it by themselves: going back from a reading gives its inputs (`waits`, which the engine checks against the program), a read has edges to those alone, and the evaluator works out that part and goes on.

**Where the points are worked out.** The stages up to the division run on the processor today (`eval/skin.h`, .6 µm at most from the plain form): 6 ms a moment for all of Rain's 44,000 cage points on one core. The card makes the surface of them, 550,000 points and a million triangles, and the normals (`engine.shapes`). A cloth or a test asks the same function for points without a frame. On the card later: keys, joints and lattice in one pass, smoothing as one table of shares, which is what many figures and eight steps of a shutter ask for.

**Nothing is kept by the figure alone.** What was worked out belongs to one evaluation, since a view may give a tracker another value: one figure, two poses at one moment.

**The stages of a skin,** in the order that a mesh names: shape keys (the ones with weight alone are touched), linear or dual-quaternion blending over the pieces of curved bones too (the stage finds between which two pieces a point lies), a lattice, a corrective smooth, a thickness, and shares of points by a fixed table. Each reads points and writes points, in the rig's space.

**What comes out are [posed points](2026-12-25-shapes-by-samples.md#the-meeting-point-posed-points),** in the form that `c5/shapes-card` has them, and nothing after that knows of a rig: a skin is a second way in which a frame's `Shape` says where its points come from, beside blocks of samples, and `engine.shapes` gets the stages before its own pass for the normals. That form has a step after another for each moment that a frame is described at, so the rig is worked out at each of them. A frame's hash holds what the stages read: the skin, the mesh, and the matrices and numbers by value; so an edit of a rig that moves nothing in a frame leaves the frame as it was.

**Points can be had without a frame.** Cloth over her asks for her points at its own moments, a few hundred a second, and before the first moment for the way from rest to it, over a time that the bake names. So no stage knows of a frame, a camera or a shutter. The cage is what is posed; making it finer is the renderer's. Until that stands, a fixed table divides it, as the artist set it.

**Where:** steps on the processor, in doubles, in one pass over the list (`cpp/eval/rig.h`; goal: under 1 ms); stages on the card, once a frame. The stages have a plain form on the processor too, which the card's are held against. Measured 2026-12-25 with an act of eight seconds, words included (`tools/figures/waiting.py`; hands to her chin and in a wave, looks, a laugh, breath): Rain 78,538 steps with 65 inputs that move, 1.26 ms a moment, 2.6 MB, .16 µm at most from the plain form; Seed-san 1,666 steps, .013 ms, 65 kB. From one frame to the next 95 of 100 steps come out new, since breath and unrest reach nearly every bone: working out only what changed is no gain while a figure is alive. What is left to gain: the ends of bent bones' pieces and the mixing of two matrices (a third of the time), and places used again, since the row is 4 MB.

## From an artist's file to the record

- **From Blender:** a script that runs inside Blender once and writes a *figure file*: program, skins, materials' pictures, controls. Neither building nor drawing needs Blender. A constraint, driver or modifier outside the list is named with the bones it reaches, and the import stops unless told to go on without it. The list grows by what the next rig asks for.
- **From glTF and VRM:** the same record with few steps: bones, skin, shape keys. Such a skeleton has no controls, so the import adds ours (two-bone solves for arms and legs, a chain toward a point for back, neck, head and eyes). VRM says which bone is which hand, names its expressions and says how its eyes look; its constraints are three of our kinds.
- **The card.** A figure file has a card beside it, a short text that a person or an agent writes once per figure and that every author after them needn't know: which controls are "right hand", "head", "eyes"; which way is forward, up and aside for each; what stands for each face control below; its places ("mouth", "right hip"); limits. An import drafts it (VRM fully, a rig by the names of common rig makers), and the sheet of controls shows where the draft is wrong.

## The words, and what lies under them

Four layers, each of which an author can speak to, each defined by the one below:

1. **Expressions and features,** the drawn face's own names: `{"happy": .6}`, `{"brows": "afraid", "eyes": {"wide": .5}, "mouth": {"smile": .7}}`. An expression is the same pose of features for both kinds of figure; one table.
2. **A feature's shapes** (`wide`, `smile`, `glad`, `low`, `press`, ...) are for a solid face poses of layer 3, one table for all solid faces, and a figure's card may give its own.
3. **Face controls:** the 52 names that ARKit gave and that captures, VRM characters and speech tools share, and beside them what they lack: a lid that turns, a lip that rolls by its side, the ring round the eye, the tongue. A face with these shapes needs no card for its face. A face with fewer says so: "this figure has no `sneer`".
4. **The figure's own controls,** by the artist's names, documented by pictures: `girl.control("ACT-Lips_Corner.L").shift(...)`. For the last correction, which film always needs.

In the engine `girl = P.Figure("rain")` is a `Posable`, what a drawn figure is but for being a layer (`rig/posed.py`), so its controls are `ValueTracker`s, and `P.Act`, `P.mix`, `|`, `.mirrored()`, `.only()`, words of the narration as moments and `animate` hold as they are. New for both kinds, settled with `C2-rigs`:

- **`look_at(thing, head=.8)` as people do it:** the eyes go in two or three frames, a lid with them, the head sets out later and arrives later while the eyes turn back into it, a blink on a large turn. Of time alone, so it is worked out at any frame. One function of numbers that drawn and solid heads both call. In a pose it is `{"gaze": {"at": clock, "head": .3}}`, and a moment without `gaze` leaves it (settled with `C2-rigs`).
- **An act may lead or trail by part:** `P.Act(girl, {...}, overlap={"eyes": -.1, "brows": .12, "mouth": .3})`. The names are any that a pose may say, and it works for features today; a lead (below 0) is being repaired. That was half of what made the study's girl alive: brows 3 to 5 frames after the eyes, the mouth after the breath.
- **`alive`** for a solid one: breath in chest and collarbones, small moves of the eyes, blinks, a held head that isn't still. Of time and a seed, a value of its own that is animated.
- **Where a limb points,** in the body's own directions, as the words' page has it.

```python
girl = P.Figure("rain")
girl.sheet(path="words.png")                                         # a picture of every word she knows
act = girl.act({0: BENT_OVER_IT,
                1.6: {"brows": {"sad": .6}},
                4.4: {"gaze": {"at": clock, "head": .3}, "brows": "up", "eyes": {"wide": .5}, "mouth": {"oh": .2}},
                (5.5, 7.3): {"mouth": {"smile": .8}, "eyes": {"smile": .4}, "head": {"tilt": .2}}}, seconds=8)
act.strip(4, 7, .125, path="strip.png")                              # and what it does, moment by moment
```

"She looks up earlier, and smiles less" is `4.4` to `3.8` and `.8` to `.5`. `P.Act(girl, {...})` plays the same poses.

**As built in step 2** (`python/palladion/figures/`; the study's shot in these words is `tools/figures/apprentice.py`, one act for any figure that stands is `tools/figures/waiting.py`):

- **A moment is when a thing has arrived.** The change before it takes at most `within` seconds, by part (eyes .16, brows .3, mouth .42, head .6; hands .3 to .9 by how far they go), and until it begins the part stands still. Keys alone, as most tools play them, drift from pose to pose, and that was the largest difference between a puppet and somebody. A moment as a pair, `(5.5, 7.3)`, says when a slow change begins. `overlap` gives how much later than the eyes each part comes.
- **Hands and feet are put on things,** never turned by joints: `{"right hand": {"at": "chin", "with": "fingers", "palm": "back", "point": .5}}`. `at` is a place of the figure's own, which goes with it, or a point of the scene. `with` is what of the hand lies there: palm, fingers, pinch, wrist. Without `fingers` or `palm` the hand goes on as the arm does. `"right elbow": "out"` where the usual way won't do.
- **A look** sets out with the eyes (two to three frames), the head after them by its share, a blink where the turn is large. Past what the eyes reach the head helps, so an eye never turns out of sight. What asks for more than a neck has takes the trunk along (`figures/figure.py`, `_comes_round`, `_steps_round`; `rig/looks.py`, `Look.bodies`): the chest from some 50 degrees on and the hips of one who stands from 60 on, a little after the head and for longer, so that a head goes to its limit and is then carried on. A little way round the foot behind turns on its ball. Further round it is two steps, one after the other: the foot on the side it turns to, then the other round it, each with the weight over the one that stands. How far a step is on its way is read from how much of each look there is, sooner for the one foot and later for the other by which way that look turns from what else there is, so every moment is still known alone, there and back. What it goes on looking at the head takes on more and more (`Gazes.stays`, up to half as much again as its share). What is behind the back is looked for on the side that was nearer as the look began. A planted hand holds back, and who sits or walks turns the chest alone.
- **`alive`** is breath, blinks of its own and small moves of eyes, head, chest and brows, from the figure's name as a seed, and how it stands (`figures/standing.py`): on one leg, hips and chest tilted against each other and the head upright over them, the other foot set a little ahead and turned out with its knee loose, one arm held in more than the other. Every five or six seconds it changes, by two small steps: the free foot comes back, the weight goes over, the other foot is set down. A minute of that is worked out from the seed and read as a table without a seam. A walk takes each foot from where it was set with its first step and gives it back with its last (`own`), so nothing slides. One on four legs leans over to one side and the other. `blinks=(2.5, 6.4)` places some; `blinking=0` leaves only those.
- **The body goes along.** Chest and shoulder go after a hand by how far it reaches, and the chest after a head that turns far; the hips sit on a thing (`{"hips": {"at": stool}}`), and feet that nothing is said of stand under the knees; hair and scarf hang (`[hangs]` in the card). All of it is worked out from the moment alone; what swings is the next page's.
- **A raised hand beats time** (`rig/speech.py`, `beat`): it comes down a little with each stressed word, some hundredths of an arm, and up a little before. Only a hand at a mere point of the scene does (`Goal.point`): with a star between two hands a first form of it dipped one through the light. Fingers that hold nothing lift now and then. Nobody blinks by themselves while their eyes are wide, nor twice in a third of a second.
- **What lies in a mouth is darker to the back** (a card's `inside`, `stage._shut_in`): teeth and tongue come from their pictures times how far behind the front teeth a place is. Lips and cheeks shut the light out there, and no lamp of a scene knows it; before that the last lit tooth stood before a black gap like a fang.
- **A hand has weight** (`figures/figure.py`, `Carried`, `_reaches`, `_limbs`, `_by_how_far`). An outside judge missed that most in the first talking film. From stop to stop a limb goes by a curve that is fastest at two fifths of its time and comes in slowly. How long that takes follows from how far it goes, .3 to 1.1 s. Beside how much of each place a hand has (`("on", goal)`) an act says how fast that changes (`("rate", goal)`), so its pace is known to every moment alone: from it come what the body is ahead (shoulder and chest go by where the hand will be a sixth of a second later), a bow of its way that grows with the square of the pace, and a wrist that leads while the hand hangs back. A line that is traced slowly stays straight. As an arm rises its shoulder rises with it. The hips go a sixth of the way that shoulder and chest go after a hand, over feet that stay, so that a reach begins in the legs. Between two places far apart it goes round the shoulder by even angles. The rate is 0 at each stop, so what is held, taken or handed over is where it was. What a hand is on counts for all of it, and no name says two: a trunk or a tail has the curve too.
- **The whole body goes for a hand** (`_goes_for`, before `_reaches`). Told to be where its arm doesn't get it, a hand used to stretch the arm (Rain's rig allows more than twice its length) or to stop short. Now what is missing, from the shoulder to a little less than an arm's length from the place, is given to the body in one closed form: a lean to that side, shared by hips and chest, that grows with what is missing ahead and below; the hips then go where the lean leaves the shoulders short, back over the feet as it bows, down as the knees bend, up as the heels rise, each up to what a body does. Both hands' wants are weighed by how much each lacks. Nobody who walks does it, and who sits only leans. It is a function of the moment, as all else here, so a hand that leaves for the ground takes the body down with it and brings it back. Such a way takes up to 1.7 s. No arm is ever more than a fiftieth longer than it is.
- **A hand closes on what it takes** (`grasp.py`, `stage.Figure._fits`). As an act is made, the hand's place at the moment it is there gives where the thing's middle and its size lie in the hand; each finger is curled from flat until its skin meets a rounded box of that size, a pinch until the pads are as far apart as the thing is thick between them. It comes open and closes in the tenth of a second in which the thing is taken. What a pose says of the fingers itself stands. A thing that is pinched is held at the end that the palm looks at, no deeper than the pads are long.
- **A lamp by where a face looks** (`figures/lamps.py`, `Figure.lamp`): C5's comparison of three faces found 45 degrees from the face's own front, on the camera's side, best or as good as any. It is an ordinary lamp with numbers, worked out at that line of the script.
- **Light in the eyes** (`figures/glints.py`): what a clear mesh of the card mirrors is seen (`clear`), and besides each eye has a bright disc where the lamps before the figure would show themselves to the camera, held inside the iris, as bright as those lamps make a white thing: `eye_light`.
- **What a face hasn't is said, and the rest plays:** "this figure's face has no `mouthLeft`" is a warning, so one script serves several figures.
- **`view`:** a sheet or strip `of` the face, the body, a hand or a place ("mouth").

**As built in step 3** (`figures/stage.py`, `figures/holding.py`):

- **`within` and moments that are pairs are `P.Act`'s** (`rig/pose.py`), for drawn figures too; a solid one has the times above unless told.
- **A program is made for what is said, not for how much or where.** Goals that lie in the scene are inputs by number, so an edit of times, amounts and places meets the program of the run before, which is kept with the skins under the cache (`results/figures/`). Rain's scene takes 12 s to build the first time and 2 s after such an edit.
- **`girl["right hand"]`** is a group that goes with a part: a hat, a pen, a camera's `look_at`. It reads thirteen numbers of the rig, a place, a turn, a size and how far it leans, the last only where the bone ever does.
- **Two who look at each other** would be a circle, so a part has a twin that is where it is but for what is looked at, and a look goes by that where its goal looks back.
- **`{"right hand": {"at": cup, "holds": cup}}`.** The thing keeps its own place, turn and size, which the author goes on animating, and lies in a group put round it when the timeline is compiled. That group follows the hand from the moment it arrives, and from the moment it lets go stands still where the thing was put; how the thing lies in the hand is worked out by the build in the frame at which the hand has arrived, from where both then are (`Held._kept`, a step as the springs are), so nothing jumps, whatever else moved the thing or the figure on the way. A script's plain read uses what the act could know when it was written. While a hand holds something, `at` says where the *thing* goes, turned as it was taken: a cup is lifted to the mouth and put down upright by two poses. Each hand has a record of its own for a thing: its takings by number, how the thing lies there, where it took and left it. In the film a hand has the thing from the frame in which its taking is another than in the frame before, whichever act of whichever play said so; so two figures hand something over by two acts of one play, begun together or one after the other. A script's own reads go by the numbers, which are those of the plays and their seconds. Where a pose puts what is held, the hand goes to where that brings the thing, as the hand is then turned. A drawn figure can have the same word by the same record.
- **A wrist bends as wrists do** (`Figure._at_ease`). A pose that points fingers where the lower arm doesn't lead has the elbow go round for it, and of what is left beyond some 65 degrees a third is given. Two authors in three had written a hand no arm could hold.
- **What hangs comes after** (`Figure._swung`, `figures/figure.py` `_hangs`). A chain of bones, a ponytail, a braid, a scarf's end, gives way to the ground bone after bone and keeps out of the round places that the card names (head, nape, back). From there each bone is thrown aside by how far a point on its way is behind where it would be, which comes after on a spring in the scene, by the drawn figures' own mechanism: the build steps it once a frame over the film and the package has the samples, so a frame stays a function of package and time, and a rig is worked out no longer than before. No circle comes of it, since where the chain hangs waits for no throw. What is put elsewhere in an instant takes what hangs along. A VRM's own springs and the balls about them are drafted into the card. The word is the drawn figures', `loose={"ponytail": P.Spring(1.2, .2)}`. **Arms that hang, and limbs of its own of which nothing is said, come after the same way** (`Figure.swinging`, `ARM_SWINGS`). What such an arm comes after is the body as its looks have it, before it goes for any hand: a hand may be on a thing that the other one holds, and would otherwise wait for itself. As it walks a figure swings its arms, and is thrown by a fifth.
- **A portrait's three lamps** are what a scene with a figure gets where its author states none (`core/lighting.py`, `PORTRAIT`): the clean set's key stands behind a face.

**The same act by two figures.** Rain has some 40 face controls of an artist's rig and hands that follow a control; Seed-san (a free VRM figure of VirtualCast, 43 whole shapes for the face, plain bones) has none. `figures/vrm.py` reads the file in 4 s, bends its arms and legs by our own two-bone solve, and drafts the card from the names that VRM, ARKit, VRoid and this maker use, and from where its shapes move the face. The drafted body, hands and places were used as they are; its part for the face was gone over once by looking at a sheet of every shape. Both play `waiting.py` unchanged. What did not carry over is a body bent far by angles over a bench: with other proportions the same angles end elsewhere, so such a pose is written for its figure.

**A desk lamp** (`tools/figures/lamp.py`: a plain glTF of eight bones, and a card of twenty lines) is a figure like the others: `hips` is its foot, `chest` and `neck` its two arms, `head` its shade, which does all of the looking since its eyes reach nowhere. It finds a marble, leans down to it, jumps back as it rolls off and looks after it, by the words that Rain has; its cable swings by `[hangs]`, and the light in it is a lamp added to `lamp["bulb"]`. No step, word or line of the engine was added for it. What it showed: a figure without a face shouldn't offer expressions (`words()` leaves them out), and what glows in a file is taken as glowing and throws no shadow, or the bulb would shut in its own light.

**Limbs of any number** (`figures/limbs.py`). Hands and feet are what a person has. A card's `[limbs]` names what else a body puts somewhere, each a chain of bones from where it hangs to its end: a creature's four legs or eight, a trunk, a tail's tip, a machine's arm. All joints of a limb open and close by one number, each by its share of how it is bent at rest, so a hind leg of three parts folds as it is built and an arm of eight reaches in a bow; that number is found by a few steps of Newton's from one side, so the limb stays a function of the moment and a stretch of the program. The plane that it bends in comes round by the shortest turn of the limb from rest: a way fixed in the body flips the joints as the limb swings through it, which a trunk does. `stands` keeps an end where it stands while the body moves. A plain model has names for its bones that say nothing to a program, so its card starts as the list of its bones with their places, and a person or an agent writes the rest: a fox from the Khronos samples (24 bones, no controls) crouches, sits, bows, wags and gives a paw by a card of 25 lines. A foot is put on its sole, on top of a thing.

**A line is spoken** (`P.Says`, `P.Hears`; `narration/sounds.py`, `rig/speech.py`). The goal is that a figure says what the film's voice says and is believed with the sound on or off, and that no author poses a sound.

- **Sounds and when.** What the provider returns beside the voice has the time of every letter. A word's sounds come from a dictionary (English) or from its spelling, are laid beside its letters and take their times. Without the letters' times, as in a rehearsal, they share the word's. The voice itself has the last word on when lips meet: a p or b is where it falls silent.
- **Lips.** Each sound is a pose of the mouth's shapes, "ah" to "kk", with a hold of its own on jaw, width, lips and their meeting. A place between sounds is the mean of its neighbours by hold and nearness, so a vowel said quickly opens less and rounding is there before it is heard; m, b and p hold the lips' meeting and the jaw so firmly that they shut beside any vowel. The jaw goes down as far as the voice is loud.
- **The body.** Breath before a phrase, head and brows on the word it leans on, a blink at its end. Who hears is held stiller. What the hearer understands is the author's, on a word of the line.
- **In the package** a line is tables of a few numbers, 120 a second, that the figure's own face controls read, under whatever the poses say. The figure stays live: a smile over a sentence is a pose, and another take of the voice moves everything that hangs on its words.

**It walks** (`figures/walking.py`, `P.Walk`). The drawn figures' steps are used as they are, `rig/walk.py` for two legs and `rig/paces.py` for four and more, with all their moods: a profile of the figure is made from its own legs, soles (from the lowest points of its skin about each foot) and back, and the steps are worked out for that. What the round needs besides is added there: a way over the ground through any places; a turn before and after it, on the spot where it is large, with a foot opened and the other put beside it, and on four legs a bend as wide as the body needs; each foot put down at its place on the way, turned as the body will be over it, and kept there; the weight over the leg that carries; hips and shoulders that turn and hang against each other. How high the hips are is the walk's own here, and not the drawn figures', whose knees stay bent so that a flat drawing reads: a leg lands straight, gives in the next sixth of a step, and carries the hips highest over itself, by the lengths of these legs and the gait's `bounce` and `crouch` (a run keeps the drawn way). The weight goes over the foot that stays a fifth of a second before the first one leaves; a turn goes from the head over the chest to the hips; and hips and chest go on by a few centimetres as the feet have stopped. A fresh judge of movement alone, who was told nothing, named what was missing of these. Two pairs of takes went to judges who weren't told which was which: walk and head as they were got 5 of 10 for television, the weight alone, with a neck that still broke, 4, and both mended 5 against 3.5. A walk moves the figure's own node (place and angle) and some thirty values of its body, all columns of one table over its own time, 120 rows a second, so a frame knows it alone; at its last row all but the place are nought, and nothing of it is left. What a pose says goes on top: arms swing as far as they hang. Tried on Rain, Seed-san, the elephant and a fox at a trot, whose cards needed no word for it.

**It sits down and stands up:** an act in which the hips come to a seat has two values of its own, worked out with its ways (`Figure._sits_down`): how far the trunk bows, before the seat is reached or left, and how far it sinks as the seat stops it, for one who sits down comes onto the seat without slowing. The feet stay where the knees will be over them, and hands that hang lie on the thighs while it sits; `P.Walk(..., facing="away")` stops where that is so: it turns further off, clear of the seat, comes back the rest of the way as it turns, and looks back at the seat over its shoulder, chest, head and eyes. `walk.there` is the second at which the last foot is down, from when on it may sit; a walk may begin in the last part of a rise (`RISES`). Hands that hang lie on the knees of one who squats, too (`_knee`).

**What an author sees** is half of what this makes: learning forty controls by trial was the study's dearest hour. `sheet()`: each word the figure knows as one picture. `strip(start, stop, every)`: consecutive moments with the names and values of what moves under each. Only a run of frames shows timing, and a number alone read as fright. Made with plain light by the processor, without a card, a daemon or the scene. Measured on a machine that others kept busy: 53 pictures of Rain's face in 21 s, ten of a whole Seed-san in 2 s, one of Rain in 5 to 9 s. The goal of two seconds for the first is step 3's, where the rig is native.

## The first slice, and how it is judged

1. **Points against Blender (external-asset import fidelity check).** Every bone and every point of the head, eyes, lashes, brows, body, top and scarf, over the study's 217 frames, and each control at both its ends. Bar: the largest error under a tenth of a pixel in the shot's closest frame, which is .04 mm on the face; elsewhere under .2 mm. A viewer can't see ten times that; the bar is set where an error of method shows and rounding doesn't. This checks faithful import of an artist-authored `.blend` rig and never caps Palladion's native rig or deformation model.
2. **The study's shot again,** eight seconds, by the words above, drawn by the engine beside the study's own frames, and shown to the owner at playing speed. Carried in as they are: her shirt, which was simulated. Her hair is grown once and bound to the head, with a little lag of its own by a formula; whether that is enough is decided by looking.
3. **A new author** (an agent that has our guide and nothing else) makes another eight seconds with her in under an hour by the clock, waiting for machines not counted. Judged on consecutive frames by somebody who didn't build this, then by the owner. Then the two edits, each a line.
4. **A second figure of another kind** (a free VRM character) does the same script with the card that the import drafted. It is taken in as soon as bones and shapes stand, in step 2 and not at the end, so that the words don't become Rain's.
5. **A figure that is no person,** a desk lamp that looks and shrinks back or a bird, by a card alone: no new steps.

## In steps

| | What | Needs |
|---|---|---|
| 1 | The script in Blender; the evaluator in numpy, all frames at once; bones, then points, against Blender | nobody |
| 2 | Built. Card, face controls, shapes, look, blink; sheet and strip; the shot again, its frames worked out in numpy and handed to the engine as the study's were: the road until 3 stands, for this shot only | `C5`'s step 1 of shapes by samples; `C2`'s `rig/` module |
| 2b | Built. The VRM figure by the same words | 2 |
| 3 | Built: the tape and its steps in C++, held against 1; the record in the package; `P.Figure` and `P.Act`, with `Posed` parted into what owns values and what is a layer; stages up to the last shares on the processor, the surface and its normals on the card. Left: all stages on the card in one pass, skins in the blob store, pictures that let light through, normal maps | schema (steward), `gpu-driven-rendering`: the node that writes posed points |
| 4 | A `.glb` or `.vrm` becomes a figure by a command (`python3 -m palladion.figures`), with a card that is drafted or lists the bones. Left: its own animations, morph normals, several skins that share bones by different rests | 3; `C5`'s import of files |
| 5 | A new author made Rain act in 16 minutes. At work, from the guide alone: one with a creature whose card is theirs, one with two figures who react to each other | 2 to 4 |

The numpy evaluator stays as the oracle, as the full path stays beside the frame program, and answers what a script asks while it is written ("where is her hand at 3 s").

**After the slice:** cloth and hair by `P3-simulation` over her posed points; correctives learnt from an artist's poses.

## What I need from others

- **`palladion-architecture-design`** (agreed as a direction): the two tables and the read channel above; proposed by fields 2026-12-25.
- **`C5-3d-content`** (agreed): the constant part is `ShapeMesh` on `c5/shapes`; a skin's weights are a resource of their own by the build's order of points; normals come from its pass over any posed places.
- **`gpu-driven-rendering`** (agreed): finer triangles are its [triangles by the picture](2026-12-25-triangles-by-the-picture.md) (on `c12/n4-dense-shapes`), where a figure's cage answers for a place by constant weights; our last product is the posed cage, and `tools/figures/divide.py` is the exact surface that it is judged by. Open: where a compute stage of ours writes `posed.points.v1`.
- **`P3-simulation`** (agreed): a garment's contact is held against the cage divided once, at its places on the surface, with a gap of .7 mm (the middle of such a quad lies off the surface by up to .61 mm on her body, .39 at 99 %, in two poses).
- **`C2-rigs`** (agreed): `Controls`, `Pose`, `Act` as the base for both; `Posed` parted into what owns values and what is a layer; `EXPRESSIONS` in a file that both read.

## What shows the reach next

Rain's eight seconds are the first proof, not the measure, and the lamp shows that nothing asks for a person. What neither shows: bodies and faces far from hers (a heavy old man, a child, an animal, a thing with a face), feelings that no still shows, and two figures who answer each other.

**Judged by an outside eye** (2026-12-25): two new authors with the guide alone made a hand-over between Rain and Seed-san (46 minutes) and a small elephant of an author's own model that shakes an apple from a tree (58 minutes, 45 bones, a trunk that takes the apple). A judge who was told nothing read both stories beat by beat and found the thinking ahead of the bodies: what looks at what, and when, was right, and where things touch or carry weight it broke. What was the engine's in that is mended: hands and wrists, what a limb carries, a trunk that flipped, hair thrown four times too far. What remains is in the list below, and the guide's part, that the body thinks too, is in the guide.

**The talking films** (2026-12-25 and 26). `circle`: Rain explains the area of a circle to Seed-san. `caught_star` (`examples/`): a scene of five lines. Judges who had seen nothing before gave the first of them 5 of 10 as television and 3 as a feature film; after hands off the drawing, a proof that is seen and a listener with one line of thought, 6 and 3.5. All of them name the same limits, in this order: a face whose brows lie under hair and whose lids and cheeks do little (Seed-san's, made for another purpose); bodies that go too little with what the arms do; places without a place. Speech bought for these tests, of the 5,000 credits that the owner gave: **54** (36 for five lines, 87 characters, 2026-12-25; 18 for one line in three takes, 2026-12-26).

**A fourth author** (2026-12-26), an agent with the guide alone, 47 minutes, 30 of them waiting for the machine: `examples/behind_the_tag`, 24 seconds in nine shots. The edit asked for afterwards was one line. Its 26 points are the work list below, what a viewer sees first. Next measure: two more authors, one story with two figures and one with an animal, filmed as they come, and what is left on their lists.

**A fifth and a sixth author** (2026-12-26), agents with the guide alone, 74 minutes each, 55 and 35 of them waiting: "The Lantern", 30 seconds, twelve set-ups, Rain and Seed; "The last apple", 30 seconds, eight shots, the elephant. A client's edit was 7 lines and 8. Their lists are under "Open".

## Open

**From the fourth author's list.** Mended: a neck turned and bent too far, hands and what they hold in one's own head, a scarf in the chest, eyes bright in the shade, a walk to a seat for one who stands before it already, a finish beside a thing that leaves and comes back, and the guide where it was wrong or silent. Left, in this order:

1. Where strap and scarf part as an arm reaches, one sees into the shirt; a shoulder that reaches far is lumpy.
2. A face from above or lit from below: a brow that is up reads as a frown, and folds at the cheeks are hard.
3. Turned solids (`SolidOfRevolution`) and other small round things show their facets in a close-up: `three_d/shapes.py`, `sides_for`, counts for a picture eight units high. C5-3d-content has it.
4. Two spots of light in one eye: the lamp's own image beside ours.
5. What nothing but the fill reaches, the inside of a hand, is nearly black: light thrown back by what is near.
6. A palm over the mouth reaches up to an eye. (At chin and cheeks it is the fingers now, which leave the mouth free.)

**From the fifth and sixth author's lists.** Mended: a limb that is let go (`{"trunk": None}`), Seed's big arm as a limb, own limbs on a figure with hands, the guide's `cut` with `at=`; a far reach, for which the whole body goes now, and no arm is longer than it is (`_goes_for`); a hand that closes on what it takes as far as that is thick (`grasp.py`); a walk whose first step to the side is short. Left, first what a viewer sees:

1. A trunk's tip doesn't close round what it takes: an author curls it. As one takes a thing from another's palm, fingers go into that palm. In a deep squat the other hand hangs, where it would lie on a knee, and a ponytail goes up over a head that is bowed right down.
2. Seed's face says little: its fringe covers the brows, its file has few keys, and none for brows that slope. The mouth is a black hole in the dark.
3. Lids that go down with a look take a wide eye's joy away (elephant: "excited" reads as sleepy); a card's expressions may answer that in the figure's own words now. Shut eyes of the elephant are blank balls, and its eye comes through the lid with the head bowed: the model's.
4. A walk always brakes: no arriving at speed, no running into something. A crouch by `"hips"` goes down all at once.
5. A small face in a wide shot has dark sockets: no light in the eyes at that size.
6. Solids that move through a figure's limb: `keep_off` is for hands.
7. "A look behind him didn't hold in the play after a walk with an act": found by a review and mended. Which way round one looks at what lies behind it is settled as the look begins (`Gazes.sides`) and stays until nothing of the look is left, through the plays after it too.
8. The guide lacks a table with pictures of `by`, `with`, `palm`, `fingers`, and how a hand's own directions lie. `"blink": False` wants a gaze.
9. `P.Copies` by the ten thousand before a low camera can hold a shared card too long (the run ends with "failed" alone).

**How it moves, from judges who didn't know which version was which** (2026-12-26; two wait and hear something; one walks, sits, rises and leaves). The first judge gave 3.5 and 4.5 of 10 against finished studio work. After a stance on one leg, turns by steps, arms that come after, and one movement that goes into the next, a second judge gave the wait 4.8 against 3.5 for the version before, 88 % sure, and the walk 4.3 against 3.8, 62 % sure. Different judges, so only the pairs compare. Answered since, and not judged yet: a turn of up to 40 degrees is one step that opens the feet and not two that close them, a turn at a seat begins with the foot on that side so that no ankles cross, weight goes over more often, arms hang longer and a big arm is thrown further, a walk lifts its knees less. Built after that from the second judge's list: a word for a start (`"startled"`), a hand that takes its time to a face, one who rises breathes in, comes up at the shoulders and draws a foot back first, and a head that goes on coming round to what it looks at, which until then only an act looked at alone had and no film. a trunk that leans against a heavy limb of its own as that swings out. Left: who sets out has the hips over the standing foot only as the walk has it.

**Where the structure caps what a film can show** (an audit of 2026-12-26 for the owner names the first three; none is a sample's gap, each opens a domain). These are the next records and not mends:

1. A figure comes from files: a VRM, a Blender export, or a rig that a script writes as glTF first (`tools/figures/lamp.py`). A builder in Python (bones, a skin or parts that go with them, limbs, what hangs, faces if there are any) makes machines, creatures and puppets of a script's own without a file between. The record it fills is the one that both readers fill, so it is a third writer and changes nothing behind it.
   How it is to be made (provisional, from a reading of what each consumer asks of a file):

   ```python
   crane = P.Figure.made("crane",
       bones={"base": (0, 0, 0), "boom": ("base", (0, -.05, .5)), "stick": ("boom", (0, -.6, .9)), "hook": ("stick", (0, -1, .5))},   # each from its parent, at rest, in the scene's metres
       parts={"base": P.Box(.6, .6, .3), "boom": [rod, plate], "hook": iron},      # any solid, light, text or group, where it is at rest; it goes with its bone
       skins=[P.Skin(tube, along=("tail 1", "tail 2", "tail 3"))],                  # what bends: a mesh whose points go with the bones that they lie along
       limbs={"hook": {"bones": ("boom", "stick", "hook")}}, body=..., eyes=..., places=..., own=..., hangs=...)   # the card's tables, by their names
   ```

   - A part is a solid of the script and stays one: it hangs from the bone's frame in the scene as what is added to `crane["hook"]` does today, with its material, glow, picture and lamp, and is animated as any other. So the renderer learns nothing new, and what a figure can be made of grows with all that the SDK can draw.
   - What the engine and the rehearsal ask of a figure's file is little: a name, a key of what it is made of (for what is kept between runs), the bones, the skins, the card's tables, looks and pictures. That becomes a stated protocol, `FigureFile` one of its two makers. Parts are in it as rigid skins that the scene leaves out, for they say how thick a leg is, where the ground is under it, and what `strip` draws.
   - `P.Skin` weighs points by where they lie along a chain, blended over a length at each joint: a tail, a sleeve, a trunk, a stuffed leg. Weights of one's own are taken as an array.
   - The lamp of `tools/figures/lamp.py`, written so, is the check: the same bones, card and act, and the same places of all its parts.

2. The card asks for `hips` and names a body as a person has it. What all figures share is a tree of bones, limbs with an end, what it looks with, what it stands on and what hangs; `hips`, `chest` and the face are one vocabulary over that. The engine under it knows limbs by any name already (`limbs.py`, `Limb.stands`), so the vocabulary can become a layer that a card may leave out.
3. A walk is of pairs of legs. Of what goes some other way (three legs, wheels, wings, fins, a snake) only the path along the floor is there. The general thing is a way through the scene with a pace, and a gait as a function of how far one has come, which legs in pairs are one of.

- In a timeline written as one (`scene.timeline = ...`, no plays) an act after another ends up to 5 mm from its last pose: it doesn't know how the one before leaned (`figures/tests/test_ways_to_act.py`, the one way that is expected to fail). Acts that are played are exact.
- What a figure keeps off (`girl.keep_off(table)`, `round_box`) is a box as it stands at the act's line, for its hands alone: a lower arm may still go through an edge.
- Weight: a creature that rears, charges or lands has only what its author says of hips and feet. A walk that ends on a hillside stands as on level ground, one that broke off can't be gone on from, a group that is moved while its member walks is refused by the build, and who is to sit where no walk has put it slides its feet there.
- Colours by a model's points are left out, with a word about it.

- Where figure files are kept (Rain's `.blend` is 67 MB, what we need of it some 10): with the other example models, by hash.
- Whether small drawn rigs ever become the same record. Not needed: 40 joints as formulas cost .29 ms a frame.
