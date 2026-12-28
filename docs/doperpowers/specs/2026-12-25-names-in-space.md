# Names on things in space

> **Parent:** [Phase 1](2026-12-05-phase1-studio-visual-core.md), child `C3`. Owner: `C3-names-in-space`. Status 2026-12-25: built: the plan (`cpp/names`), the record and its bake (`cpp/eval/src/names.cpp`; what is seen: `sight.cpp`), the words (`three_d/labels.py`).

## What it is for

An author names the parts of a heart, an engine, a car or a planet that turns, and gets names that stand clear of each other and of the thing, that move calmly, whose leaders end on their parts, and that go when their part does. Names and leader lines are in 53% of 204 random moments of science films and carry 17% ([study](../ledgers/2026-12-24-science-animation-study.md)). Today `scene.camera.label` follows a point: a name whose part goes behind the body stays, points at the wrong thing, and runs into the next name.

## What films do

19 moments from 14 makers, looked at as frames (one agent's search on YouTube; I looked at four of the 19 myself; it found nothing of the BBC, Apple or a museum, and searched little there). Something named is hidden in eight, and four of those are screen recordings of 3D programs and not films.

- **Edited films avoid the case.** In 11 of 19 nothing named is ever hidden: names are off before a large turn, a cut takes them, the body goes to glass or comes apart. They come back as the movement settles (JPL, Animagraffs, Jared Owen, Nucleus).
- **Where a part is hidden while named,** the leader or its end goes faint (3), the name stays solid on top, once with the part's outline drawn through the body (2), or the name is an object in the scene and the scene cuts it (3; it looks right on a map or a floor, and like a fault elsewhere). Nobody dashes a leader, and nobody fades a name out because its part went: by hand it is too much work. The fades that they do have take 0.4 s.
- **Words stand still or ride smoothly, and the leader takes up the movement.** Two to six names at a time; eleven around a station at rest. No name was seen changing places with another.
- **They stand in level rows or columns outside the thing** (JPL, Efficient Engineer), **or loosely round it, each near its part** (Jared Owen, VOKA, Exploded Works).
- **Coming on:** a mark on the part, the leader grows out of it, the word fades in at its end, the next name 5 frames later. One name may lead to several parts.
- **Size:** capitals 1.6 to 3.1% of the frame's height, leaders 0.1 to 0.5%.

So a name that knows is no imitation: it does what makers would do if a machine did the work, and a large turn no longer has to be bare.

## The idea

**The whole shot is planned at the build, and a frame reads the plan.** What makes labels calm is knowing what comes: on which side a name should come up because its part will travel left, that a spoke will cross for only two frames, that a part will be gone in a moment. A frame's own depth knows none of that. A name placed or shown by a formula of one instant sits at half strength for as long as the camera rests with its part at an edge, and flips to and fro there when it drifts.

A bake after the other bakes (springs, steps, morphs) evaluates the scene at instants over the time the names are used, asks rays on the processor whether each place is seen, plans, and leaves for each name its place, side and strength over time. Any frame alone reads them (root `I3`). The frame loop, both backends and the kept overlays stay as they are, and a film without names pays nothing.

*Not taken:* the share of a small ball that the camera sees, by the GPU from the view's depth (gradual only by where things are and not in time; no expression can read it; the overlay's keys would depend on the 3D view). `P.LabelColumn`'s closed formula (right for marks on a plot; it cannot change sides, takes no account of what is hidden, and grows with the cube of its length).

## Is it seen

- **A place is seen** where nothing that hides stands between it and the eye, it is ahead of the camera, and it lies in the frame. An answer is yes or no.
- **What hides:** the scene's solids that are drawn at that instant, by how much each lets through on the way: seen while more than 40% gets by. So glass doesn't hide, a shell at 20% doesn't, one at 80% does, and a body that is made see-through brings up the names of what is in it. What a cutter took away hides nothing; the face that it leaves hides, and is the face of the smallest body there, as it is drawn. Each copy of a `Copies` hides (not of more than 50,000, or of more than 5,000 that move: those are dust).
- **What doesn't, and the guide says so:** shaders that draw in space, densities, drawings on cards. An author can state any name's strength by an expression of their own.
- **The part's own skin at the place doesn't hide it.** The thing hides a point of itself once that is on the far side; what the ray meets of the thing's own surfaces within a fiftieth of its size of the point doesn't count. Of other things only a thousandth is forgiven, so a thin skin over a part hides it.
- **From yes and no to a name's strength:** a gap or a flash too short to matter is left out (hidden for less than 0.35 s: the name stays; seen for less than 0.8 s, or for less than that between two ends of its leader: it isn't shown). Then a fade of 0.3 s at each end, so that the name is gone as the part goes. At rest a name is there or not, never half.
- **A name whose part moves too fast to be read goes too,** and comes back as it settles, as films do.
- **At a cut** (the camera or the thing jumps between two frames) names change at once, and nothing is smoothed across it.
- **Fixed for every machine:** instants on the frame grid, one ray a place, no clock and no chance.

