# 3D generators compared

Which way gets a person, an animal or a natural thing from words into a film that looks finished: our open models, a paid service, a library or a script? Stage 0 of [`C6-3d-assets`](../specs/2026-12-26-3d-assets.md), 27 and 28 December 2026, on `scratch/meshes-compared`. $27.60 of the $100 allowed were spent.

## The answer

**Buy what has a face, make the rest ourselves, and paint over a mesh only when it gets a coat.**

| kind | default | when that service is gone | price, waiting | steps of ours on its look |
|---|---|---|---|---|
| **animal with fur** | **Hi3D 3.0** (`2048quality`), from a picture whose whiskers and loose hairs are painted out first. For an animal that carries a shot, Tripo H3.5 at the same time, and the better one taken | Tripo H3.5 | $0.90, 7 to 8 min; Tripo $0.50, 2 to 3 min; then 10 min of our card | all: colours anew, light out, eyes as balls, coat, whiskers |
| **person, dressed figure** | **Hi3D 3.0** | Tripo H3.5 (Meshy 7.5 while there is a plan) | $0.90, 6 to 9 min | none on the colours. Study 15's face and hands go on as they are |
| **statue, bust, a thing that museums have** | **a scan from a library** (Poly Haven, Smithsonian: free) if the film can use the one there is | Hi3D 3.0 | 0; else $0.90, 7 min | none |
| **plant, food, shell: natural, without a face** | **Pixal3D and TRELLIS.2 on our card, both, and the better one taken by a look** | Meshy 7.5; without a plan Tripo H3.5 | 0, 4 to 10 min of a card each | none; if only the colours are poor, colours bought from Hi3D ($0.30) or Meshy ($0.20) |
| **made thing: device, vessel, building, fittings** | **a script** | Hi3D | 0, 20 to 35 min of an agent | none |

What a lock must keep is **the delivered file itself**, with its hash, beside the picture and the request: no maker gives the same mesh twice, not even Tripo, whose documents promise it.

**To build into the materializer first**, in this order:

1. **Hi3D's call, then Tripo's,** as requests that are written down before they are sent, with the file fetched at once and kept as the lock's truth. Both sell single jobs, neither needs a plan. (Tripo's job is found again by our own id; Hi3D's only by its `task_id`, so one at a time until that is written down.)
2. **The picture made ready for a mesh**: one thing, whole, plain ground, whiskers and single hairs gone. This one step brought Tripo's rabbit from -2.6 to +0.6.
3. **Setting up what comes back**: turned as the picture has it, on the ground, in its real size, thinned to 200,000 triangles, its fine relief kept as a picture. No service delivers that; ours is `stood.py` and `thin.py`, a minute of one processor.
4. **A sheet for the author's eye** (close, whole, round) before anything is built on a mesh: all but Meshy spoilt a subject outright, and another request costs less than the next step on a bad mesh.
5. **The coat with its eyes** for animals (study 17's steps), and nothing of the painting for the rest.
6. **Bones by SkinTokens** held to a skeleton's grammar (C6's `card/rig.py`).

**Not worth paying for:**

- **A standing plan of Meshy.** Its meshes are as good as Hi3D's in the mean (+0.8 and +0.7), it never made the worst of a subject, and it is five times as fast. But Hi3D and Tripo sell single jobs, and Meshy's $22 a month pay only from some 25 things with a face in that month on. For such a month it is the one to take.
- **Bones**: SkinTokens gives as many for nothing.
- **A second texture** for a mesh that was bought with one.
- **Parts**, except when a film takes a thing apart (then Tripo, $0.40).

**How sure this is.** The row of made things rests on the earlier blind comparison, which code won in all seven, and on the diver's metal here; no made thing by itself was compared. One mesh for each maker and subject, eight subjects, judged by eight fresh agents (two a round) and me, not by people. The two judges of a pair chose the same one in 182 of 211 pairs. Certain: faces are bought, and for an animal the finish with a coat gains more than any maker. Likely, but tried on one rabbit only: of that finish it is the coat that gains, not the new paint without light. Not certain: which service is first for a face. Hi3D has the best mean over the five (+1.6; Meshy +1.3; Tripo +0.1, or +0.7 with its rabbit without whiskers), but Meshy made the best astronaut and Tripo the best bear. Not tried: Hi3D's `2048master` ($2.90), a second mesh of the same subject from the same maker, several views as input.

## The blind scores

Two judges for every pair, who knew nothing of routes: close, whole, and from six sides (after the later steps, from two). A maker's score in a subject is the mean over its pairs there: 3 beats all others by far, -3 loses to all by far.

The judges' words and the keys to their pairs are in [`judged/`](2026-12-27-3d-generators-compared/judged/) (`scored.py` reads them).

**As delivered** ([sheet](2026-12-27-3d-generators-compared/delivered.jpg)):

