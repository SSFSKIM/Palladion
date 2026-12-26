# The kept 2D shot, "The shutter": what its maker wanted, wrote and gave up

The diary of the shot that judged the tools for drawn characters (`docs/doperpowers/plans/2026-12-24-p1-c2-rigs-themes.md`, "The shot that judges them"), as its maker wrote it. The maker was an agent that had built none of it. It worked on 2026-12-26 from a one-page brief and `docs/authoring.md` alone, on `c2/joined` 794d8d7e72, for about an hour and a half; 19 generated pictures, $1.00. The film is in `~/.local/share/palladion-cinematic-2d/set/6-the-shutter.mp4` on the MacBook, its script and drawings in `held-out/a/` there.

**The owner's answer, 2026-12-26, asked whether it holds up beside the film whose four shots reach the bar:** "nearly. charector acting and cloth is still what's awkward, but I'm not sure whether this is what has to be worked today or planeed to be enhanced later." What follows from it is in `2026-12-23-c2-cinematic-2d-study.md`, last section.

The film is a reference sample from now on: whatever is tuned on it is judged on another.

---

## Diary of "The shutter"

### Plan (written before drawing)
- Side-on stage. Lamp left of centre (warm), shutter upper right (cold). She comes from the left, always faces right. So before beat 6 she is lit from behind her walk, and after it the light is in her face: the light changes sides with the story.
- She passes under the lamp, takes the rope without looking, and is already leaning away to the next thing when the rope doesn't give. All comedy comes from her keeping going and the rope not.
- Rope length to her hands is constant while the shutter is stuck: her hands go on a circle round the pulley. That makes the tightness true by construction instead of drawn.
- Final three seconds: slow push to her face. Dust in the light, the scarf end, loose strands and the rope go on moving.
- Drawing: parts painted by the image model in neutral light, cut out as outlines, the painting laid in as the fill (`ImagePaint`), so that the engine's lamps can light them. Eyes, brows, mouth from `P.Face`.

