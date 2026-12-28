# The second kept 2D shot, "The night porter": what its maker wanted, wrote and gave up

The shot that asks whether the rigs carry another character in another look, made on 2026-12-28 on `c2/figures-54` 46f3c06096 by `cinematic-2d`, who had built none of the rigs but could read all of their code. Seven generated pictures, $0.33. On the MacBook, under `~/.local/share/palladion-cinematic-2d/`: the film in `set/7-the-night-porter.mp4`, script and drawings in `held-out/b/final/`, the first complete version in `held-out/b/first/`. File names below are relative to `held-out/b/`.

**The owner's answer, 2026-12-28:** "visually good, rigging still needs work, but I'm not sure if this is what we can or should defer for later of work now. I know that advanced rigging is for later deliberately." What follows from it is in [the study](2026-12-23-c2-cinematic-2d-study.md), last section.

---

The maker was informed: `../shot-b.md`, "How it is made", says what that means.

### Before the base stands (2026-12-27, evening)

- Six pictures, $0.27 (`pictures/out/`, prompts beside them, `pictures/spend.jsonl`). `c1` sets the hall and the light, `c2` the figure. `heads`, `hands`, `crate` and `hall` were made from those two as references and came out in one style at the first try.
- **All shapes are flat, so they become vector drawings** (`P.trace`), not paintings laid into outlines. Colours are then set in code, and every part can have two: one in shade, one in moonlight.
- **The light, as planned:** the figure, the crate and the hall are each drawn twice, in shade colours and in moonlight colours, and the second is seen only inside the slabs of the windows, which stand still in the hall. So the edge of the light falls over whoever passes through it, hard. To find out: whether one figure can be shown twice with one rig, without bending everything twice.
- **Colours:** hall ink and teal, crate plum, keys, badge and arrow brass. The jacket is plum in `c2` and would melt into the crate when he lies against it: it becomes a light teal, as in `c1`, with trousers darker than it.
- **Drawings by stance** (`figure.drawn`): standing, pushing, back against the crate, bent far forward. `c2` has the first three; the fourth is to be made.
- **Heads:** profile, three-quarter, front, three-quarter to the other side: enough for the look over the shoulder (beat 6). Always say `view=` with `turn` (C2-rigs).
- **What I expect to be hard:** cheek and back flat on the wood while he slides (no word found for a body that rests on something with another part than hands and feet; asked C2-rigs); feet that run on the spot and slip; a dozen keys on one ring, each swinging by itself, that a hand then holds still.
- To be made still: the bent-forward body, the hall in its moonlight colours if recolouring the trace isn't enough.
- C2-rigs' answer (adf968f7:311): a body that rests on something with any part has no word yet. It is being begun now as one contact between a part's outline and a thing's face, and won't be in this shot's base. So cheek, back and shoulder go by marks here. **Keep the lines that this costs apart in the script (`rests` in their names): C2-rigs wants to see them.**
- For the study's page at its next landing: the owner's verdict on the remade shutter shot was a pick, "Both hold", among three answers offered (2026-12-27, 12:03Z; rigs' plan, 47c4cbef8a), with nothing written beside it.

### The base stands: c2/figures-54 46f3c06096 (2026-12-28, 02:00)

Engine on a cloud machine (shallow clone, built there in 3 minutes), drawn by the processor with `./draw`; a still takes 15 s.

- 01 **Wanted: moonlight with hard edges.** `P.Lamp(through=panes, soft=0)` on `form=P.Flat(...)`, `grain=0, brush=0` lights wall and man each at his own depth, at once and with one line, but its edge is some 20 pixels soft at 1080p even with `soft=0` (`work/t1.py`): the light's picture is coarse. **Gap: a lamp's window can't be crisp.** (Cause, from C2-shapes-svg, 2026-12-28: the light's picture has at most 1024 cells along its longer side and always gets a blur of three cells. A fault; `soft=0` is to mean hard in the 55th, for thrown shadows too. Until then: smaller panes, or several lamps with a part of the window each.) Its colours are also computed (mint became cyan); a `palette=` would have mended that.
- 02 **Instead: two palettes from one rig.** Each colour is `P.interpolate_color(shade, light, moon.value)`; a `P.View(window, given={moon: 1})` shows the whole picture with him in moonlight, and `P.Layer(view, clip=slabs)` shows that only in the slabs (`work/t3.py`). Hard to the pixel, exact colours, works while the camera moves, one figure to animate. A view always has the scene's background (`only=[man]` isn't transparent), so it has to show the whole picture; the hall's own light is a second drawing of it.
- 03 **Broken:** a limb that is a `P.VGroup` (`r.add(P.VGroup(shin, shoe, cloth), on="left leg")`) in a figure with a second side (`r.drawn("front", {...}, turn=0)`) ends in `AttributeError: 'NoneType' object has no attribute 'beside'` (`rig/staging.py:831`, `m.node` of a VGroup is None). A `P.Layer` goes. Figures drawn from one side take the VGroup.
- 04 A face's `ink=` takes fixed colours only (`TIME_VARYING_READ`), so a face can't follow a palette by its own words. Way round: build it in moonlight colours and then set every part's fill (`anselm.py`, `two_inks`).
- 05 `family_members_with_points()` of a tracing gives its groups as well as its shapes; keep those without members.
- 06 `at_pixel` of a tracing made with `crop=` counts in pixels of the whole sheet, though the crop is taken "as if it were the whole picture". Cost one round.
- 07 A tracing's shape can't be put on a figure by itself ("a member of g 'areas', which is not added with it"): a copy can.
- 08 **He stands** (`work/anselm.py`, still `t4.py`), three hours after the base was named, most of it reading; seven stills. Side view with near and far limbs, head of three views with hair, ears and cap, six hands, six keys that swing each on its own spring. Still to look at: the front view of the body and the turn, the head's turn to the other side.