| subject | Hi3D | Meshy | Tripo | Pixal3D (open) | TRELLIS.2 (open) |
|---|---:|---:|---:|---:|---:|
| astronaut | +1.4 | **+2.5** | +0.6 | -1.8 | -2.8 |
| diver | **+2.2** | +0.6 | +0.8 | -1.6 | -2.0 |
| rabbit | **+1.9** | +1.6 | -2.8; without whiskers +0.5 | -1.2 | none |
| bear | +0.9 | +1.0 | **+2.0** | -1.9 | -2.0 |
| statue | **+1.6** | +1.0 | -0.2 | -1.1 | -1.2 |
| horseshoe crab | -0.4 | -0.2 | -0.2 | **+1.9** | -1.0 |
| strawberry | 0.0 | -0.1 | -1.6 | 0.0 | **+1.8** |
| cacao pod | -2.2 | +0.1 | +0.2 | +0.9 | **+1.0** |

**After the later steps** ([animals](2026-12-27-3d-generators-compared/animals.jpg), [things](2026-12-27-3d-generators-compared/things.jpg)); in brackets what the steps gained against the same mesh as delivered:

| subject | Hi3D | Meshy | Tripo | Pixal3D | TRELLIS.2 |
|---|---:|---:|---:|---:|---:|
| rabbit | **+2.2** (+3) | +1.0 (+2) | -2.6 (+2); without whiskers +0.6 (+2.5) | -1.2 (+2) | |
| bear | +0.4 (+2) | +1.2 (+2) | **+2.5** (+3) | -2.9 (-2) | -1.2 (+1) |
| astronaut | +0.2 (-2) | **+3.0** (0) | not drawn | -1.3 (0) | -1.8 (+3) |
| diver | **+1.5** (-2.5) | -0.3 (-2.5) | not drawn | +0.7 (-2.5) | -1.8 (-2) |
| statue | **+2.3** (0) | +1.7 (0) | not drawn | -1.5 (-1.5) | -2.5 (-2.5) |
| horseshoe crab | **+1.7** (0) | +0.7 (-1) | not drawn | -1.8 (-3) | -0.5 (-1) |
| strawberry | **+1.7** (+1) | -1.5 (-2) | not drawn | -0.7 (-1) | +0.5 (-1) |
| cacao pod | -0.5 (-1) | **+0.8** (-1) | not drawn | -0.7 (-1) | +0.3 (0) |

What that says:

- **A coat gains more than any maker.** Nine of ten coated animals beat themselves as delivered, by 2.2 points in the mean (new paint and light taken out are in that, see below). (The tenth is Pixal3D's bear, whose form is torn: hairs show every hole.) A coated Pixal3D rabbit, free, is judged level with Hi3D's uncoated one and above Meshy's. But a coat mends no face: the bought bears without a coat still beat TRELLIS.2's with one.
- **Without a coat the later steps harm.** Of 24 things painted anew 2 got better, 6 stayed level and 16 got worse: copper turned to clay, white patches on faces, seams, seeds smeared. The two that gained were TRELLIS.2's astronaut, who had no eyes before, and Hi3D's strawberry. Study 17 has drawn the same rule from its own things (`58971785bb`).
- **The stand-in for light inside a thing harms too.** Strawberry and bust with it lost all 8 judgements against the same without, by 2 to 3 points, for the hard edges of its shadows. The scores above are those without it. C5's real light inside is worth waiting for.
- **Whiskers.** Tripo and Meshy make a solid stick of every whisker that the picture shows, and a coat makes a hairy stick of it. [With the whiskers painted out of the picture](2026-12-27-3d-generators-compared/whiskers-out.jpg) Tripo's rabbit has none and Meshy's a few. Finished, that rabbit beats Pixal3D's and the whiskered one clearly, and stands a little behind Meshy's and Hi3D's (ragged at the chin).
- **Our painter can spoil what was good.** It drew Pixal3D's bear in another pose than the mesh has, laid a second bear's face on its flank, and an eye went into its ear. I had it painted once more from other seeds, the only thing that got a second try, because the fault was ours and not the mesh's. The pose held then, and that bear is still the last. A painting's pose has to be compared with the mesh's before it is laid on.
- **It's the thing, not the engine.** Cycles, with the same window, lens and size, shows the same faults on the same meshes ([sheet](2026-12-27-3d-generators-compared/cycles.jpg)); Palladion's pictures are a little stronger in contrast. This is by my eye, without a blind round, and for the things without a coat: the port to Cycles has no eyes for the finished animals.

**Which colours carried light.** Everything **as delivered** kept its maker's colours, with whatever light was in them: nothing was taken out. Everything **finished** was painted anew and then had its light taken out by PRISM-Flux, picture by picture, so what the brackets above call the gain of an animal is three things at once: new paint, light out, and the coat. (C6 now takes the light out with Marigold V2, before the picture is laid on; that wasn't tried here.) Two observations say that it's the coat that gained:

- The gain doesn't follow the light. As delivered / gained: bear Hi3D .57 / +2, Tripo .29 / +3, TRELLIS.2 .19 / +1, Meshy .06 / +2; rabbit Meshy .46 / +2, Hi3D .36 / +3, Tripo .28 / +2, Pixal3D .17 / +2. Meshy's bear had next to no light to lose and gained as much as Hi3D's, which had the most.
- The one animal that was judged with new paint and light out but **without** its coat, Pixal3D's rabbit, lost to its own untouched colours, by a point with both judges. With the coat it won by two.