## Where a name stands

**In margins** (the default): two columns, left and right of the thing, clear of the farthest it reaches while the shot lasts. Each name is level with its part or as near as the others allow. **Beside** its part, on a short leader: for a thing that fills the frame, for one that travels, and for few names.

What holds for both:
- **A name's course is made of pieces.** Within a piece it glides. Between two it goes out and comes on elsewhere, 0.2 s each. So a name never crosses another, and never runs across the picture.
- **Where to change is the cheapest course over the whole shot** (dynamic programming): a side costs by how much of the leader lies over the thing and a little by how full it is, a change costs what 1.2 s of an even choice's difference do. Changes that fall while the part is hidden cost nothing, which is where most fall.
- **In a margin** the order is planned the same way pair by pair, by how far each pushes the other and by whether their leaders cross, and is one order for all of the shot, so that no name ever has to pass another; the places are the least-squares ones of `LabelColumn` with room that opens before a name comes and closes after it went, and one filter over time smooths all of a column, which keeps every gap.
- **Beside,** each name chooses among 16 seats round its part; a seat costs by what it covers: other names, their leaders and marks, the thing itself, the frame's edge. To a seat near by on the same side it moves over in sight, unless that would take it across another name; to any other it goes and comes on again. A name that finds none for a while isn't shown for it.
- **On** its place, centred and without a leader: for places on a map. It shows where it has room.
- **A later set keeps clear of the earlier ones,** in the same margins too: what stands there already is part of the column and doesn't give way.
- **Room is kept** for a name that comes on later, so that naming one after another moves nothing.
- **The point on the part** that the leader ends on is chosen too, if only the part is given: the middle of the part where that is what the eye meets there; else one of 140 points strewn over it, by how long it is seen, how near the middle of what is seen of the part and how far from its border. On a thing that is cut open there are points on the faces too, so the leader of a layer ends on its ring. Each keeps away from where the leaders before it end, which spreads names over both sides. It stays on the material, and changes only between two pieces.
- **The leader** ends on a dot with a dark rim, passes over the thing with a thin dark edge so that it reads on bone and on black alike, and stops short of the word.

*Tried on 2026-12-25* with `cpp/names`, outside the engine, on five shots: a skull with 14 names through a full turn, swaying and in half a turn, a car with 13 through 230 degrees and in a push from far to near. No two names touch in any frame. Round the skull, in margins: no leaders cross, the fastest name moves 0.79 units a second (the frame is 8 high), and there are 21 to 31 pieces for 14 names. The car leaves no room for margins, so its names stand beside by themselves: they go with their parts, at up to 2.6 units a second, and two leaders cross for 0.2 s of the push. A plan takes 1 to 1.4 ms in margins and 6 to 8 ms beside. In margins the skull looks like a plate from an atlas that turns.

## What an author writes

As agreed with `C3-Manim-Advisor` on 2026-12-25:

```python
names = scene.camera.labels({heart["aorta"]: "Aorta", heart["left ventricle"]: "Left ventricle", heart["apex"]: "Apex"})
scene.play(P.FadeIn(names))                              # one after another: the dot, the leader, the word
scene.play(heart.animate.rotate(200 * P.DEGREES, axis=P.OUT), run_time=8)

names = scene.camera.labels({...}, around=heart)         # or named as the voice comes to them
scene.play(P.FadeIn(names["Aorta"]))                     # a name with its leader, like any object; names[heart["aorta"]] too

scene.camera.labels({skull.point_at((.2, -.9, 1.1)): "Nasal bone"})   # a spot of a thing, in its own space, that goes with it
scene.camera.labels({earth.point_at("Seoul"): "Seoul"})               # a live point that knows when it is seen
scene.camera.labels({field[17]: "This one"})             # one of many copies; `field` alone: any of them
scene.camera.labels({...}, beside=True)                  # near their parts; on=True: on their places, without leaders
scene.camera.labels({...}, hidden_opacity=.35)           # stays, dimmed; 0 is the default: it goes
scene.camera.labels({(wheel_1, wheel_2): "Drive wheels"})  # one name, several parts
wall.set_opacity(1 - .8 * names["Pump"].seen)            # `seen`, 1 seen and 0 hidden, a value like any other
```

Words are text, or any flat object. `within=` is an area, the frame less a margin unless given. The first ones have the first choice where there isn't room for all. `edge=False` leaves out the dark (behind dark ink, light) edge that words and leaders have over a picture. `scene.camera.label` stays beside it for what it does and this doesn't: a label on a stated side, that always follows and never hides.

## The record