- 09 **Two sides aren't enough for one who turns away.** With a drawing from the side and one from the front, the figure looking to the left was drawn as the right side bent over: jacket, belt and trousers buckled. The mirror pictures had to be given as a third side (`r.drawn("other", {n: (-x, y) ...}, turn=-1.57)` and each part flipped, `anselm.py`, `sides`). The guide says it ("and their mirror pictures for the other half"); that a head makes its mirror pictures itself and a body doesn't cost an hour. **Gap: a body's other half could be made as a head's is.**
- 10 **A hand that lies flat was drawn with its forearm at a right angle**, so `"fingers": "up"` had to be worked out: drawn once more without the forearm, fingers going on along the arm, it lies on the wood as told. And a second one, its palm to the other side, for the back against the crate.
- 11 **Places while he looks to the left.** A shift of the hips, a hand's and a foot's place are told as if he looked to the right, and are in the mirror about where the figure stands. Everything in `acts.py` goes through `stands(way, x0, ...)`, which turns places of the picture into that. **Gap: `{"at": (x, y)}` of one who has turned round doesn't mean the place (x, y).**
- 12 **ReachWarning in one play with a walk:** the reaches are measured from where he stood before the walk ("6.3 short of its place, 358% of its limb"), dozens of them, for hands that lie where they should. A real one is lost among them.
- 13 **A walk takes no figure whose place goes by a value** (`a.shift((moved.value, ...))` before the walk: `TIME_VARYING_READ`; after it: `shift(...) gives the shape of <Rig> a value to follow after a play`). His shift is an animation, and the hands on the crate need the same way once more as a value: said twice (`moved`).
- 14 `(t > a) * (t < b)` is refused (booleans); `X.where` in `X.where`.
- 15 **An act after a play of a walk:** `PLAY_READ_UNKNOWN: where a hand is is not known at this line`. Everything in one `scene.play` goes, as in the kept shot.
- 16 **The far ear flies off** when a head turns from the front to three quarters, if the three-quarter view has no far ear: it is there one frame beside the face. An ear that is a spot of skin on skin in the second view mends it (`anselm.py`, `far`).
- 17 **A finger that touches.** `r.hand("right hand", palm=<the wrist itself>, fingers=tip)` and `{"with": "fingers"}`: it turned every hand told `"fingers": "up"` a quarter round, without a word, since a palm at the joint gives no way. Worked back from the drawing instead (`touches` in `acts.py`).
- 18 **What hangs loose from himself he can't take hold of.** `{"right hand": {"at": a["iron ring"], "holds": a["iron ring"]}}`: refused, with a clear message ("a part of what is moved or turned as a whole"). `{"ring": {"at": place}}` is taken, but the ring goes on swinging about that place, and so do the keys; so does `{"keys": 0}`. **Gap: nothing holds a loose chain still.** Given up for a trick of drawn animation: another drawing of the hand with ring and keys in it, the hanging ones hidden meanwhile, the strap a line from belt to fist (`held`).
- 19 **Rests** (cheek, back): `rests_cheek`, `rests_back`, `rests_push`, `rests_r`, `rests_l`. Back: the hips so far from the wood, the crate going where his hips go. Cheek: the place of the head's joint worked back over the lean of the back and the bend of the neck to the hips; four poses of it for one slide. What it costs: the measures of his head and back by hand (.30, .21), a new try for each lean, and nothing says when it's wrong.
- 20 **A hand's drawings aren't mirrored when he turns round, its marks are.** The strap's end, a mark on the hand, came out on the other side of the fist than the ring drawn in it. Two of the hands had to be drawn for the other side (`press`, `keys`).
- 21 **`lands` is refused for a figure drawn from several sides** ("what it lies on is where it is seen, not where it is posed"). Wanted: the keys lie on the stone while he lies there. They hang on past the floor's edge; one can take it for the floor before him.
- 22 A walk's `run_time` has the arms' coming to rest in it: he stands .6 s before it is over. What comes next has to begin inside it.
- 23 **The elbow of a folded arm** goes behind the body, by `bend`, and the forearm comes out of the belly. Mended by where the hand is held, no word for "elbow down".
- First version kept in `first/` (2026-12-28), after two rounds of rows of frames.