That is one rabbit and no even test. What is missing is a coat over the maker's own colours, with their light in and with it out.

Those figures (the table below has them all) are no pure measure of light: they say how much paler one side is, and a rabbit's belly is pale by nature. Of the three finished animals that were kept, Hi3D's rabbit still has .21 (from .36), Tripo's bear .32 (from .29) and Meshy's rabbit .35 (from .46), each from the same side as before. How much of that is fur and how much is light left in, I can't tell. What stands out as light is what one maker has and another hasn't on the same subject: **Hi3D's bear (.57 against Meshy's .06)**, and Pixal3D's cacao pod (.42 against Hi3D's .09). So Hi3D, the default for faces, is the one whose colours most need the light taken out under a coat.

**Library and script** ([sheet](2026-12-27-3d-generators-compared/library-and-script.jpg)), against mesh makers' things as delivered:

| | result |
|---|---|
| marble bust, a scan from Poly Haven | beats Hi3D's and Meshy's statue, +1.5: chips and stains that nobody invents. But it is the bust they have, not the one that the words ask for |
| horseshoe crab, the Smithsonian's scan | loses by 2.8: a museum's dry, empty, pale shell without legs |
| cacao pod, by script | beats Meshy, Pixal3D and TRELLIS.2, +2.2; an agent wrote it in some 20 minutes |
| salvage diver, by script | his metal is praised as the best of all, but he loses to Hi3D and Meshy by 2 points for a face like a puppet's; he beats TRELLIS.2's by 2. Some 35 minutes |

So the best diver would be the script's helmet round a bought head. What the script's author missed in the SDK: light inside materials, a room to mirror in metal, joining, cutting and sweeping of solids, a value for each vertex that shaders can read, noise in shaders, strands.

**Colours bought for a mesh of ours** ([sheet](2026-12-27-3d-generators-compared/paints.jpg)): Pixal3D's rabbit and strawberry with its own colours, with those of three services, and with our own painting. Blind over all pairs: Hi3D +1.2 ($0.30, 200 s), Meshy +1.1 ($0.20, 50 s), Tripo -0.7 ($0.20, 90 s: the best on the rabbit, but a flat red strawberry), Pixal3D's own -0.7, our painting -0.5 on the strawberry and -1.6 on the rabbit without its coat. So for an open mesh whose form is good and whose colours aren't, 20 to 30 cents help.

**A coat on a body that bends** ([pictures](2026-12-27-3d-generators-compared/rabbit-hops.jpg), [clip](2026-12-27-3d-generators-compared/rabbit-hops.mp4)): Meshy's rabbit with Meshy's bones and clips, its 300,000 hairs carried along, sits, sniffs and hops twice in our engine. By my eye the coat holds: no hair stands off, no skin shows, it keeps its light. What is wrong is the movement: the service's hop hangs in the air and the hind legs hardly stretch. The clip has every second frame, each drawn as a scene of its own, so it says nothing about speed.

## How it was compared

Eight subjects: the five that lost against the best films (astronaut, rabbit, bear, strawberry, statue), and three that a fresh session, which knew nothing of this comparison, named for real films (horseshoe crab, salvage diver of 1910, cacao pod). Every route got the **same picture** of a subject. The five have the pictures that studies 15 and 17 had drawn with FLUX.2-klein, the three new ones were drawn with `seedream_v5` (5 cents each), because klein doesn't know what a horseshoe crab looks like.

Every mesh was then set up as the picture has it by the same program (`stood.py`: it turns the mesh until its outline and colours match the picture; 4 of 40 came out wrong and were mended by hand, and TRELLIS.2's statue and Pixal3D's diver stayed tilted a little, which the judges held against them), thinned to 200,000 triangles (`thin.py`), and drawn in one room, with one window, lens and size, by Palladion and by Cycles, both under the engine's look `film` (version 2): close, whole, and from six sides, 1600x900. That's **as delivered**.

**Finished** means study 17's steps, the same for every maker and with the same number of tries: the colours drawn anew from the views that a shot sees, the light taken out of them, a gloss for what it is, a coat of 300,000 hairs where it has one, light inside a strawberry and a statue (left out again, because it harmed). Tripo's things without a coat were not taken through these steps.

These steps are `tools/things` of `scratch/things-by-words` at `b364474721` with the changes in [`things.patch`](../../../tools/meshes/things.patch): ears that a coat had melted away, eyes that it had lost, metal, relief under the light inside.

The tools are in [`tools/meshes/`](../../../tools/meshes/), each says in its first lines what it does. Every paid call with its price, seconds and files is in [`paid.jsonl`](../../../tools/meshes/paid.jsonl).

## What a pipeline has to mend, mesh by mesh

All meshes of the three services came closed: no holes, no edges shared by three faces, and but for Hi3D's crumbs in one piece. So are the open makers', with a few crossed edges; what mars those are small studs and pits in the form itself, which no closing mends.