Schema 69 (`package.fbs` `Names`, `Name`, `NamePlace`, `NameStand`; the number is given at the merge; agreed with the package's writer on 2026-12-25). **No new node kind and no new read:** a name's values are the `Value` of plain Trackers, each with one `Planned` StepClip over the scene, whose samples the build's plan writes, one a frame. So every reader, key and still-frame test that knows Trackers and step samples serves names as it is.

- `Composition.names` holds the sets in the order in which they are planned: a later one keeps clear of the earlier, never the other way round. A set says what it keeps clear of (`around`), where it stands (`Margins`, `Beside`, or `On` its place with no leader), its area and its distances.
- A `Name` is the node that draws its words (their box is their size, and while they show they are needed), its Trackers (`at`: the middle of the words; `show`: the side and how much it shows) and its places.
- A `NamePlace` is a point of a node (or a node alone: the build finds a point on its surfaces that the eye meets; of a `Copies` all copies, or by `copy` one row's), or a place by formula: Trackers for x and y in the frame, and for whether it can be seen and the room round it. That is how a town on a globe drawn in the plane has the same names (`C3-maps`). Its Trackers say where it is in the frame (`end`) and how much it is seen (`seen`), so a leader is a flat line between two values and nothing of space is worked out in a frame.
- `BakedTrackData.first`: samples cover only the time in which names are needed. `BakedTrackData.jumps`: a sample that holds until the next, inside a shutter too, so that a name that comes on elsewhere, or a cut, is never drawn halfway between two places in a blurred frame.
- **No circle.** The plan sees every value that it writes at 1. A surface's opacity may follow one. A camera, a named node or a place's Tracker that does is refused at the author's line.
- A frame alone reads the same plan as the film. The plan is made at the build, so an edit of the camera's way makes a new plan, and a label may then stand on the other side.

## What the build costs

Each frame in which names are used is looked at once, all names together, with one ray a place; at up to 24 instants 140 points a part are looked at. What was worked out for that:

- **Of a frame's scene only what is looked at is evaluated** (`Takes` in `sight.h`): the camera, the places of the surfaces, copies and cutters, whether they show, the reads of formulas, and what those wait for. Whole scenes were most of the cost before: materials, texts and pictures at every frame. Under the self-check the plan is made a second time from whole scenes and has to be the same.
- **A mesh's tree of boxes is kept by what the mesh holds**, 128 MB of them, for as long as the program runs. Scenes are built in `palladiond`, so a scanned model's trees are made at the first build and not after an edit.
- **A stage that bakes evaluates the package as it stands** (`PackageBuild::standing`), its resources where they lie, and not a file of it: every bake copied the scene's textures before, 46 MB for the car.

Building the whole package of a shot of 8 to 13 s at 60 frames a second, in a program that has built it before, on ten threads of a busy build machine, before that work and after it (the packages are equal to the byte):

| Shot | before | now |
|---|---|---|
| a scanned car, the camera goes about it | 650 ms | 171 ms |
| the same, the camera comes near | 550 | 134 |
| planets about a sun | 184 | 69 |
| a molecule that tumbles | 158 | 74 |
| the earth's inside | 144 | 47 |
| an eye cut open, 8 names | 370 | 170 |
| a ball bearing | 215 | 74 |
| one of 40,000 stones | 181 | 96 |
| one of 2,000 that move by a formula | 381 | 307 |

What is left in the last is mostly the rows, placed anew for every frame; in the car's, half is outside the plan, most of that the writing of its 46 MB file.

*Not built: plans kept between builds.* A plan depends on the whole way of the camera and of everything that can hide a part, so an edit of motion makes a new one whatever is kept. An edit of colour, light or words elsewhere, or none at all, could take the old plan; what that needs is a proof of what a plan depends on, and it would save the plan's own time, which is now less than the time in which Python makes the scene. It becomes worth it where edits stop running Python.

## Judged by

1. In every frame of the test shots and of new ones: no two names touch, none lies past the frame, in margins none lies on the thing; each leader's end is on its part; each name that shows has its part in view, against the depth of the drawn picture. A frame alone equals the film's.
2. No name moves more than 0.05 units in a frame, but where its piece begins.
3. Looked at in motion by me and by one who hasn't built it: first my shots, then an organ, a machine, a map or planet, a molecule and a cut body that I haven't tuned for.
4. The build's time as above, and a film without names as fast and with the same bytes as before.

## What new shots showed

Shots that nothing was tuned for, 2026-12-25, and what each changed:

- **An eye cut open by a sweeping plane** (eight nested solids): leaders ended in the middle of the outermost ball, inside the vitreous body. Hence faces by the smallest body, and points on faces. Now a plate of an atlas: retina, choroid and sclera each on its ring.
- **A ball bearing that runs and comes apart** (balls are copies): four leaders ended side by side on the near right. Hence ends that keep apart.
- **A wood of 90 trees round a tower:** one tree's name was led to the point where its row stands, in the ground. Hence `NamePlace.copy`.
- **A globe that turns** (`C3-maps`' `point_at`, 16 towns beside their dots and 6 lands on their middles, two sets): right the first time; towns go over the edge with their names. The only change was that a live point can be a key.