### A fresh viewer, and the second making (2026-12-28, morning)

An agent that knew nothing of the shot watched it (its reader refused the film, so it went through all 432 frames as stills: its order of faults is a judgement from those, not from playing it). It understood the crate, the pushes and "the deadpan look out at us on the floor is the best joke"; it did not understand what he finds and why it delights him. What it found, and what I did:

- **Pushing backwards had no line of force**: hips on the wood, back upright, daylight behind him as it moved. Now he leans on his shoulder blades, low, feet before him (`rests_back(..., lean=16)`); the crate goes where the blades go.
- **Both feet swept back at once** before the big push: now one after the other. Fewer and longer steps on the spot.
- **He got up in half a second**: now over a knee, with a wait in it.
- **The finger stopped short of the point and nothing answered**: it touches now, and the claw nods.
- **An ear came off** for some frames at each quick turn of the head, and the wall was seen through his cap. See 24.
- Hands' drawings brought a piece of their own forearm: seen as a stub where the wrist bends. Cut off the drawings.

- 24 **Parts of a head whose colour goes by a value aren't recognised from one view to the next.** Like parts of two views are found by colour, among other things (`rig/twins.py`, `pairs`; `rig/meets.py`, `_colour`), and a colour that follows a value "is thought a middle grey", so ear and cheek, band and peak are all alike. Joining the views in plain colours first and colouring them afterwards draws the whole head white. The ears went well once they lay on the face itself (`over=1.0`) in the front view and were a spot of skin on skin in the three-quarter one; the cap has a dark shape under its band now. The band still goes and comes for some frames in a turn. **Gap: a figure in two palettes loses what a figure in fixed colours has.**
- 25 **His place while he is shifted in a play** isn't known to poses told in places of the picture: `Lt(t, ...)` works out by hand where he is at that second, or the hands and feet are off by as much as he has gone.

- 26 C2-rigs warned that this base can turn soft shadows and blurred things into noise in some frames (memory shared on the GPU). The film was drawn once more with `PALLADION_GPU_SHARE_MEMORY=0`: byte for byte the same file, all 430 frames. It has nothing blurred in it. Both were drawn on the processor (llvmpipe), not on a card.

- 27 **Found after the owner had judged it**, by a model that watches video and then in the frames: the far arm stands clear of the jacket in the walk (frames 31-36), the keys are missing in frame 324 and there twice in 337 (two switches one frame apart, a slip of this script). And the largest: his chest and hips hardly answer what arms and legs do. `stands` has a word for it, `tw`, that no pose uses.

#### What was given up, and what it cost

- **Given up:** light by the engine's own lamp (two palettes instead, 01, 02) · keys that he really takes hold of, and keys that lie on the stone when he lies there (18, 21) · a walk round the crate's corner to size it up (he goes up on his toes and then down with a bend of the knees; the crate has only a front) · a cheek pressed flat, that is, a face that gives (it lies on the wood and keeps its shape) · the drawing of a body bent far forward (the side drawing bends well enough).
- **By hand, in numbers:** the script is 468 lines: 194 for the figure, 76 for hall and crate, 36 for how he stands, 162 for the shot. The shot has 58 body poses written out, most of them places of hips, hands and feet read off the picture. By the measure of `how-to-look.md` (half the script frame numbers and hand corrections) that is a lot: he acts because each pose was placed.
- **What went by itself and well:** the walk with its two moods, knees and elbows from where hands and feet are, the late arrival of hands (overlap), keys on their springs, a face from words and mixes of them, head and body turning through their drawings, a view of the same scene in another palette under a moving camera.
- **Time:** about five hours from the base standing to the final film, a good part of them waiting for films drawn on a processor under load (4 minutes small, 8 full size). Pictures: 7, $0.33.

#### The shot as planned (17 s; floor at y = -3, frame 14.2 wide; crate 4.6 x 3.1, its left edge at x = -.6)
| s | |
|---|---|
| 0-2.2 | walks in from the left through two slabs of light, careful; sees the crate, stops at x = -2.3 |
| 2.2-3.5 | sizes it up, pulls his cap straight |
| 3.5-4.9 | both palms on it, a polite push; nothing |
| 4.9-8.0 | everything: body one slanted line, feet run on the spot; slides down until his cheek is on the wood; stays there a moment |
| 8.0-9.0 | turns round (front view in the middle), back against it, heels in |
| 9.0-10.7 | legs push: it goes .35, stops, goes 1.3 more than he thought; he leans on nothing; the lid jumps, falls back crooked, the claw is out |
| 11.0-12.6 | catches himself; sees it over his shoulder; stiff; only the keys swing; takes hold of them |
| 12.6-17 | turns, bends in from far, nose first, one finger, taps the point; delight; camera closer from 12.6 on |

Hall, crate and claw to be traced or drawn in two palettes, their own slabs of light at their own depth: the hall's is a second drawing of it, the crate shares his.