Everything measured of a mesh is in [`reports.jsonl`](2026-12-27-3d-generators-compared/reports.jsonl). "Light in its colours": how much brighter the colours are on one side than on the other, 0 none; a thing's own pale side counts too. "Strays": how far the surface moved at most in thinning to 200,000 triangles, in thousandths of the thing's size. "Turned by us": from the maker's own front, which is +x at Tripo. Seconds of the open ones are those on a card shared with other jobs.

| subject | maker | million triangles | pieces | light in its colours | strays | turned by us | seconds | what else mars it |
|---|---|---:|---:|---:|---:|---:|---:|---|
| astronaut | Hi3D | 2.0 | 2 | 0.08 | 0.6 | +0° | 368 |  |
| astronaut | Meshy | 1.8 | 1 | 0.05 | 0.5 | +0° | 70 |  |
| astronaut | Tripo | 1.8 | 1 | 0.07 | 0.5 | -1° | 101 |  |
| astronaut | Pixal3D | 0.2 | 1 | 0.07 |  | +0° | 232 | dark red face |
| astronaut | TRELLIS.2 | 0.2 | 1 | 0.05 |  | +1° | 297 | no eyes |
| diver | Hi3D | 2.0 | 233 | 0.20 | 1.1 | +2° | 564 | 232 crumbs |
| diver | Meshy | 2.3 | 1 | 0.10 | 0.6 | +0° | 101 | face very bright behind the window |
| diver | Tripo | 2.0 | 1 | 0.10 | 0.5 | +8° | 145 |  |
| diver | Pixal3D | 0.2 | 1 | 0.14 |  | +0° | 563 | tilted, partly by our setting up; open below |
| diver | TRELLIS.2 | 0.2 | 1 | 0.17 |  | -0° | 585 | moustache like wood |
| rabbit | Hi3D | 2.0 | 3 | 0.36 | 0.7 | +16° | 460 |  |
| rabbit | Meshy | 1.9 | 21 | 0.46 | 0.4 | +40° | 79 | 20 whiskers apart |
| rabbit | Tripo | 2.0 | 1 | 0.28 | 1.1 | -8° | 156 | whiskers thick as sticks |
| rabbit | Pixal3D | 0.2 | 1 | 0.17 |  | +2° |  | muzzle and chest broken |
| rabbit | TRELLIS.2 | none: its colours never got done in 5 tries of 10 to 16 minutes | | | | | | |
| bear | Hi3D | 2.0 | 3 | 0.57 | 1.2 | -14° | 411 |  |
| bear | Meshy | 5.7 | 1 | 0.06 | 2.7 | -18° | 130 | 5.7 million triangles |
| bear | Tripo | 2.0 | 1 | 0.29 | 2.1 | -12° | 187 |  |
| bear | Pixal3D | 0.2 | 2 | 0.01 |  | +0° | 630 | called .85 metal, so it gleams dark; small holes through the legs' fur |
| bear | TRELLIS.2 | 0.3 | 2 | 0.19 | 3.6 | -15° |  | called half metal |
| statue | Hi3D | 2.0 | 1 | 0.05 | 0.3 | -0° | 427 |  |
| statue | Meshy | 2.0 | 1 | 0.09 | 0.4 | +0° | 78 |  |
| statue | Tripo | 2.0 | 1 | 0.04 | 0.3 | -8° | 109 |  |
| statue | Pixal3D | 0.2 | 1 | 0.04 |  | -0° | 404 | cheeks lumpy |
| statue | TRELLIS.2 | 0.2 | 1 | 0.03 |  | -4° | 377 | head tilted, partly by our setting up |
| crab | Hi3D | 2.0 | 5 | 0.22 | 0.1 | +86° | 434 |  |
| crab | Meshy | 0.9 | 1 | 0.12 | 0.2 | +86° | 66 |  |
| crab | Tripo | 1.0 | 1 | 0.06 | 0.1 | -6° | 77 |  |
| crab | Pixal3D | 0.2 | 4 | 0.04 |  | +2° | 249 |  |
| crab | TRELLIS.2 | 0.2 | 1 | 0.12 |  | +80° | 404 | stands high on its legs |
| strawberry | Hi3D | 2.0 | 1 | 0.15 | 0.4 | +17° | 467 |  |
| strawberry | Meshy | 2.0 | 1 | 0.04 | 0.4 | +163° | 86 |  |
| strawberry | Tripo | 2.0 | 1 | 0.07 | 0.5 | +8° | 110 | lacquered skin |
| strawberry | Pixal3D | 0.3 | 1 | 0.13 | 0.3 | +1° |  |  |
| strawberry | TRELLIS.2 | 0.3 | 1 | 0.10 | 0.3 | +14° |  |  |
| cacao | Hi3D | 2.0 | 2 | 0.09 | 0.3 | +52° | 406 | opened on both sides |
| cacao | Meshy | 1.1 | 1 | 0.22 | 0.2 | -32° | 69 |  |
| cacao | Tripo | 1.5 | 1 | 0.25 | 0.3 | +2° | 81 |  |
| cacao | Pixal3D | 0.2 | 1 | 0.42 |  | +0° | 407 | beans with flat faces |
| cacao | TRELLIS.2 | 0.2 | 1 | 0.28 |  | +64° | 238 |  |

