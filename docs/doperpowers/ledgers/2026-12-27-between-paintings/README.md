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
- **Legs that pass each other**: neither is good. The paintings stand half a stride apart, and the two legs look alike. The interpolator breaks the swinging foot for some six frames; the model shows a third leg for about ten, and told in words how two legs take turns it made her hop. **Three drawings more** (the foot just lifted, the legs side by side, the foot about to come down; an image model from the two neighbours, $0.05 each) leave about two frames with a soft foot. Two of the new gaps, two frames long each, are held instead of filled. `girl-with-three-drawings-more.mp4` and `girl-full-after-three-more.mp4`.
- **How the build can tell.** The interpolator lays the two moved paintings over each other; the share of the figure where it takes some of both while the two show unlike paint is the doubt of a step. With the line drawn at 0.11 it found by itself every step where an arm or the whole body was lost (0.15 to 0.32), at the price of one harmless one (the apron's folds, 0.23). It does not see a small swinging foot (0.07 to 0.10, as much as steps that are good), so the author still looks, and can name the guide for a gap. Three others did not separate the steps at all: how sure the match is, whether each painting's paint can be found again half way, and whether one thing stands in two places (`check.py`: 0.000 to 0.003 for the third leg).
- **From the key paintings alone**, without the painted in-betweens, the smith is right and the girl is not (she kicks, and lifts her hands out again). The painted in-betweens keep the model on the author's way; where the build is in doubt it can say between which two paintings one more would help.

## An eye on every step

`ask.py` shows a vision model eight moments of a gap and asks what is wrong. 58 gaps, two passes with Claude Sonnet 5.6, one cent a gap: all 13 that I hold for wrong were named both times (three with a third leg, two with a leg or foot no body has, eight with a limb half clear or melted), and two or three more, among them a hand that was there. Claude Haiku 5.5 at a fifteenth of the price missed the longest third leg. Two figures of one film, and the judge of what is wrong was I.

## The way without finished pictures

`way.py` cuts each painting into pieces that move alike, lays them on nets, gives every place the moment when it is handed over, and carries what neither painting shows as patches. Six gaps: 22 to 65 KB for the nets, edges and moments, 21 to 204 KB for the patches. Frames made so look like way 4's, but with thin ragged bits at the edge of a sleeve and faint cracks on the wall at four times the size, and in the two hardest gaps 3.4 and 5.9 % of the picture is still the guide's. The design that follows from it: [the way between two pictures](../../specs/2026-12-28-c2-between-pictures-design.md).

On an L4, the whole 2D node, the least of 80 with other jobs beside it (`nets.py`, two paintings over the frame, one half clear over the other):

| | 1080p | 4K |
|---|---|---|
| Two pictures | .18 ms | .68 ms |
| Each on one net | .57 ms | 2.24 ms |
| Each in 12 pieces with nets | .68 ms | 2.42 ms |

## Time

The film's paintings stand for half a second and change within a tenth. A figure that goes on moving at those moments still darts from pose to pose, however good the frames between. When each move is given a part of the standing before and after it (up to 0.26 s before, 0.14 s after), neighbouring frames lie closer together and the arm no longer crosses in four of them. So the timing of the moves is the author's as much as the paintings are, and the default has to be the one for continuous motion.

## Cost

On the L40S. Match and paint: about 0.6 s a frame of film, once, 6 to 8 GB of the card. The video model: 131 s for nine gaps, 6 GB of the card with its weights read in from main memory (22 GB of it), 24 GB of the card without. The eye and six tries of the three drawings cost $1.60 together; no paid video model was used.

**The trial's scripts**, in the order in which they run: `prep.py` puts the paintings in the room as the film does, `stepped.py` makes the film as it is, `vfi.py` way 1, `roma.py` and `carry2.py` way 2, `ltx.py` way 3, `matte.py` cuts the figures out, `pick.py` measures the doubt of each gap and chooses its guide (0.11), `film.py` makes way 4, `films.sh` the films side by side; `drawn.py` puts a drawing made later into the room, `strips.py` and `ask.py` are the eye, `way.py` and `nets.py` the two trials for the design. The guides, paintings and scripts stay on the L40S in `~/.local/share/c2-between/` (3 GB); its `setup.sh` sets a new machine up in a few minutes and says where the video model is to be had again.