### Log
- 01 Concept: two figures and a room, $0.12. `hedda2` is her: nose, sideways look, bell of a coat. `--res 2K` has no effect, pictures come out 1536 x 864.
- 02 Nine parts and three states of the room, $0.85 in all. The room edits keep their register to half a pixel, so crossfades between "lamp", "dusk" and "open, starlight" work.
- 03 `ImagePaint` as the fill of an outline works on a rig better than I hoped: the painting bends with the arm and the scarf, and the lamp lights it, seam and all. This decides the technique.
- 04 Trap: `P.ImagePaint(file, width=w, height=h, at=(x, y, 0))` on a part of a figure, and then `figure.shift(...)`: `at` stays where it was typed while the shape goes on, and since a paint with a size repeats, every part showed four quarters of its painting. The guide does say "it lies where the shape stands before the first play", but a figure is built at the origin and then put in its place, so this is the first thing that happens to everybody. It cost me about ten minutes and two wrong explanations (I first thought `at=` meant a corner). Way round: no `width`, no `at`; each picture is cut to exactly the box of its outline and then covers it.
- 05 For the same reason I turn and squash the files beforehand, not by `angle=` and `height=`.
- 06 `fade_to` for the far arm and leg (guide: "arm.copy().fade_to(...)") is refused for a shape painted with `ImagePaint`. I write darkened copies of the pictures.
- 07 Wanted a three-quarter figure whose near and far shoulder stand apart, but the walk of a figure in profile. `profile="right"` with joints typed as "right shoulder" and "left shoulder" and chains without the side does it; the guide doesn't say so, the error message led there.
- 08 First blocking of all seven beats, 17.6 s, unlit: built at the first try from one `P.Walk` and one `P.Act` of poses, with the hands `{"at": dot on the rope}`. The story reads. Wrong in it: a drawing named in a pose far apart in time is blended over the whole time between (her coat turned into the sitting coat two seconds early), so drawings go into an act of their own with `within=0`. Her arms drift up during the walk for the same reason: poses need a pair of times, `(from, to)`.
- 09 Hands on a rope that is tight between her and the shutter: I wanted "the rope goes where her straight arm takes it". Nothing in the guide for it. I solve it myself in an expression: where the circle of the rope round the pulley meets the circle of her arm round her shoulder, from `h["right shoulder"].live`.
- 10 `./draw film` at 1280 x 720 fetches a lossless file of 347 MB, at some 30 KB/s here. I wrote `look.sh`, which compresses on the machine that draws and fetches 9 MB; it also draws only the seconds I'm working on.
- 11 The rope's swing wants to follow her shoulder, and her hand wants to follow the rope: "EXPR_READ_CYCLE ... Joint (node 144)". The number doesn't say which joint. I compute the shoulder from her chest and neck instead, which don't depend on the hand.
- 12 Rope between her body and her near hand: I wanted to put it into the figure between two parts. `Rig.add` only takes what is on a joint or a chain. Rope goes behind her, its loose tail before her.
- 13 `{"gaze": ..., "head": .35}` turned a three-quarter head on to a full profile, where the second eye and the mouth slide off the edge. For the moments that count I say `turn` myself and let only the eyes look.
- 14 `turn` of a `P.Face`: I gave `view=.75` and then said `turn=.75` for "as drawn". It turned her on to a full profile. For a single face `turn` counts from the drawing; for a `P.Head` it counts from the front. The guide says only the second. Three rounds of wrong acting came from it.
- 15 `palladion encode` fails on the processor ("no vulkan device on this host can be used"; the log says "lacks samples.4x"), `palladion master` works there.
- 16 The scarf that lands on her face is the same loose chain that hangs from her neck, with a pose given to its first joint and its spring left on: `{"near0": 178*D, "near3": 45*D, ...}`. That a chain can be posed and loose at once isn't said anywhere, and it is the best thing in the figure: the throw is mine, the lateness is its own. `weight` had to go down to .25, or it falls back at once.
- 17 A lamp may follow a dot that has a place by a value, but the dot must itself be added to the scene (`MANIM_FORM_UNSUPPORTED: this scene reads Dot, which nothing puts on screen`). The message didn't say which dot; its line number did.
- 18 Light. Wanted: the lantern is her main light until beat 6, then the window. "The first lamp counts", and which one is first can't change. So there is one lamp that travels from the lantern to the window in five frames while its colour goes from orange to pale blue, and a second, directional one, that draws the lantern's orange on her back afterwards. In motion nobody will see that the lamp crossed the room.
- 19 First lit frame, 10.6 s: far better than I expected from flat cut-outs. The seam breaks into dabs, the coat's shade goes violet, the painting stays visible inside it.
- 20 First whole lit film. What it lacks, at full size: the glasses cover the brows, so the last face can't act; her cheek is dark in the starlight; the legs, stretched to 1.85 to reach the floor before her, are sticks; the rope is a plain bar.
- 21 A seated figure from a standing one: hips down to the floor and the legs forward don't work under a coat. Legs that lie towards us or away can only be stretched, which makes them long, not foreshortened. So she changes, in the frame before she hits the floor, into a seated coat and a pair of boots that kick on chains of their own. It is a cheat that works because of the speed.
- 22 **First complete version kept** (`first/`), 17.9 s, about 50 minutes after opening the brief, pictures $0.85. Known weak: the scarf passes beside her face instead of blinding her; she isn't cross long enough; the last mouth is a straight line and the face more astonished than moved; the walk hasn't been looked at closely.
- 23 A sheet of 16 faces (`work/faces.py`), made in 17 s, was the most useful single step of the day: the names in `P.Face` (sulking, content, amazed, in pain) are worth more than any numbers of mine. Which names there are I got only from an error message; the guide names five of 25. A brow that is a drawing of mine gets thin as a hair in "sad", "tender" and "determined"; I choose expressions that don't use those.
- 24 `./draw` sends and fetches the whole of `work/`, films too, which stood for minutes on this line. From its script, it would also bring the far copy of a file back over one edited here meanwhile; I didn't see that happen. Since then I use my own `lookstill.sh` and `look.sh`.
- 25 The judged film of the first version: submitted 11:48, here at 12:01, 47 s of that work. In the one frame I looked at closely it shows what the processor's film shows.
- 26 Shutter: I first moved a picture of the whole dim room upwards behind a clip in the shape of the opening. For three frames the floor and the telescope's cloth slid past in the sky. Seen only frame by frame. A clip inside a clip (`P.Layer(P.Layer(room, clip=hole).shift(...), clip=hole)`) puts it right.
- 27 Second pass: she comes from outside the frame, sulks after the scarf, opens her mouth to complain and forgets it; the camera ends on her face alone; stars twinkle; the hands lie down on her knees.
- 28 Showed the second pass to a fresh viewer (a subagent that was told nothing). It read the whole story, and the turn from cross to moved worked for it. It named what I had stopped seeing: the thrown scarf stood in the air like a snake; a gap in the rope beside her hand; she changed into the seated figure without an impact; spitting in her hands read as a shrug; a dark patch on her cheek in the last picture looked like a beard.
- 29 The scarf over her face: **gave up** having the hanging chain do it. A chain on joints goes round as a hose does; it can't lie on something. I wanted "this cloth falls on that head and stays there". Instead: a drawing of its own of the scarf draped over her head ($0.15), on a loose chain of its own, exchanged for the hanging one in one frame while it flies. It looks right because the fall hides the exchange.
- 30 The gap in the rope: hands at the end of a reach stop where the arm ends, without a word; her fist closed on air .15 units from the rope. I'd have liked a warning "the hand doesn't reach". Moved her closer.
- 31 The rope can't pass before the coat and behind the hand at once, since a figure is one thing in the order of drawing. I lay short pieces of rope over her by hand, for the seconds when it shows. Wanted: give a thing from outside a place between two parts of a figure.
- 32 The impact: head and body on a squash of the back chain (`{"body": {"stretch": .8}}`) for two frames, boots that fly up, dust, the camera dropping by 7 hundredths for one frame.
- 33 The dark cheek was the scarf's own shadow on the face, thrown upwards by a light from above right; `h.light.shadow` down to .3 after the shutter opens, and `h.light.more` up.
- 34 Second fresh viewer, told nothing, saw the third pass: followed every beat, was moved most by "the turn from snarl to wonder", then by the hands forgetting the rope; nothing against the walk, the face, the light, the camera. Left: three exchanges of drawings that jump (into the sitting coat, scarf on, scarf off), the glare too long, the spit invisible, no breath at the end.
- 35 For these: two frames of blur over the figure while she falls, and over the scarf's end as it lands and as it is torn off. **Wanted** motion blur along the way she moves; `set_blur` is the same in all directions, and flat 2D gets no shutter. The rope swings clear of her hands while she spits. She takes a breath before the last smile, and the sky is a second light in her eyes.
- 36 Found in my own film before the last render: three of the nine drops of spit never went out and hung in the air to the end of the shot; and the film had grown to 18.4 s, since an act lasts until its last joint has come to rest, about .6 s after my END. Now 18.0 s.