- **Scale and ground.** Meshy stands on the ground and is as large as it guesses the thing to be, in metres. Tripo is centred on its middle, about as large as guessed, and **faces +x** instead of +z. Hi3D is one unit large, in no real size. The open ones are one unit large and centred. None stands exactly as the picture has it: Meshy's rabbit was turned by 40°, its strawberry by 163°. So a step of our own must turn, set down and scale; ours needs a minute of one processor and was wrong 4 times in 40, seen at once on a sheet.
- **Triangles.** 0.9 to 5.7 million as they come. Thinned to 200,000 no difference is seen but in a bear's tufts. The open ones were asked for at 200,000 to 300,000 at once.
- **Hi3D gives no picture of the fine relief** (normals): what is lost in thinning is lost, unless it's baked by us from the full mesh.
- **Whiskers and hairs are solid things** at Tripo (as thick as sticks) and Meshy (fine ones). They must be gone from the picture before the mesh is asked for.

## The same request twice

| maker | what was repeated | result |
|---|---|---|
| Meshy | strawberry, no seed exists | another berry, turned by 90° |
| Tripo | strawberry, `model_seed` 1 and `texture_seed` 1 both times | **not the same**, against the documents: the surfaces lie .23 % of the size apart in the mean, 2.7 % at most |
| Hi3D | not tried; it has no seed | |
| TRELLIS.2 on our card | rabbit, same seed | not the same bytes, but the same form: 95 % of it within .26 % of the size, which is the measure's own grain |
| Pixal3D on our card | bear, same seed | likewise, but single places up to 3 % apart |

So **a lock has to keep the file, never only the request**. A seed is a help for trying, no promise.

## Bones and movements

Sheets: [bones](2026-12-27-3d-generators-compared/bones.jpg), [the rabbit's movements](2026-12-27-3d-generators-compared/rabbit-moves.jpg), [our own acts on Meshy's bear](2026-12-27-3d-generators-compared/bear-acts.jpg), [wings](2026-12-27-3d-generators-compared/bird-wings.jpg).

What decides is not a service's clip but whether C6's recipe `figure` knows which bone is which, because then our own walking, looking, sitting and eating play with the feet held.

| animal | bones from | price | bones | taken by `figure`? |
|---|---|---:|---:|---|
| bear, standing | Meshy | $0.10 | 26 | yes, 24 named |
| | Tripo | $0.25 | 20 | no: one foot missing. Its own free check called the bear two-legged |
| | SkinTokens, study 15's old script | 0 | 86 | no: 96 % of the points without a bone |
| | **SkinTokens, held to a skeleton's grammar (C6's `card/rig.py`)** | 0 | 45 | **yes, 42 named, with ears, jaw, tail and toes**; C6 had 5 of 6 taken |
| rabbit, sitting | Meshy | $0.10 | 29 | no: three feet found. Its own clips still play on it |
| heron, wings folded | Tripo; SkinTokens twice | $0.25; 0 | 11; 30, 39 | yes, but **no wing has a bone** |
| heron, wings half open | Tripo | $0.25 | 46 | yes; each wing has shoulder, elbow, wrist and groups of feathers |
| | SkinTokens, three times | 0 | 23, 54, 62 | yes; each wing has 4 to 9 bones |

- **Wings are a question of the picture, not of the maker.** Drawn with both wings half open and away from the body, every maker gave them bones; with folded wings none did.
- **Meshy has 130 ready movements for four-legged animals** (12 credits for four). They run on the spot, the feet slide and the paws sink into the ground; `bent.py` mends that. Worth having for what our own words can't do yet: a hop, a gallop.
- The bad bones of the old script are kept as a test piece: `studies/meshes-compared/got/skintokens/input/bear-zb.glb` (what went in) and `…/skintokens/bear-zb-s1.glb` (what came out, seed 1).

## A person's mesh as the base for our face and hands

