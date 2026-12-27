# Between paintings: how a figure goes on from one whole painting to the next

A trial of 27 December 2026, made before anything is built for good. `tools/` is its code as it stands; it is not part of the package.

**Goal.** A figure, creature or thing that exists as a row of whole paintings moves continuously between them at any frame rate: every frame looks painted, nothing is doubled, swims or stands half clear, and the author does little by hand. The held beat of 8 or 12 drawings a second stays there as a choice.

**The films** (judged from their frames, not yet by an eye watching them play; on the MacBook, `~/.local/share/palladion-rigs/between/`, at 60 a second): `smith-four-ways.mp4` and `girl-four-ways.mp4` show ways 1, 3 and 4 of the table beside the film as it is; `smith-moves-given-time.mp4` shows what "Time" below says; `…-full-before.mp4` and `…-full-after.mp4` are the whole picture.

**The two samples**, from the film "Light comes in lumps": the smith wipes his forearm (0:10 to 0:14.6, 13 paintings, a big figure, cloth, an arm across the body), and the girl runs in, kneels and plunges her arms in the bucket (0:24, 15 paintings, crossing legs, a swinging dress, splashing water).

## What each way does

| | what it is | good | fails |
|---|---|---|---|
| 1. Plain interpolation | RIFE 4.26 between each two neighbours; 0.1 to 0.5 s a frame | strokes of the cloth, breathing, turning heads, water, any step where neighbours are near each other | where a limb goes across the body in one step: the hand and forearm are half clear or gone for two or three frames |
| 2. Paint carried along a dense match | RoMa v2 says where each place of one painting lies in the other (0.9 s a pair), both are moved there and joined | the painting's own strokes, at full sharpness | the same large steps, there as doubled limbs; a bare rim where something is uncovered |
| 3. A video model held to the paintings | LTX-2.3 (open weights), each painting given as a frame it must pass through, 16 frames of its own time to a gap | acts the large steps as an animator would: the cloth is drawn off, the arm swings down, the apron behind it is there | its paint is smoother than the painting's; between paintings that are close it invents (the cloth turned into a knitted block; a third leg in the run); its pace is uneven |
| 4. **Motion from 1 or 3, paint from the paintings** | the frames of 1 or 3 are only the guide to where everything is; each film frame is painted from its two paintings through the match, and only what neither of them shows keeps the guide's paint, in their tone | the paintings' strokes and weave stay, no doubled limb; 85 to 99 % of every frame is the paintings' own paint | what the guide has wrong (a third leg) stays wrong; a hand that crosses the picture in four frames is soft |

Way 4 is the one to build.

## Which motion wants which guide

- **Near steps** (the strokes, a turning head, cloth that stirs, water): plain interpolation as the guide. It is free, quick and stays with what is painted.
- **A limb across the body, a body that goes down, anything that is uncovered**: the video model as the guide.
- **Legs that pass each other**: neither is good yet. The paintings stand half a stride apart, and the two legs look alike. The interpolator breaks the swinging foot for two or three frames; the model shows a third leg for about ten, and told in words how two legs take turns it made her hop. The girl's film uses the interpolator there, the smaller fault. One more painting in such a gap should cure it; that has not been tried.
- **How the build can tell.** The interpolator lays the two moved paintings over each other; the share of the figure where it takes some of both while the two show unlike paint is the doubt of a step. With the line drawn at 0.11 it found by itself every step where an arm or the whole body was lost (0.15 to 0.32), at the price of one harmless one (the apron's folds, 0.23). It does not see a small swinging foot (0.07 to 0.10, as much as steps that are good), so the author still looks, and can name the guide for a gap. Two measures tried first did not separate the steps at all: how sure the match is, and whether each painting's paint can be found again half way.
- **From the key paintings alone**, without the painted in-betweens, the smith is right and the girl is not (she kicks, and lifts her hands out again). The painted in-betweens keep the model on the author's way; where the build is in doubt it can say between which two paintings one more would help.

## Time

The film's paintings stand for half a second and change within a tenth. A figure that goes on moving at those moments still darts from pose to pose, however good the frames between. When each move is given a part of the standing before and after it (up to 0.26 s before, 0.14 s after), neighbouring frames lie closer together and the arm no longer crosses in four of them. So the timing of the moves is the author's as much as the paintings are, and the default has to be the one for continuous motion.

## What to build

**The primitive: a row of paintings with a way between each two.** For every gap the package holds, at steps along the way, small fields that say where each place of the picture lies in the one painting and in the other, how much each of them counts, and a patch of paint for what neither shows. The renderer samples the two paintings through these fields at any time, shutter step and size. A frame stays a pure function of package, time and settings; nothing learned runs at render time. How much room the fields take in a package has not been measured.

- **The author** gives the paintings and the moments, as now. The default is continuous. `beat=12` (or 8) holds the drawings as the film does today, and a single gap can be told which guide to take, or be held.
- **The build** works the ways out once per pair of paintings and keeps them in the blob store by the paintings' content, so a change of timing costs nothing. It reports the steps it is in doubt of, with a picture of the worst moment.
- **The guide** is the interpolator by default, on the build machine. The video model comes through the materializer, either the open one on a machine of ours or a paid one, and only for the gaps that need it.

**What else it opens** (none of it tried yet). Creatures, cloth, flames, smoke and water that exist as paintings; faces between painted expressions; a turnaround into a turning figure; storyboards into an animatic; a place in two lights or two seasons; a figure drawn on twos in a scene whose camera moves at 60, which now can also blur by the shutter, since the fields are its motion. A rig with parts and this can stand in one shot; where a rig exists it stays the better way for long acting, since a row of paintings has only the poses that were painted.

**Where it caps what a film can show.**
- Each figure moves only along the row it was painted in. It isn't directable the way a rig is.
- The model's picture is about 1024 pixels wide, and what neither painting shows comes at that sharpness.
- Very fast hands (across the picture in four frames) are soft. A shutter would blur those frames anyway, and moves with more time have fewer of them.
- Light that is painted into the figure moves with it. The light of the scene goes over it as over any painting.
- Where the model has no idea of the anatomy, a painting must be added.

**Cost, measured on the L40S.** Match and paint: about 0.6 s a frame of film, once, 6 to 8 GB of the card. The video model: 131 s for nine gaps, 6 GB of the card with its weights read in from main memory (22 GB of it), 24 GB of the card without. Nothing was spent on paid models.

**The trial's scripts**, in the order in which they run: `prep.py` puts the paintings in the room as the film does, `stepped.py` makes the film as it is, `vfi.py` way 1, `roma.py` and `carry2.py` way 2, `ltx.py` way 3, `matte.py` cuts the figures out, `pick.py` measures the doubt of each gap and chooses its guide (0.11), `film.py` makes way 4, `films.sh` the films side by side. The weights and the guides stay on the L40S in `~/.local/share/c2-between/`, whose `setup.sh` sets a new machine up in a few minutes.