### What it is, at the end
18.0 s, 432 frames. 19 pictures, $1.00. About an hour and a half from the brief to the last version. How each round was looked at: rows of frames and single frames; nobody has seen it play. Two viewers (subagents) judged it from rows of frames too, the second one the version before the last changes (34, 35), which only I have looked at.

### Weakest, in my own judgement
1. The fall. She goes from one drawing to another in one frame (31, 32, 35). At speed it is a jump that the light and the blur excuse.
2. The scarf on her head is seen to be another drawing than the one round her neck: narrower stripes, no visible way from the one to the other.
3. Between the glare and the grip (4.4 to 7.4 s) she is one block. The coat has no folds that answer her arms, and she can't bend at the waist.
4. The rope is plain vector work beside the painted figure, and in the pull her near fist lies on it more than round it.
5. The shutter going up is a flat panel, a little narrower than its opening, for some three frames.

### What I most wanted and didn't get
1. **Cloth that lies on something.** A scarf or a hem that falls on a head, a shoulder, a floor, and stays there. A loose chain knows only its own weight and where it is fixed.
2. **A body that sits down.** From standing to sitting under a coat, with thighs that come towards us. `stretch` lengthens or shortens a leg; there is no in-between of two painted bodies, so it is an exchange.
3. **A thing from outside between two parts of a figure, and a hand that closes round it:** the rope behind the fingers, before the coat. And a word when a hand told to be somewhere doesn't reach it.

After these: blur along a movement; a list of the names a face and a walk know, in the guide; a paint given at a place to go with the figure it was put on.

### What worked without a fight
The lamp on a painting laid into an outline, seam and dabs and all. A chain that is posed and loose at once. Poses at pairs of times. The names of the expressions. The rope tight by arithmetic: her straight arm and its length say where it goes.
