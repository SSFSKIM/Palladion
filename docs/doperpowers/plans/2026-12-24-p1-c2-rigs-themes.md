# C2, Rigs and Themes: execution plan (2026-12-24)

> **Cites:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C2`, its **Rigs** and **Themes** items and the owner's rulings of 2026-12-23 beside them. What an author writes is agreed with `C3` in `docs/doperpowers/specs/2026-12-23-c2-rigs-authoring.md`; the engine member it stands on is `docs/doperpowers/specs/2026-12-23-linear-outline-design.md`.

## Purpose

An agent that writes a film needs figures that act: that stand, turn, walk, reach, wave and look, drawn by any hand or by an image model, in motion that reads as animation and not as a puppet's. The owner set the bar at 2D feature film, not at explainer video. When this is done an author gives a figure's drawings and joints, says poses and moments, and gets that; and a theme changes a scene's colours, lines and type without touching what is in it.

## Where it stands at the pause (2026-12-29)

The owner paused new work on 2026-12-28, to look at what has been made and to think the roadmap over. What was in hand was finished; what follows was begun or designed and waits. Their two verdicts of that day (in "The shot that judges them") put the basics of a body first: what it does by itself while hands and feet act.

**Handed in for the 55th landing**: heads and bodies that turn whole, with the other half made by the figure; cloth and straps that hang over things; feelings that change and ways of walking; contact of any part of a body; hands in hands, on wrists and round things; smooth borders where a bent picture folds, and cast shadows that grow softer (these two through `c2/55`, which joins when it is proven on the cards).

**Built, in no landing**: `c2/answers`, the body that answers its limbs ([design](../specs/2026-12-28-c2-body-answers-design.md)). An author says what the hands push, pull or lift; feet, hips, back and head do the rest, in balance and in the order of its cause.

**When work goes on, in this order:**

1. `c2/figures-55`, or the main that holds it, merged into `c2/answers`; then older scenes with `answers=1` beside what they were. Whether figures answer by themselves is decided from those pictures.
2. A turn that goes part after part by itself: eyes, head, chest, hips, the feet in steps ([design](../specs/2026-12-28-c2-turns-design.md), with what recordings of people show). It comes before the other two because the plain turn that an author writes without knowing more still looks poor. For the owner's eye: how far the parts are pulled apart, 1.0, 1.4 and 1.8 of the recordings, side by side.
3. What somebody feels in shoulders, breath, stance and free hands, and a figure that stands still and is alive ([design](../specs/2026-12-28-c2-feelings-in-the-body-design.md)).
4. The cost of a contact: about 2 ms of a frame for each, where its page allows .1.
5. A hand that takes what hangs from its own figure (keys on a belt); what is known of it stands under "Known and left".
6. The next drawn shot, of another figure in another look, by a maker who has these. That one says whether the basics hold, not the porter's.

Each design ends with what is open and its first step.

## Decisions

**D1. Drawings first, bones second.** A figure's part is a drawing, and it may have several (three views of a head, an open hand and a closed one). Marks or joints bend a drawing a short way; past that another drawing is shown, from one frame to the next. No smooth motion of rigid pieces alone holds up beside the films named (the ledger `2026-12-23-c2-rigs-needs.md`, last section).

**D2. Every bend is a constant matrix times a few values.** Marks (`bend`), a chain of joints (`chain`), one joint (`skin`) and drawings that go over into each other (`drawings`) all give weights a point, once, at build. A frame computes only the values. So one engine member, `LinearPath`, draws them all, one edited limb changes that limb's outlines only, and a painted mesh will take the same weights.

**D3. A walk is one table along `q`, the steps taken so far.** Feet, hips, back and arms are worked out in numpy from the figure's legs, the gait's numbers and the ground. `q` may follow any ease, and a foot on the ground stays where it is. A gait's lengths are shares of the leg, so it fits any figure; two gaits mix, and one can be pushed. A walk's numbers are added to a pose, so a figure walks and waves.

**D4. What has memory is stepped at build** (springs, loose chains) and read as samples, so a frame alone, a shard and the whole job have the same bytes. A step is the spring's own solution for a target that moves straight between two frames, so 24 and 60 frames a second show the same swing. A root that is put elsewhere from one frame to the next is the exception: what hangs on it is thrown differently at another rate.

**D5. Rigs on the SDK waited for `C3`'s core steps** (order; places, turns and outlines that follow values), on the owner's word: "avoid building from imperfact base". They stand on `c3/core-49` since 2026-12-24.

**D6. On the SDK a rig is values, joints that follow them, and drawings that follow the joints** (2026-12-24, on `c3/core` with its order step). The graph is the same from the moment the rig is made; everything that happens to it is a value that changes. So the SDK's own means carry it, with nothing of ours beside them: `.animate`, a line after a play, reads at a line, `.live`, `copy()`, a frame alone.

- *Values.* Each control of a pose is a `ValueTracker` that belongs to the rig (a joint's turn, swing and stretch, a drawing's weight). So is each of the some thirty numbers that a walk says at a moment (`Walk.rows`), and each hand's and foot's reach (how much, where to). A walk is added to the pose, so she walks and waves; the reaches are solved last.
- *Joints.* `girl["right hand"]` is an object that draws nothing and stands where the joint is, in the figure's coordinates; what follows it, is placed by it or is attached to it needs no rule of its own. Its place and its turn are worked out from the values once a frame (`Skeleton.solve`), and all else reads them there.
- *Parts.* On a joint: a group with the joint's place and turn, in which the part is an ordinary object at rest. On a chain, or in an imported drawing: the part's own outlines become `LinearPath`s in place, so its node, its paint, its order and its place in the file's tree stay. A bent part keeps the turn and the size of its node for the author.
- *Acts and walks are animations of values.* `P.Act` works its poses out in numbers (going back before, past and to rest, one joint after another) and writes one table for its length; `P.Walk` writes the walk's numbers along the steps taken. Each begins from what the values are when it starts, whatever left them there. `girl["right hand"].animate.reach(p)` and `girl.animate.set_pose(UP)` are ordinary `.animate` chains.
- *What has memory* (springs, loose chains) is stepped by clips the compile writes, over the whole film.

- *What is said of a figure* goes through one class, `posed.Posed`: named points, controls, poses, reaches. `Rig`, `Drawings` and `Face` are it, and each is a `P.Layer`, with a fade, a clip and a shadow of its own. A `Face` or `Drawings` put on a rig is in the rig's poses.

**D7. Light takes a figure for bodies, and lies on a net under what bends** (2026-12-24). What goes together is one body: all on one joint, all along one chain, a whole face with its hair. Each is swelled from its outline as it was drawn, a face with a nose, eyes' hollows and cheeks besides. A part a joint carries has its form in its own coordinates. A part that bends names a `RestMesh`, a net of some 100 to 600 triangles moved by the same weights and values as its outline (D2), and its brush marks, grain and heights are read where the drawing lay at rest. Several paths on one chain share a net. A form an author says by hand (`P.Form`) may name joints instead. Gradients, patterns and pictures on a part that bends lie on the same nets, which are made as the package is written, one for each way of bending.

**D8. The drawing of a body goes with the limbs it carries** (2026-12-25; the owner on the painted boy: "rigging is still awkward"). A turn of the body about its back is one number of the joint that carries a pair of limbs, `twist`, in poses and in a walk alike, and the skeleton makes of it how far each shoulder and hip is out of its place. It is kept a pair (`Skeleton.carries`, under the left limb's first joint), so a round body with one joint for arms and legs still turns its shoulders against its hips in a walk. The body's own way of bending, a chain or marks, has a second one added (`trunk.Trunk`, `skin.Added`) whose values are those ways and whose weights say how much of them each point takes: all of it at the joint, none past the edges, the waist between chest and hips, nothing at the next joint of the back over the collar. So whatever moves a shoulder, a twist, a shrug or a raised arm, moves the cloth round it by as much, and no arm slides in its armhole. Marks laid on the body, a belt's knot, go where its drawing goes. A body seen from the side shows its near side alone; one that faces us has both its shoulders at its edges, and its middle goes round to the side that goes back. The weights are made of the joints alone, never of what is drawn, so parts may come in any order and to a figure that is posed already. They are such that a quarter turn doesn't fold the drawing. It costs three columns a figure from the side and six from the front. A body that lies along the ground, on four legs, has none. `tests/test_bodies.py` holds these properties for thirteen ways of building a figure: a new way to build one is a row there.

**D9. All that lies on one chain bends in one way, and an elbow is a hinge** (2026-12-25). A chain has one way of bending for each `round=` asked of it, made for the widest that lies on it; when a part comes that needs more, those before it are bent again by the new way, so a nail stays on its toe. Joints called elbow or knee are hinges for a drawing or a picture, by default: the bend is as long as the limb is thick, its outside comes out from the round towards the corner of the bones' edges, and on the inside each half is pressed against the line on which the two meet, so an outline has one crease there and never a loop. A hose stays one: a `P.Limb` as wide as what is on it, any other chain, a part with `round=`. A picture's empty rim must not lie over its own painting where it folds on itself: its net ends at the painting's edge there (`net(seen=)`), and the painting's soft edge lies over what is empty. A line without a fill is as thick as its stroke, so a figure of strokes bends alike in every limb. A curve is cut first where a hinge begins and ends, so a long straight edge is as exact there as a short one. The engine turns a light from corner to corner of a net (`paint_layout.h` `NET_SMOOTH`), so a hinge of what is lit needs no finer net than a paint on it.

**D10. A walk closes the hands of those who have a fist** (2026-12-25). `Gait.fist` is 1 in a run, a jog, a hurry, a march and a stomp. A `P.Drawings` on the arm's last joint with a drawing called `"fist"` gives it what the first drawing has, so any other that a pose says stays.

**D11. A head throws its own outline, from as high as its parts lie** (2026-12-26). The capsules that stood for a head were too round to be a lock or a chin. What is laid over another layer (`over=`) throws that layer's blurred outline on it, .4 as high as the layer is said to lie farther out; the head throws the outline of all its layers, without the features, on the neck, the coat and what else lies behind it, from .45 of half its width. The heights are what looked right on the portrait and the turnaround, and stand as names at the top of `rig/head.py` and `light/__init__.py`. A head that is one drawing with its neck has no such outline, and three marks along the jaw throw for it. A nose throws nothing: its capsule showed nothing or left a fleck on the cheek, and the border of the light runs down it. The lining, what is laid `behind=True` and the features throw nothing either, nor does anything for a lamp that is only a direction. A painted head throws the same outlines. Which parts throw is asked of each live head, path by path, so a copy has its own shadows, `casts` counts for a lock as for an arm, and what lies behind a skull changes nothing of it; whether a neck is one with the skull is read from the head's own drawing, not from hair or a hood. An outline is clipped and faded as the head is.

**D12. The edge of a drawn head is where it turns away, and not a place on it** (2026-12-26, `rig/edge.py`). A form had its full depth up to the drawn edge, so a cheek swelled out as the head turned away from it. Now what lies at the edge has no depth, and the more the farther in it lies; what goes past it goes behind. That is so in a head of two drawings and more; one drawing alone keeps its form, and its bytes (D16). Three things are no such edge: a chin seen from before, which stands out over the neck; the lips and the jaw of a profile, which swing (`skin.Jaw`); and the far cheek of a head drawn turned while it comes back round to us, which is its cheekbone and comes in with the face, or that would get the wider the more we see of it.

**D13. What two views both draw by themselves goes over by itself** (2026-12-26, `rig/twins.py`). An ear, a lock, a knot that has a closed shape in both is paired with its like and goes corner by corner into it, and only the rest is laid on each other as pictures (`morph.laid`). A part that one view alone has goes into the outline of the other, a lock back to its root, where the other has no hair at all too. All of this holds however the head is nodded and tilted at the change, for a part goes there by the way in which the place it comes to is bent (`meets.Toward.at`, `Returning`), and not by a distance worked out with the head straight. Of several that are alike, the petals of a flower, the strands of a parting, all are paired so that they are near to theirs together, which keeps their order; and where a part's like is drawn is known from the pair itself, for a ring under an ear is smaller than the way it goes and was not found again by looking near it (2026-12-27: it came out as a slanted oval).

**D14. A change of view is plain, not mixed** (2026-12-26). The painted boy has other locks in his mirrored three-quarter view than in front. Both ways were looked at in motion: in a turn the eye takes a plain change, and a mixture that lasts is seen as a second head of hair. So the paint goes over in `LASTS` at most, the shorter the less alike the two are (`ALONE`), and at once where the head is through the change in less than `QUICK`.

**D15. A lamp stays where it is while a head turns under it** (2026-12-26). Each view was lit as it was drawn, so the light jumped where two changed. The direction to a lamp is now turned back by as much as the view is turned from us, for each view its own, so both have the same light at a change. A lamp that is near is the harder case: the shader measures the way to it from a drawing's plane and not from the form's surface, by which two views 45 degrees apart differ by up to .34 of the full light (worked out on an egg, a lamp some two half-widths off). So a head of several views takes such a lamp from the depth its face has on the whole and from twice as far with twice the reach (`view.DEEP`, `FARTHER`), which leaves about .1. The place of a lamp, its strength and its reach are taken into the head as the engine takes them to any shape (`SceneEvaluator::lamp_in`): a far one is as strong however the head or the lamp is scaled, a near one's reach is in the lamp's own lengths, also between two layers of the world that stand at an angle, and one that grows from nothing gives nothing at first. A head drawn in one with its shoulders is lit as before.

**D16. What a drawing is as a view is beside it and never in it** (2026-12-27, `rig/view.py`). A review found eleven faults in the heads of several views, and most were one: what holds for a pair of neighbours was written into the drawing, or kept where another head found it. So there are three things, made in this order from the finished head and thrown away with it: what the drawing is as a view by itself (`Own`: its edge, where its features sit), which its mirror picture and its copies share; how it goes to each of its neighbours (`Beside`, `Toward`, `Ending`); and what is the whole head's (which view shows, how one goes over into the next, the outlines, each kept once). A view copied out of a head is the drawing again and goes into any other head. A head of one drawing makes none of the three, and its package is byte for byte what it was before there were views (`test_views.py` keeps the numbers). What a script reads of a view is what its terms draw, not where its places would lie.

**D17. What a body's one drawing has past the joint that carries it hangs from there** (2026-12-26; the owner on the judged shot: "character acting and cloth is still what's awkward"). A coat is one drawing on the back's chain, and a third of it lies below the hips, where nothing carries it but what is above; turned with the back it is a plank. Three threads, along its two edges and down its middle, hang from where it leaves the body: pendulums of one or two bones, kept outside of the thighs and shins as round as those are drawn, over a knee that is near, never under the ground, as long as they were drawn. They are a term added to the back's way of bending, as `trunk`'s is, made of places at rest alone, so each of several drawings of a body has it by itself. The same thing hangs a banner from a bar and a sleeve from an arm (`P.Hang`). With it the back bows by itself where hands carry its weight and where it is pressed together (what carries a figure is told by its feet, its hands and its middle, and by nothing narrower, so that a first guess at hips, back and knees can rest on it later), and a pressed body widens at the belly and hardly at the collar.
Which chain is the back, which limbs are legs, what hangs, what it lies on and how thick that is, and whether anything can bow the body are worked out from the figure as it stands when something first reads it, and again when a part, a mark or a word has come in (`Rig._built`, `_fit_ways`): added up while parts are laid on, they went by the order of that. A figure of which nothing hangs or bows keeps its package to the byte. Angles there are told from what each thing goes with, a thread from the body and a leg from straight down, and a leg that points up lets go of the cloth by and by, so nothing jumps however far round a figure or a limb goes.

## What is there

On `c2/face` (above `c3/core-49`); and light on a figure, places in poses, paints that bend and themes on `c2/lit-rigs`, which has `c2/face` and `light-transport`'s and `C2-shapes-svg`'s branches in it.

| Module of `palladion.rig` | Gives |
|---|---|
| `figure`, `drawn`, `head`, `acting` | What an author writes: `P.Rig`, `P.Limb`, `P.Drawings`, `P.Face`, `P.Act`, `P.Walk`, `P.Gait`, `P.Spring` |
| `posed`, `points`, `pose`, `parts`, `reads` | What these share: points and controls as values, poses, parts that follow, reads at a line of the script |
| `bend`, `drawings` | Outlines bent by named marks; several drawings of one thing, one shown, bent towards the next |
| `chain`, `skin` | What bends along joints, round as a hose or short as an elbow (D9); what lies on one joint, and one drawing that goes over from one way of bending to another |
| `trunk` | A body whose drawing goes with the limbs it carries (D8) |
| `hang` | What of a body's drawing hangs from its hips, or cloth from any joint: by its weight, on the legs, on the ground (D11) |
| `skeleton` | Joints that carry one another, two sides from one, figures from the side, hands and feet that reach |
| `walk`, `stance` | Fourteen ways to walk and run, over hills and up stairs, toes that stay on the ground, arms that aren't each other's mirror and hands that a run closes, a gait a step, from one way of standing into another; breathing, and a body that answers its arms |
| `form`, `face` | A head as a rounded form that turns some 15 to 25 degrees either way; eyes, brows and mouths fitted to a character's marks |
| `turnaround`, `view`, `meets`, `ending` | A head drawn from several sides; what each drawing is as one of its views (D16); how two views are laid on each other and each is bent toward the other where they change; what of a view is gone where a profile comes: the skin before open lips, the far eye |
| `edge`, `twins` | The edge of a head as it is drawn, which holds while the head turns, and the ears at it (D12); parts that two views both draw by themselves, each going into its like (D13) |
| `expressions`, `sees`, `gaze` | Twenty-five expressions as poses; how long what changes in a face takes; what a face looks at, in an act and in a chain, by the timing of `looks`, which solid figures share |
| `sheet`, `net` | Which shapes of a figure are one body, how each lay as drawn, and the net under those that bend |
| `joined` | One outline for all that throws a shadow, bent by the same joints, in place of a figure's many shapes |
| `light` | Light painted on a part for several places of a lamp, made into numbers that mix (`2026-12-24-c2-light-between.md`) |
| `spring`, `loose` | A value that comes after another; a sash, a braid, a tail |
| `places` | Where a pose has a hand, a foot or a mark: a place of the scene, a point of the figure, something that moves. An act takes a hand from one to the next in arcs round the shoulder |
| `palladion.theme.tokens` | Themes (M3) |

Development scenes in `perf/tools/rigs/`: `scholar.py` (a head in five drawings, 41 lines), `boy.py` (a whole figure cut from one picture walks, stops, waves and runs, 89 lines), `portrait.py` (his face through ten expressions, some 60 lines), `fox.py`, `door.py`, `wave.py`; `boy_lit.py` and `portrait_lit.py` (a lamp carried round the two); `hand.py` (his face and his hand on an arm act together); `turnaround.py` and `turn_slow.py` (his head painted from four sides turns, and stops at every change of view), `drawn_head.py` (one drawn in shapes from four sides, all the way round); `cloth.py` (plaid, a gradient and a painted arm on limbs that bend); `dusk.py` (a street from day to dusk to night, by three themes); `boy_painted.py` (the boy's rig with painted parts).

Measured on palladion-cpu, whose load was 60 to 110 of 64 cores:

| The boy: 216 shapes, 4,231 curves, 5,803 once cut to bend, nearly all moving in every frame | |
|---|---|
| His script, for 14 s of film | 1.2 to 1.5 s; lighting him adds about 2.5 s |
| Describing a frame | 0.61 ms (0.34 ms the values and outlines, 0.25 ms the list of draws) |
| Drawn whole, in three parts and one frame alone (software Vulkan, 960x540, no cache) | 216 of 216 frames the same bytes |
| Bending one elbow otherwise | changes that arm's 11 outlines and no other |
| The painted boy, 2026-12-25 (a build machine, not under load) | Describing a frame 0.61 ms, his arms' nets of 900 to 1,500 triangles included; his package is 9.6 MB, 5.4 of it pictures (18.9 before empty margins were left out, his far side shared the near side's pixels, and his arms had 1.3 pixels to one of a 4K frame) |
| The lit boy's nets, 2026-12-26 | 3,296 triangles. They were 9,118 while the light turned with each triangle and needed strips across elbows and knees; it turns from corner to corner now (`NET_SMOOTH`), and at 4K the creases of both have fewer specks than before. Placing a net costs the processor some 185 ns a triangle at 4K, 25 of them for its corners' turns: 0.6 ms a frame for him where it was 1.5, and 0.9 ms more for the scholar, whose 34,568 were as many before |
| Writing the lit boy's package (`boy_lit.py`, 219 parts), with shadows of part on part, 2026-12-26 | 7.5 s of processor time on a build machine under load; 5.1 s before those shadows, 11.5 s with them as they came. What is left over is the ground each part's shadow lies on (`_cast`) and a cell's distance to its outline (`light/form.py` `_off`) |

What drawing them lit costs an L4, by `light-transport`, clocks held (tree 0c62f6ae64; the whole 2D node, a first frame, the least of 12):

| | 1080p | 4K |
|---|---|---|
| The boy under two lamps, 189 draws | 0.70 ms | 0.52 ms |
| His face over half the frame, 202 draws | 0.59 ms | 1.55 ms |

Describing such a frame takes the CPU 2.4 to 3.8 ms (the boy) and 1.5 to 2.5 ms (the face), of which the nets are .02 to .03 ms and the outlines .1 to .4 ms: the rest is the light's own records, which `light-transport` is looking at.

What a head's own shadows (D11) cost, 2026-12-26, one thread of a build machine under load, and an L4's least of 12 beside other jobs:

| | Without | With |
|---|---|---|
| The portrait, its hair moving in every frame: describing a frame | 3.5 to 4.7 ms | 4.8 to 5.9 ms |
| Its pictures, of which two are new in every frame (1.2 MB) | 6 ms | 13 ms |
| The whole 2D node at 1080p | 1.64 to 1.83 ms | 1.85 to 2.10 ms |
| The turnaround's painted head while it turns: its pictures, six new in every frame, four without | 274 ms | 360 ms |

A lamp that moves over a head at rest makes no new picture: 4 ms a frame for the painted one. Before that day's repairs both heads' pictures cost far more, with these shadows or without: 171 ms for the portrait, whose net was placed again for each of its 130 lit shapes, and 1.5 s for the painted head, whose painted shadows were drawn with the light on them that no shadow shows. What is left are the painted shadows' cells, 2 million at each pose, drawn on the processor; drawing them on the card is the next gain there.

A shadow that a whole figure throws on a wall is one outline for each limb (`joined`, 2026-12-25), so that the picture that is blurred for it has 5 shapes and not the scholar's 189. The frame is the same to 1/255. On a busy build machine, software Vulkan, 960x540, processor time a frame of the daemon, all its threads:

| | His own shapes | Joined |
|---|---|---|
| The scholar in his library, seven such shadows | 55 ms, 32 of them on the shadows' pictures | 33 ms, 6 of them |
| Describing his frame, one thread | 7.2 ms | 4.9 ms |
| Describing a frame of `dusk.py` | 5.6 ms | 3.0 ms |

It takes the script .2 to .5 s, once. What isn't opaque all over keeps its own picture.

## Milestones

**M1. The author layer: figures.** *Stands* (2026-12-24), but for parts from `P.trace` straight from a file and the authoring page's scripts in the names as built. `P.Rig`, `P.Limb`, `P.Drawings`, `P.Act`, `reach`, `P.Walk`, springs: scripts 1, 2, 3 and 4 of the authoring page run as they stand there. *Begins* when `C3`'s steps `core-order` and `core-values` are in `c3/core`. Accepted when:
- the four scripts give the pictures they describe, and `Scene.to_wire(at=)` of each equals the whole build at every tenth frame;
- the boy and the scholar are written with it, in at most a quarter of their present lines, and move as they do now;
- parts come from an imported SVG, from `P.trace` and from code alike, and stay where they are in their file's tree;
- a joint, a chain, a drawing or a pose that doesn't exist is refused at the author's line with the nearest names;
- an act moves as animation does unless told otherwise: it goes back before it goes, past where it stops, and its parts come one after another. The owner chose the pushed way of moving as the default (2026-12-24), of two clips shown side by side. How much is one number an author sets.

**M2. Face and hands.** *The face stands*: of twelve expressions shown without names an agent that had seen none of it named all twelve as meant or nearly. Hands stand too (2026-12-24): eight drawings of a hand on an arm that poses put at places. Open: several drawn views of one head behind one set of expressions, for turns past 25 degrees. Brows, lids, eyes that look, mouths and hands as parts of a pose; a blink that hides a change of drawing; expressions mixed from others. Accepted when one head carries eight expressions an onlooker names without being told, and goes between any two of them without a fold.

**M2b. Light that lies on a figure.** *First pictures* (2026-12-24): one `set_light(lamp)` lights the boy and his face, and marks and light stay on them as they move. Open: the scholar's shot against its clips, a GPU's time, shadow of part on part (`light-transport`'s). It comes before themes and creatures, since painterly light is the look finished first. The target is the scholar's shot as `cinematic-2d` first made it (`set/0-the-film.mp4`): the owner took back the judgement of the same day against it, and with it "Drawn light" (2026-12-24: "this does reach the bar. this is what I'd call good"), as an example of the bar and not the one style. Its light is worked out: each part has a rough form of balls and tapered capsules between the rig's marks, melted together, and the lamp's place against that form says where a palette is read, with edges broken by grain, brush marks that stick to the part and hard shadows from what stands in front (`src/s2_light.py`).
- *From the form in its pose* first, worked out on the frame and not baked at rest: `Form` and its paint by `light-transport` (`docs/doperpowers/specs/2026-12-24-c2-form-light-design.md`), the author's side by `C2-shapes-svg`. **From here come the forms**: a limb's from its joints and widths without the author writing a body, an imported part's from its outline's width along its chain, a head's from its marks, the heights of hands and faces from the drawing, all following the joints as ordinary values.
- *Painted under a lamp in a few places* second: the numbers are made (`light`) and the engine's paint for them stands; nothing more is built on it until a target needs it.

What lies on a drawing at rest, brush marks and grain, bends with it by a `RestMesh` (`net`).

Accepted when a lamp goes round a figure that turns its head and lifts an arm, and no light jumps, leaves its part or lags behind it; when the engine's shot of the scholar shows what each of the clips that leave out one ingredient lacks; and on another figure under another lamp.

**M3. Themes.** Scripts 5 and 6's tokens: colour, line, corner, type; and a film's own shadow and glow (strength, softness, direction, colour), so that `shadow=True` and `glow=True` give the film's and an object may still set its own (the names agreed with `C2-shapes-svg`). *Begins* with M1, and needs `C2-shapes-svg`'s gradients for tuples of colours. Accepted when one scene is drawn in three themes with no line of it changed, a dusk falls over it as an animation, and a constant theme costs a frame nothing.

*Stands* (2026-12-24, on `c2/lit-rigs`), but for a texture that goes over into another. A token is a tracker for each of its numbers, so what follows a value follows a theme with nothing beside it. What was played on it before, and what a `Transform` leaves, is written as its whole history with the tokens live (`timeline/themed.py`). A name no animation changes is written into the package as its number: 16 example scenes built with every default taken from tokens give the same bytes. `scene.animate.set_theme(NIGHT)` moves the trackers; the background may change too (`Composition.background_of`). A drawing with plain colours takes names by `recolor`, its shades with it, and `--theme NIGHT` draws the whole scene in the other.

*A face acts in time* (2026-12-25): `{"gaze": {"at": clock, "head": .3}}` in a pose is what the eyes are on, there in two or three frames, the head after them and the eyes giving back what it takes on. A part that changes stands still until just before its moment (`sees.STILL`, by what the films showed: eyes .16 s, brows .30, mouth .40, a head .60), and goes through a pose without a stop where the stop would be shorter than the way there. `overlap` below 0 has a part lead.

*Frames that somebody painted* (2026-12-25): `P.Act(smith, [0, 1, (2, 3)], fps=12)` is an exposure sheet for `P.Drawings`, a value or a figure, alone or at a moment of an act. The package keeps no empty margin of such pictures.

**M4. Painted layers on the same rig.** An image that bends, by the weights of D2. *Its base stands*: a picture on a part bends with it, on `light-transport`'s nets. *A painted figure stands* (2026-12-24): the boy's own rig, places and acting with his parts painted in gouache (`boy_painted.py`), cut from one sheet of an image model by `crop=`. A picture on a chain or on marks bends by an outline close round what is painted of it, and so does each of `P.Drawings("art/splash/*.png")`. *A painted head turns and acts* (2026-12-25, `portrait_painted.py`): the bald head and the hair, two pictures in register, on `P.Face` as drawn ones are; its features take gradients (`ink=`), and the grain and the soft edge of `C2-shapes-svg` when they are joined. *Parts darken what they lie on*: `P.Shadow(atop=True)`, a shadow that falls on what the figure has drawn below and on nothing beyond (hair on the brow, an arm on the coat). *One head drawn from several sides* (2026-12-25, `turnaround.py`): `P.Head` over a `P.Face` a side, front to profile, the other way mirrored. The owner found its neck weird: each view had a neck of its own, stretched between a head that was lifted by its nod and a collar that stayed. Now it stands on one (`rig/neck.py`): the head goes round the neck's foot on an arc, the neck keeps its length, one bust is under every view (`body=`), and the shoulders come after a large turn by a share (`follows=`). A head nods about its own ears, so seen from the side it rolls back. Where two views change, they are one shape (2026-12-26, `rig/meets.py`): what is painted of the two is laid on each other as the head is turned there, skin, hair and what hangs behind each by itself, with the eyes, the mouth and the nose as places known in both (`morph.laid`), and each view is bent half of the way to the other. Features go point by point into the other's shape. The one painting goes over into the other in `LASTS` (.25 s) or sooner, so a head never rests between two (`Head._goes_over`; `test_every_turn.py` looks at every second degree, at the edge of the face too); the dark inside of the hair is made of its drawing (`rig/lining.py`); and an open mouth lies in the edge of a profile, which is one line from the brow to the neck and opens with the lips, the jaw swinging down (`skin.Jaw`). Open: light on what is painted (`light-transport`'s, a painted surface as the form's base).

**M5. Creatures.** Four legs with their gaits (walk, trot, gallop as when each foot is down), wings, tails, fish. *Four legs stand* (2026-12-25, `rig/paces.py`): a way of going is when in a round each foot comes down, for how long, and how the body answers (`P.Paces`); a walk, a trot, a canter, a gallop, a bound and the moods are such numbers, found by their names in `P.Walk`; `mood=["walk", "trot", "gallop"]` goes over from one to the next without a stop, and `mood={"tired": .4, "sneaky": .3}` is some of each, on two legs as well. The feet decide: each is put down where the hip will be in the middle of its stand, the hips and the chest come as high as the legs under them carry, and the back rounds as the feet come together. A dog of plain limbs (`dog.py`) and a painted fox (`fox_painted.py`) are the scenes. Wings, tails and fish are poses gone through round and round, `P.Act(..., times=)`, each joint a little after the one before. Open: more than four legs in a picture (the table takes them), a horse's and a cat's own numbers beside the dog's, sitting and lying down on four legs as poses with names, legs that turn as the animal comes round.

**A body that moves over feet that stand** (2026-12-25, with M5, for every figure): `{"hips": {"shift": (0, -.4)}}` in a pose, and any other pose of what the legs hang from, leaves the feet where they stand; the hips come no higher than the legs reach. Before it a crouch had to be told leg by leg.

Speech is `P2`'s.

## The shot that judges them

A character nobody here has drawn, acting for 12 to 20 seconds in a place that reads as a film's: it walks, stops, handles something that resists, reacts with face and hands, and something on it hangs loose.

- **The brief** is written by `cinematic-2d` and shown to no one who builds rigs before M1 and M2 are frozen, so that nothing is built to it.
- **It is made** by a session that has not worked on rigs, from the brief and the SDK's own documentation, with its own drawings from an image model. What it asks and where it stumbles is written down and is worth as much as the shot.
- **The owner judges it** by looking: whether it holds up beside the films named. There is no number for that. A refusal names what is wrong, and the next shot is another character's.

It is also the 2D animation row of the spec's set of works not seen before. The scholar, the boy and the market are development scenes and count for nothing here.

**What the owner said of it.**
- 2026-12-26, "The shutter" (Hedda, made by `cinematic-2d`): "nearly. charector acting and cloth is still what's awkward, but I'm not sure whether this is what has to be worked today or planeed to be enhanced later."
- 2026-12-27, 12:03Z, the same shot made again from first to last frame on the rigs of the 54th (`the-shutter-again.mp4`, 18 s, shown with the judged film beside it). Asked "Do the acting and the cloth hold for you now?", of the answers "Both hold", "The acting holds, the cloth does not" and "The acting is still awkward" they chose **"Both hold"** and wrote nothing beside it. They had been told what still looks weak: the scarf flies over her face as a stiff hoop, her glasses are thin spikes in profile, a loose piece of the far sleeve shows. These get mended.
- This was the same shot by one who works on the rigs, so it doesn't close the row by itself. Another character in another look follows, made by `cinematic-2d`, who built none of the rigs but may read their code (the owner, 2026-12-27: no new trial by a maker who knows only the guide before a major milestone).
- 2026-12-28, "The night porter" (Anselm, another figure in another look, made by `cinematic-2d` on the rigs of the 54th): "visually good, rigging still needs work, but I'm not sure if this is what we can or should defer for later of work now. I know that advanced rigging is for later deliberately." They named no moment. **Our reading, which is no ruling:** what a body does by itself belongs to Phase 1; recorded or generated motion, fine acting of a face, lip sync and wide cloth come later. Two looked for the cause apart from each other and found the same: chest, shoulders and hips go as one piece while arms and legs act. The last four rows of the table under "Next" are the answer: the body that answers its limbs first, together with contact, then the hand and the turns. The next shot is another new character's.

## Later, behind what is built

| What | Expected | Why later |
|---|---|---|
| Weights stored without their zeros: a point on a chain uses about 9 values of 26 to 83 | Not measured; the outlines are part of the 0.34 ms. In a package some 3 of the painted boy's 9.6 MB | Inside `LinearPath`'s evaluation; no author sees it |
| Shapes of one part described as one draw | At most the 0.25 ms the list of draws takes | `C12`'s, with its kept layers |
| A figure's nets placed by a kernel, not by the processor (`Nets::add`) | 10 to 12 of the some 33 ms of processor time a scholar's frame takes: 34,568 triangles | The GPU has to weigh joints and values as the outlines do; coarser nets save only a quarter of it, and show |
| Packages that are the same bytes on every kind of processor | Of 46 known scenes 25 differ in the last places of some numbers between a processor with AVX-512 and one without: numpy and OpenBLAS add up in another order there | A package is built once and drawn everywhere, so nothing rests on it. On one kind of processor they are the same in every process (`rig/tests/test_same_bytes.py`) |
| Brush marks as fine as a near camera or a `P.View` shows them only on what is in that picture then | Every lit thing of the film has them that fine now, up to 8 MB a body: a glass over one leaf makes the marks of all the trees finer | `light/largest.py` knows how large a thing is at each instant, and not where |
| Going from a walk into a run within a step | A figure that breaks into a run mid-stride | A gait a step is there; within one step the falls of the feet would have to change |
| Arms that reach round what is in the way; a back that helps a reach | Reaches beyond the arm's length | Two bones cover what the authoring page asks |
| Motion between whole paintings, at any rate ([design](../specs/2026-12-28-c2-between-pictures-design.md), [trial](../ledgers/2026-12-27-between-paintings/README.md)) | Figures painted as rows of whole pictures that move without a stop | The owner on the trial, 2026-12-28: "smooth is still awkward. I'm not sure if this is what we should work on now, or defer to later rigging, but because smooth feels awkward drawing feels comparably natural." Held drawings stay the way they are shown. It comes back when each part of a body has its own timing on the way, tried on one move first |
| `perf/tools/rigs/rigmath.py`'s light on a round limb, a drawing on a turning globe, exposures | Light on form, eyes on a turning head | They come with M2; the file goes when nothing of it is left |

## Next: what the rigs still take for granted (2026-12-26)

An audit against the root spec's general goals found where this layer knows a sample and not the general thing. The base (`LinearPath`, `RestMesh`, joints, marks, poses, paces, tokens) is general; these are above it. In the order in which they open the most scenes; each names what it adds, what that opens, and where its own structure would end.

| What is taken for granted | The general thing in its place | Opens | Ends at |
|---|---|---|---|
| Only a head turns all the way (`P.Head`) | **Views of anything**: a figure, a part, a creature or a prop drawn from several sides, each with the same named joints or marks. How it is turned and all that it does are decided once and laid out on each view, and where two views change places their named places and outlines meet. `P.Head`'s rule (`turnaround`), taken off the face; `P.Head` becomes one use of it. Limbs change their paint order with the view | A character who turns round while walking, a dog that looks back, a cart that comes about, a hand turned over | Drawn views: between two that are too far apart, what one doesn't show can't be made up; a form with depth of its own takes over there |
| A bend is a hinge if the joint's name is `elbow` or `knee` | **How a joint bends is said of the joint** in the skeleton: hinge or hose, how far it goes and to which side; by default from its place in the chain and the drawing on it, not from an English word | Hocks, fingers, wings, tentacles, machines, joints named in any language | One way of bending a joint; a joint that slides wants marks |
| A face is two eyes, two brows and a mouth | **Features on a form**: any number of eyes, a mouth on a snout or a beak, ears that act, none of what a face doesn't have; an expression is a pose of roles, and a feature says which role it plays and how far it goes along | Animals, robots, monsters, a teapot with a face | Features that are lines and fills on a form; a jaw that is a volume of its own is a part with a joint |
| A body goes with its limbs only when it is upright (`Trunk`) | The same rule for a body that lies along the ground: the shoulder blade slides under the coat as the paw takes the weight, the rump goes with the hips | Cats, horses, creatures close to the camera | What the outline and marks of one drawing can show |
| A token doesn't reach a solid (`P.Sphere(color="coat")`) | Tokens for the colours, roughness and light of a solid's material, and for lamps | One theme over drawn figures in a room with depth, day to night in both | Textures that go over into others are a matter of their own |
| What touches a thing is a hand, a foot or a mark on a point, or a loose chain | Contact of any part of a body with the face of a thing: its outline lies along it, doesn't go into it, gives a little where it is soft, may slide along it, and goes with it when it moves. `contact`, `landing`, a hand on a cup and a strip that hangs over a rail become cases of one | A shoulder against a door, a back that slides down a wall, a cheek on a window, one asleep against another (found by `cinematic-2d`, 2026-12-27) | A drawing shows no side that wasn't drawn; how cloth wrinkles where it is pressed is wide cloth's |
| Between hands, feet and head a body does what a pose says of it and nothing else (found in "The night porter": 58 poses of a body written by hand, and no twist in any) | **The body answers its limbs.** From what hands, feet and eyes are told, by load and by reach, hips, chest, shoulders, knees and the leg that carries are worked out, each in its time: from the feet up for a push, the head first for a turn, which ends in steps. A foot that carries stays; one that goes is lifted, after the weight has left it. Who stands and is told nothing has the weight on one leg and is never quite still. What an author says of a part stays as said, and one number says how much of all this there is. One rule for drawn and solid figures (`rig/people.py`, which comes with the 55th, has what was measured of people) | Pushing, pulling, lifting, throwing, turning round, waiting, without a pose of the body written | Motion as particular as one person's; that is recorded or generated motion, later |
| A hand takes only what lies outside its own figure | It takes hold of what hangs from its own figure too, and that is still while it is held: keys on a belt, a scarf's end, a braid | Costume and props that a character plays with | A thing with no joint or chain of its own |
| A body of several drawings goes over from one to the next as a whole picture | It meets as a head's views do: both drawings one shape where they change, shoulders no wider than the chest is there, colours that follow a value paired as fixed ones are, the other half made by the figure itself | Who turns while he acts, in two palettes at once | Views that are too far apart, as above |

What `look` said beside a gaze does is settled with the solid figures: it is forgotten at the next gaze, on both.

## Known and left (2026-12-25)

What is in this first table says so as it is written, or stays as it was before; none of it draws a wrong picture without a word.

| What | Now | Why left |
|---|---|---|
| `set_color_by_gradient("coat", "ink")` and a surface in space of a token's colour, `P.Sphere(color="coat")` | Refused (`TIME_VARYING_READ`) | A gradient of tokens is said by `P.LinearGradient`; solids are not themed yet |
| `P.Transform(a, card)` whose corners are a token's, in a theme that changes later | Refused, and `ReplacementTransform` named | A morph's outline is made of two fixed ones |
| `match_style` in an `.animate` chain of a scene whose theme changes; an updater that paints a themed shape | Refused | Rare; `set_fill` with the name says it |
| A figure whose hand is `{"at": cup.live...}`, copied together with the cup | The copy's hand is on the first cup | `reach(...)` copies right; a place told by an expression keeps what it reads |
| A body put whole on a joint, `on="chest"` | It goes with the joint and doesn't bend for its limbs | What a joint carries can be anything, a text or a picture that is edited later; on the back's chain it bends |
| The shoulder blade of a figure on four legs under its coat, a tail that rides with the rump | Its body doesn't go with its legs (D8) | A later gain: the blade slides along the ribs, up as the paw takes the weight, which is another way of going than an upright body's turn |
| A forearm folded past some 140 degrees on its upper arm | It lies over it, and an outline crosses itself there | No act on the authoring page folds an elbow so far; the hinge's reach is one number (`chain.MEETS`) |
| A `Create` along a curve that goes over a hinge | It is drawn a little unevenly within that one curve | Its pieces are shorter at the hinge, and the engine takes a curve's pieces for equal parts of it (`PathVerbs.pieces`) |
| A picture finer than the film ever shows it | It is kept as it was given | How near the camera comes is known when all is built, not when a picture is made; `docs/authoring.md` says how many pixels are seen |
| Toes over hills and on stairs | They can dip into the ground by a hair where it rises under them | On the level they are held; over a hill the foot is |
| Folds that come and go with the strain in a body's cloth | Tried on the painted coat (2026-12-26), as strokes that are there as much as it is pressed across them or pulled from the armpit to the hip: at a strength that doesn't cross the painting they are hardly seen, and stronger they lie on it like scratches, over the pocket and over the edge between light and shade | A fold of a painted coat is in its painting and in its light: a second painting of the same coat, creased, shown by the strain (`P.Drawings` along a value), or a relief that light reads and that changes in time, which the light on a net doesn't have yet. The strain itself is at hand: `Threads.slopes`, the bow, what carries her |
| A coat's middle that comes after the body it is on | The hem swings and the back is where the pose has it | The threads end at the hips; an overlap of the belly would be a third thing with a memory in every body |
| The locks of two views of one head | Those that are alike go on from one view into the next; a tuft that only one painting has comes or goes in the few frames of the change, seen in a slow turn | `morph.laid` says which paint has nothing like it in the other (`Laid.alone`); it could go in behind the rest before the change, as a lock drawn by itself does |
| A blush, a gleam on a knot of hair, where two views change that see it from two sides | Narrows to a streak, or folds, for some 6 degrees | Such a part should fade by the angle it is seen at |
| The far eye and its brow just before they are gone | Narrow for a few degrees | What a round head does too; a designer would leave them out sooner |
| The cheek of a head of one drawing, turned some 20 degrees from it | It swells out a little on the far side, as before there were edges (D12) | To be taken up first after the 53rd: that one drawing keeps its bytes was a rule to catch what nobody meant, and yields where the picture gets better. What is known: 5f3903bb81 had the edge in every `P.Face`, and the review measured 28 per cent larger packages for a plain head (97 to 124 KB), which is the finer cut and one more value. `view.Own` is all it takes and asks for no neighbour: a lone face would be bent by `Own.way` with `Own.shapes`, its features by `Own.sits`, and a profile by `skin.Jaw` with the line along its lips (`View._line_cut`), which is a better open mouth too. Stays out of it: `LAGS`, the additive layers and all that is `Beside`. A brow that is drawn wide then ends up to .04 of half the head's width past the cheek at 24 degrees, so the brow wants the edge's hold as well. `test_views.BYTES` is recorded again, and the portraits are looked at, painted and lit |
| A head of several views in a layer of the world (`at_distance`) under a camera that turns | Refused: the script doesn't know its middle (`mobject/world.py`, `_middle`) | It is asked as the package is written, when the steps of a change of view are on the head already, and the places of its eyes read those. The places draw nothing: a box without them is known (tried: it builds). A head of one drawing builds |
| The far jaw of the painted boy, 14 to 18 degrees round | A crease of some 5 pixels at 4K where the ear has gone in behind it and the painted rim begins | Seen for two frames of a turn |
| A lamp nearer than some two widths of a head of several views | At a slow change of view the border of its light moves a little on hair and chin, within a quarter of a second | Gone when a form's paint knows how deep its surface lies at a pixel (`light-transport`'s shader), and then `DEEP` and `FARTHER` go too |
| A mouth that laughs as the head goes on round to the back | Closes on the way behind | The view from behind has no mouth to go on to |
| A head seen from behind | Turns on from the profile with no drawing of its own | Wants a picture of the back of his head; `P.Head` takes it (`view=3.14`), and as that is 90 degrees from the profile, another at 2.35 (`drawn_head.py` has both) |
| `look` said in a pose together with a gaze, on a drawn face and on a solid one | A drawn face forgets it with the next gaze, a solid one keeps it | One of the two should be chosen when both are on one branch |
| An exposure sheet at a film's frame rate that its counts don't fall on: twos of 24 at 25 frames a second | Each hold is a whole number of the film's frames, the whole a little quicker or slower | An act is a whole number of frames long |
| Python's collection of garbage while a scene is built and written | Some 40 ms of a second of script, 80 of `to_wire` (`turnaround.py`) | `gc.freeze()` after the import and a higher threshold in the runner save it for every scene; the runner's, not a figure's |
| A foot that reaches for a point on a leg as good as straight | It stops short by up to 6 per cent of the leg, as a hand does | What keeps an elbow from snapping |
| A scene with only a haze or a halo in space | Refused: it has no camera | Light in the air came with the 51st; a small step |
| A value outside a layer that follows a token and is read inside the layer | Refused | The layer's time and the theme's would differ |
| A gradient of tokens that has grain in one theme and none in the other | Can't go over | Rare; give both a grain, one of them near 0 |
| `set_motion_blur` of one thing, in a package that is rendered by itself and in a `P.Film` | The scene's own run opens the shutter; `palladion render x.pldn` and a film need `--shutter-angle`, and a film says so | The package doesn't say for how long its shutter is open: a field of `Composition`, read where a request takes its preset (`LoopRequest::preset_on`, `set_shutter`), would |
| `set_motion_blur` of one thing while the camera moves | The camera's own way smears the whole picture | What is in the view can't be held apart from the view: the engine would take the camera's place and a thing's at different times of one shutter |
| `.animate.fade_to(color)` of a shape painted with a picture | Refused by name; `.fade_to` at once works, and over time a faded copy fades in over it | A picture that goes over into another one is a paint of its own |
| Which variable of the script holds a thing | A message names its key, or its kind and the line it was made at; a joint by its name | A variable's name is known only by reading the script's source |

Found while time of its own was tested (2026-12-25) and while heads were put on bodies that turn (2026-12-26), and these do draw or say something wrong, each in a corner:

| What | Now | Why left |
|---|---|---|
| A value that two sibling layers with times of their own both follow and both feed | It goes into one of them only | No scene has met it; to repair with the next work on own time |
| A token in a table's formula that copies in a late layer read | Had at the layer's time, not the theme's | As above |
| A soft edge's place told by a direction, on a part that bends | It doesn't follow the bend; a place told by an object does | Say it by a mark |
| A layer's loop that starts again inside an open shutter | Smeared between its last and its first pose | One frame a round; needs the shutter cut in two |
| `at_distance` in a second scene made after a first one was played | Counts from the first one's plays | One scene a script is usual |
| A head drawn in one with its short neck, turned some 50 degrees against it (`old`, `sneaky`) | A hole of about 10 by 6 pixels at 4K under the chin | At the deepest turn only; with a neck and shoulders painted by themselves (`body=`) there is none |
| `set_motion_blur` of one thing in a layer that moves and has a time of its own, is skewed, is placed by a row or a grid, or stands where something in it does | What is beside it in that layer is smeared by the layer's way | It would have to be led out of coordinates that are had at two times at once; a group round the layer that moves in its place has it right |
| Two things with different `set_motion_blur` angles in one layer with a time of its own | Refused by name | The layer's time is said once for all it holds |
| The lint `JUMPS` on what moves fast in a layer on twos | Warns though all is right | A false warning |
| `pld-scene describe --digests` on a package with a form | Aborts | A tool for us alone |

## Smooth borders where a painting folds (`c2/fold-edges`, 2026-12-28, for the 55th landing)

C9's exact picture of `rig_painted`, frame 17, showed a staircase inside a bent elbow: a pixel's place at rest was one place, so it was whole of the one part or whole of the other, and where the painting is squeezed beside the fold a line across it had steps too. The rule that mends it is in `specs/2026-12-24-c2-rest-and-field-paint-design.md` ("A pixel may lie at several places at rest"). Tiles in which it can matter have a class and two kernels of their own; all others run the kernels that they had.

**Pictures**, off the truth in codes of 255. In C9's box round the elbow, against C9's exact picture: pixels off by more than 16 from 21 to 2, the largest from 76 to 60 (a single pixel at the tip of the fold), the root of the mean square from 4.8 to 2.1; with 8 steps of the shutter from 32 to 15, from 71 to 34, and from 5.3 to 3.0. An elbow bent 125 degrees that fills the picture, against 16 samples a pixel: pixels off by more than 16 from 173 to 19; swinging, with 8 steps of the shutter, against 4 samples a pixel, from 250 to 2.

**What older films change**, of 59 frames at 1080p against `c2/figures-54`: nothing where nothing folds or is squeezed (`boy`, `dress`, `drawn_head`, `fox`: every byte). Else the pixels at folds and in squeezed paint, which are now a mean where they were one sample: `boy_painted` up to 3,466 of 2 million pixels and `fox_painted` up to 1,412, some 120 of them by more than 8 codes; `rig_painted` 612, 63 by more than 8; `turnaround` up to 1,519, one by more than 8; `cloth` up to 503, `smithy` up to 82, `portrait_painted` 2. Bent drawings on leaning cards, too, share a pixel where they fold.

**Cost** of the 2D node on an NVIDIA L4 with nothing beside it, `c2/figures-54` and the branch in turns, medians in milliseconds:

| Frame | Tiles of the class, 1080p and 4K | 1080p | 4K |
|---|---|---|---|
| `boy` 50 | 0 | .249 to .247 | .405 to .412 |
| `dress` 50 | 0 | .628 to .601 | .772 to .777 |
| `turnaround` 10 | 0 | 2.07 to 2.09 | 6.52 to 6.57 |
| `turnaround` 120 | 157, 386 | 2.07 to 2.11 | 6.51 to 6.67 |
| `fox_painted` 30 | 103, 307 | 1.29 to 1.42 | 2.69 to 2.85 (the least; its medians at 4K jumped with either) |
| `boy_painted` 70 | 158, 463 | .62 to .87 | 1.27 to 1.38 |
| `rig_painted` 17, C9's elbow | 155, 508 | .25 to .52 | .53 to .65 |

- What folds pay is the time of the longest tile, about a quarter of a millisecond, hardly the number of them: they run beside one another. So they are drawn first, and the rest of the frame runs beside them; drawn last, the fox paid .7 instead of .13.
- To gain later: a pixel's samples are shared out among the triangles once for each of its two parts, since holding both would cost registers. Finding both at once, or testing the samples by whole masks, would shorten the longest tile, thus what `rig_painted` and `boy_painted` pay.
- `kCreasedWeight`, what such a tile counts in the price of a dispatch on `apple_tile`, is taken from the L4 (some 16 plain tiles) and not measured on a Mac.

**What has run:** the C++ suites on the CPU, the figures' Python tests, and the GPU against the CPU in all test frames, on Mesa's CPU driver and an NVIDIA L4 (with `PALLADION_GPU_SHARE_MEMORY=0`: without it frames that blur pictures for themselves differ, by the fault of the base that `79ccc0b8ab` mends). On Metal the kernels compile (groups of 256 and 32 threads, no group memory) and have not run.

The scene of the shut elbow and the scripts of these measurements are in `~/.local/share/palladion-rigs/fold-edges/src`, the pictures beside each other one folder up.

## Open

- Nothing. How far the usual walk is exaggerated is decided (the owner, 2026-12-24): "Between (Recommended)", natural pushed to about 1.3 times, and "Also let the scene author be able to choose. We'll need broad ranges of expresions". So `USUAL` is the default, every manner can be pushed or mixed, and there are fourteen manners of walking and twenty-five expressions of a face to begin from.