[Study 15's face on all four bases](2026-12-27-3d-generators-compared/astronaut-faces.jpg). Study 15's program ran on the astronaut of all three services with no change but one mended line (an empty list): the face goes on, its landmarks agree within .9 to 1.3 % of the face's width from three sides, both eyes fit, lids shut, mouth speaks. **By my eye all three look better than on our own Pixal3D base**: a real likeness, cleaner hair, no lumps at the jaw. Tripo's is the best of them (its close mesh is the calmest), then Hi3D's, then Meshy's. What tears (sleeves at the shoulder when an arm lifts, coarse gloves) tears on all of them alike and belongs to study 15's own steps.

## Things in parts

[The diver taken apart](2026-12-27-3d-generators-compared/parts.jpg). Tripo: 32 sensible parts in 91 s for $0.40 (helmet, windows, valves, collar). Hi3D: 22 in 434 s for $0.40. Meshy: 4 in 218 s for 10 credits, and only of its own meshes. If a film needs a thing whose parts move or come apart, Tripo's call is worth its 40 cents; else none.

## What was spent

| | Hi3D | Meshy (490 credits of its month; study 17's gecko among them) | Tripo |
|---|---:|---:|---:|
| meshes | 10: $8.40 | 14: $8.50 | 13: $6.50 |
| colours for a mesh of ours | 2: $0.60 | 2: $0.40 | 2: $0.40 |
| bones and movements | | 5: $0.70 | 6: $0.85 |
| parts | 1: $0.40 | 1: $0.20 | 1: $0.40 |
| pictures | | | 5: $0.25 |

Not in this sum: on 28 December study 17 (`scratch/things-by-words`) ordered five animals for the library from Meshy with the same tool (`library-…` in `paid.jsonl`, 150 credits); their files are that study's and not among the originals below.

The originals, 281 files and 5.6 GB, are on R2 under `studies/meshes-compared/got/<service>/<name>/`, the pictures that were sent under `…/in/`, the finished animals that won (`rabbit-hi3d`, `bear-tripo`) and the rabbit that hops (`rabbit-moves`) as folders for `made.py` under `…/made/`, the two scans (Poly Haven `marble_bust_01`; the crab of the Smithsonian) under `…/library/`; their hashes are in [`originals.sha256`](2026-12-27-3d-generators-compared/originals.sha256).

## What the services' calls take, give and promise

Read from the services' own documents on 2026-12-27; **tried** marks what the calls of this study showed.

### What holds for every call of a service

| | Hi3D | Meshy (API v2) | Tripo (API v3) | open: Pixal3D, TRELLIS.2 on our card |
|---|---|---|---|---|
| address, key | `https://api.hitem3d.ai/open-api/v1`; an access key and a secret key buy a short token ([quickstart][h-quick]) | `https://api.meshy.ai/openapi/v2`; one bearer key. v1 ends on 2027-03-15 ([index][m-index]) | `https://openapi.tripo3d.ai/v3`; one bearer key ([intro][t-intro]) | a local program |
| newest models | `hi3dv3.0` (`2048flash`, `2048quality`, `2048master`) ([models][h-models]) | form `meshy-7.5` (= `latest`), few faces `meshy-t3-preview`; colour `meshy-7`, `meshy-n1` ([models][m-models]) | form `v3.5-20261108` (H3.5); clean few faces `P2-20260801`; colour `v3.5-20260815`, new `S-v1.0-20261209`; bones `v3.0-20260909` (people), `v2.5-20260210` (animals) ([image][t-image], [rig][t-rig]) | Pixal3D (last change 2026-09-01, several views since then), TRELLIS.2-4B (2025-12) |
| a seed | **none** ([every parameter][h-create]) | **none** (no page of v2 has one) | `model_seed`: "the same seed with the same input will produce an identical 3D mesh"; `texture_seed` likewise ([image][t-image]). Not for bones or parts. **Tried: not true,** the same seeds gave a mesh that differs by .23 % of its size in the mean, 2.7 % at most | yes; **tried:** the same form within .3 %, never the same bytes |
| an id of ours | none | a header `X-Meshy-Metadata`, but only for Studio and Enterprise; **ignored on Pro** ([metadata][m-meta]) | `external_task_id` (64 letters, digits, `_ . : -`) and up to 16 `metadata` pairs, on every call that makes a task ([changelog][t-change]) | file name |
| does the same request twice pay twice? | yes; nothing guards it | yes; nothing guards it | yes; the id is only a label, no document says that it is unique | |
| **finding a job after a lost reply** | not by the API: it knows only `task_id`, no list. The webhook carries the `task_id`, the console exports records by key and date ([process][h-process], [FAQ][h-faq]) | `GET /tasks?type=…&page_size=100`, newest first, each with `created_at` and **`input` as it was sent**. A picture sent as a public address comes back as that address: put our key into the path and the job is found for certain ([tasks][m-tasks]) | `GET /account/usage/history` gives `external_task_id` with `task_id`, but only of jobs that succeeded, and is meant for windows that ended 30 minutes ago ([history][t-history]) | |
| told when done | one webhook an account, up to three tries, after 10 and 30 s | webhooks (v2 form), may come twice or out of order | webhooks, signed (HMAC-SHA256), repeated ([webhooks][t-hook]) | |
| **how long results stay** | links 1 hour, renewed by asking for the `task_id` again; how long the file itself stays is **not said** ([process][h-process]) | **3 days**, then file and task are gone; the link isn't renewed ([retention][m-keep]) | **at least 7 days** (`files_expire_at`), then the file is gone and the task's record stays ([life][t-life]); signed links shorter, renewed by asking | |
| charged | when submitted; given back when it fails. Refused requests cost nothing ([FAQ][h-faq]) | when created; given back when it fails (`consumed_credits` 0); a job waiting can be deleted for its credits, a running one not ([tasks][m-tasks]) | frozen when created, taken on success, released on failure or cancelling ([billing][t-bill]) | seconds of our card |
| a credit | $0.020 ([prices][h-price]) | $0.020 in the monthly plan: 1,100 credits for some $22, gone with the month. Calls work only with a plan ([prices][m-price]) | $0.01 ([billing][t-bill]) | |
| at once | 50 jobs; gives up after 60 minutes ([FAQ][h-faq]) | Pro 10 jobs, 20 requests a second ([limits][m-rate]) | 10 jobs of form, 10 of bones, 10 of mesh work, 5 of colour, 1 of pictures ([limits][t-rate]) | 1, some 16 GB |

### Calls

| call | service | goes in | comes out | knobs that matter to us | price | document |
|---|---|---|---|---|---:|---|
| **picture → mesh** | Hi3D `POST /submit-task`, `request_type` 3 (1: form only) | one PNG, JPEG, WebP up to 20 MB, as a file | **one** file: GLB, OBJ, FBX, STL, USDZ or 3MF; a preview. **Tried:** colour and metal/roughness at 8K, **no normals**; 2 million triangles | `face` 100,000 to 5,000,000; `pbr`; `shading` 0 to 1 (light taken out, .5 unless said); `rmbg` | .30, .90 or 2.90; form alone .10, .60, 2.60 | [create][h-create], [prices][h-price] |
| | Meshy `POST /image-to-3d` | an address or data URI, up to 20 MB | GLB and others at once; maps also as files | `geometry_resolution` standard, 2k, 4k; `texture_resolution` 2k, 4k, 8k; `enable_pbr` (off unless said); `add_low_poly`; `target_polycount` 100 to 300,000; `auto_size`; **`remove_lighting` is ignored** by today's colour models; `image_enhancement` changes the picture unless switched off | 30 credits, 35 at 8k, 20 without colour; 2k and 4k form 5 more | [image][m-image], [prices][m-price] |
| | Tripo `POST /generation/image-to-model` | an address or an uploaded file's token, up to 20 MB | GLB (quads as FBX, older models only) | `model_seed`, `texture_seed`; `face_limit` to 2,000,000 (5,000,000 detailed); `delight` (**off unless said**); `auto_size` in metres; `texture_quality` to 8K; `texture_version` | .40; HD .50; 8K .60; detailed form .15 more; without colour .30 | [image][t-image], [prices][t-price] |
| | Pixal3D, TRELLIS.2 | a picture; Pixal3D also the camera's angle | GLB: colour, metal and roughness, normals; the dense form beside it | seed, 1024 or 1536 cells, triangles, picture size | about 100 s of a card; **tried:** 230 to 630 s beside other jobs, 9 to 18 GB | [Pixal3D][p-read], [TRELLIS.2][r-read] |
| **several views → mesh** | Hi3D, the same call, `multi_images` | 2 to 4: front, back, left, right, front needed | as above | not with `2048flash` | as above | [create][h-create] |
| | Meshy `POST /multi-image-to-3d` | 1 to 4, front first; 7.5 also takes top and bottom | as above | | as above | [several][m-multi] |
| | Tripo `POST /generation/multiview-to-model` | 2 to 4, front needed | as above | | as above | [several][t-multi] |
| | Pixal3D `inference_mv.py` | views with their cameras; its own weights | GLB | | card | [Pixal3D][p-read] |
| **colour for a given mesh** | Hi3D, the same call, `request_type` 2 | **GLB** as a file or address (the only stated limit is 20 MB a file) and 1 picture or 2 to 4 | the coloured mesh | `pbr`, `shading` | .20, with `pbr` .30 | [create][h-create] |
| | Meshy `POST /retexture` | GLB, glTF, OBJ, FBX, STL: 400 MB by address, 100 MB inside the request; 1 to 4 pictures, or words | the coloured mesh as **one centred mesh**, its bones and place lost, its size kept | `uv_mode` auto, preserve, regenerate; 8k | 10 credits, 15 at 8k | [retexture][m-paint] |
| | Tripo `POST /models/texture` | a task or a file up to 150 MB; a picture, 2 to 4 views, or words | the coloured mesh, with `normalize_scale` and `normalize_translation` to put it back | `delight`; `texture_seed`; `bake` | .10, HD .20, 8K .30 | [texture][t-paint] |
| | TRELLIS.2 `Trellis2TexturingPipeline` | a mesh and one picture | GLB with new pictures | seed | card | [TRELLIS.2][r-read] |
| **bones** | Meshy `POST /rigging`, `/rigging/check` first | GLB facing +z, at most 380,000 triangles | GLB and FBX with the skin, a walk and a run | `animation_type` biped or **quadruped**; nine skeletons for people; `include_fingers` | 5 credits, check 1 | [rigging][m-rig] |
| | Tripo `POST /animations/rig`, `/animations/rig-check` first | a task or a file up to 150 MB, **at most 100,000 faces** | GLB or FBX | `rig_type` biped, quadruped, hexapod, octopod, **avian**, serpentine, aquatic, others | .25, check free | [rig][t-rig] |
| | Hi3D | none; "articulated figure" is for print, marked as coming | | | | [figure][h-fig] |
| | SkinTokens on our card | GLB | a skeleton without names, and weights | seed | about 60 s of a card | |
| **parts** | Hi3D `POST /split/create-task` | GLB, STL, OBJ up to 200 MB, anybody's | one file with the parts | `character` (2 to 6 parts, joints) or `general` (low, medium, high) | .40 | [split][h-split] |
| | Meshy `POST /print/split` | **only a task of Meshy's own** | GLB with up to 10 parts, colour kept with `keep_texture` | parts named in words | 10 credits | [split][m-split] |
| | Tripo `POST /mesh/segment`, then `/mesh/complete` for the cut faces | a task or a file up to 150 MB | named parts (`tripo_part_0` …) | words, a coloured picture, how fine; or at birth with `generate_parts`, then without colour | .40, completing .30 to .50 | [segment][t-seg], [complete][t-comp] |
| **light taken out** | Hi3D: `shading`; Tripo: `delight`; both inside the calls above. Meshy: nothing that works in v2. None sells it alone | | | | | |

### What follows for a request's record

1. **The entry must be written before the call, with a key of our own,** because none of the three refuses a double. How it is found again differs: Tripo by `external_task_id`, Meshy by the picture's address (send an address that carries our key, not the bytes), Hi3D only by its webhook or one job at a time with the balance before and after. So Hi3D's adapter should send, wait for the `task_id` and write it down before it sends the next.
2. **Fetch at once and keep.** An hour (Hi3D's link), 3 days (Meshy), 7 days (Tripo). A Meshy link that has run out isn't renewed.
3. **A seed is a field that only Tripo and our own card have, and it repeats nothing exactly there either.** "Once more" is always another thing, so the lock keeps the file.
4. **"Latest" is a name that moves** (Meshy says so itself): the exact model's name belongs in the request, and the answer's into the receipt.
5. **Colour for a given mesh** is a call of its own at all three, takes GLB everywhere, and may move, scale or join the mesh: what comes back has to be laid onto what was sent, not trusted.
6. **What a step after the first takes** is either the service's own task (while it lives) or a file. Files are what a lock can repeat; task ids die.
7. **Limits that will bite:** Tripo's bones 100,000 faces; Meshy's bones 380,000 triangles and facing +z; Hi3D's 20 MB a file.

[h-quick]: https://docs.hi3d.ai/en/api/getting-started/quickstart
[h-models]: https://docs.hi3d.ai/en/api/getting-started/introduction
[h-create]: https://docs.hi3d.ai/en/api/api-reference/list/create-task
[h-process]: https://docs.hi3d.ai/en/api/api-reference/process
[h-faq]: https://docs.hi3d.ai/en/api/getting-started/faq
[h-price]: https://docs.hi3d.ai/en/api/getting-started/pricing
[h-fig]: https://docs.hi3d.ai/en/api/api-reference/list/articulated-figure
[h-split]: https://docs.hi3d.ai/en/api/api-reference/list/split-create-task
[m-index]: https://docs.meshy.ai/llms.txt
[m-models]: https://docs.meshy.ai/api/v2/models
[m-meta]: https://docs.meshy.ai/api/v2/metadata
[m-tasks]: https://docs.meshy.ai/api/v2/tasks
[m-keep]: https://docs.meshy.ai/api/v2/asset-retention
[m-price]: https://docs.meshy.ai/api/pricing
[m-rate]: https://docs.meshy.ai/api/v2/rate-limits
[m-image]: https://docs.meshy.ai/api/v2/image-to-3d
[m-multi]: https://docs.meshy.ai/api/v2/multi-image-to-3d
[m-paint]: https://docs.meshy.ai/api/v2/retexture
[m-rig]: https://docs.meshy.ai/api/v2/rigging
[m-split]: https://docs.meshy.ai/api/v2/auto-split
[t-intro]: https://developers.tripo3d.ai/en/docs/introduction
[t-image]: https://developers.tripo3d.ai/en/docs/generation-image-to-model/standard
[t-multi]: https://developers.tripo3d.ai/en/docs/generation-multiview-to-model/standard
[t-paint]: https://developers.tripo3d.ai/en/docs/models-texture
[t-rig]: https://developers.tripo3d.ai/en/docs/animations-rig
[t-seg]: https://developers.tripo3d.ai/en/docs/mesh-segment
[t-comp]: https://developers.tripo3d.ai/en/docs/mesh-complete
[t-change]: https://developers.tripo3d.ai/en/docs/changelog
[t-history]: https://developers.tripo3d.ai/en/docs/account-usage-history
[t-life]: https://developers.tripo3d.ai/en/docs/task-lifecycle
[t-bill]: https://developers.tripo3d.ai/en/docs/billing
[t-rate]: https://developers.tripo3d.ai/en/docs/rate-limits
[t-hook]: https://developers.tripo3d.ai/en/docs/webhooks
[t-price]: https://developers.tripo3d.ai/en/pricing
[p-read]: https://github.com/TencentARC/Pixal3D
[r-read]: https://github.com/microsoft/TRELLIS.2
