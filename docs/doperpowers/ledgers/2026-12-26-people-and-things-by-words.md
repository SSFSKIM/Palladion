# People and things by words

How does an author, an agent that writes code and sees pictures and has no modeller, get the person, animal or thing the story needs, from words, in minutes, good enough for a close-up, ready to act (`P.Figure` and its card)? A study of 2026-12-26 to 28, on `scratch/people-by-words` (`tools/people/`). New work was paused by the owner on the 28th: what is done, what is open and the first step of each open thing stand under *Where it stands*.

## The answer

1. **People: one command, from sentences to a figure that acts.** The author writes who it is, what they wear, in which style, and their age, height and build. The tool draws pictures, the author picks one, and some ten to fifteen minutes later a folder stands that `P.Figure` opens: a face with every shape a line of speech needs, eyes that look and shut, hands with fingers that grip, clothes that are pieces of their own. (The command itself still makes the first version of a person; three steps of the second, below, are started by hand.)
2. **How it is made:** an open picture model draws the person whole, with the arms far out, and once more near; an open model makes a mesh of each. **The generator gives the look, a parametric body gives the acting; neither can do the other's part.** MakeHuman's face with its forty-odd shapes is laid on the generated one, and with it the whole of its body: one closed skin from crown to toe. Of the generated meshes only what is grown or worn stays: hair, a beard, clothes, a watch.
3. **Clothes are cut apart and sewn.** A generated figure is one surface; a coat's outside is at once the outside of the thighs. A net for clothes, looking from all sides, says where one garment ends and the next begins; each becomes a shell with an outer wall, an inner wall and a hem, and what it hides of the one beneath, a trouser leg up to the waist, is made from the body.
4. **What lies under a thing stays under it, in every pose.** Every rag at a neck, tear at an armpit and ring at a wrist that three film judges found in the first version came from two surfaces that met at an edge. There are no such edges any more: they lie over each other.
5. **People by numbers alone** (MakeHuman's body reshaped, no generator) take seconds and are right for a plain realistic extra. As soon as they are stylised they all look like the same mannequin.
6. **Things that are grown, worn or sculpted: generate** (a bear, a heron, a statue, an old boat's hull). **Things that are turned, sawn or bolted: write a script** (a telescope, a rowing boat): sharp edges, exact joints, a tenth of the size.
7. **Animals:** the mesh is good at once and the bones are not. An open rigger gives a skeleton in half a minute, and naming its bones by their place made a bear and a heron walk. Fur is a matter for the engine.
8. **It costs** no licence fee and no service: every model that is still in use allows commercial use (one licence, Meta's for DINOv3, is to be read by a person first).
9. **What a figure weighs:** 230,000 to 340,000 triangles thinned to 65,000 to 83,000 (a third of them the face's lids and lips), with new pictures of 2048 and the lost relief in a normal picture; its folder is some 25 MB.

## Where it stands

**One person stands whole: the nurse.** Folder `nurse-w3` (`.rig.json`, `.skin.npz`, `.look.npz`, `.under.npz`, `.card.toml`; 27 MB, 82,700 triangles, 60 bones, 1.64 m), drawn from *"a young Black woman of about twenty-eight with a warm open face, large dark brown eyes, full lips, and black curly hair gathered in a round bun"* in *"teal medical scrubs with short sleeves, bare forearms, a wristwatch, white trainers"*. The audition of `pc/library-acts` finds nothing that must be mended. In eleven hard poses (arms up and aside, head turned, up and down, a bow, a bend, reaching, sitting, arms crossed), each seen from twelve sides, nothing comes through anything; the inner side of the skin shows on 4,000 pixels of 132 pictures, at the lids and behind the ears; 37 triangles in the armpit of a raised arm are drawn out to three times their length. The pictures beside this page: [before and after, by the engine](people-by-words/nurse-before-after.jpg), [the same person in seven poses and nine faces](people-by-words/nurse-acts.jpg).

What she can't do or lacks: her hair is a solid lump, her watch has no hands and leans as the generator made it, her trainers have the print of the generator's rings, cloth doesn't swing by itself. Seen as large as the picture, by the engine: the back of an open mouth is nearly black, a few dark blue flecks that the generator painted lie along the neckline, a fine light line runs beside it on the skin, and a slit of a centimetre stands in the armpit fold of an arm held straight up.

Her last faults were general ones, mended in the tools and not for her alone. The first of them **is in every figure handed over before**: at a wide-open mouth the tongue falls out under the chin (it goes 1.4 to 1.7 times as far as the lower teeth) and the jaw goes back into the neck, so that skin of the neck shows in a yawn. The others: the hollow of an ear was cut away with the skin; a black watch strap was taken for dark skin; a patch of the shirt's back was called trousers, the two being of one colour; scraps of the near picture's collar stayed at the neckline; the inside of the mouth had the colour of cheeks; the sharp face ended in a straight line across the forehead (its view is wider now and fades out); strips of cheek colour stood between lips and teeth; a face had 1.6 points of colour to a millimetre up and down and has 10; a wrist had lumps where our hand's skin was drawn onto the generated one; an arm's shade just out of a sleeve was taken for cloth; and thinning wore borders into teeth and pushed a ridge up beside a collar, so the ends of what is grown and the skin beneath every border keep their points.

**The others are built up to a point and not handed over.** Each has its generated meshes and pictures; what is missing is a build with the code as it is now and a look from near. What was seen last of each, all in my own small rasteriser:

| figure | state | left to mend |
|---|---|---|
| mother (`two-mother`) | whole; her dress goes along when she kneels | the ends of her braids, cut off at the shoulder; the build after that mend not looked at |
| patient (`one-patient`), C5's | whole; blouse and sleeve hold in the pose of the film (arm far forward, back bent), no ring at the forearm | a slit in the left cuff; painted shades of skin on the blouse (mended in `skin.py`, not seen on her) |
| gentleman, professor (`one-...`), C5's | whole; collars and coats hold | ragged ends of hair over the professor's collar; the gentleman's shirt cuff |
| boy, two-boy | whole | brown shades painted on the yellow shirt; slits in the two-boy's tunic, both mended in code and not seen |
| fisherman | coat, trousers and boots are pieces of their own and bend well; head and beard right after the mend | his ear is painted yellow and blue by the generator; the last build not looked at |
| three-girl, three-gent, C5's | first build of the second version | the girl's navy trousers were purple (cause removed), her hood is painted dark behind; not built again |
| girl, astronaut, stout, lanky, young, two-roman, queen | second version of the 27th, without clothes cut apart | to be built |

**To go on.** Three scripts make a figure ready to hand over: `tools/people/again.sh` (the figure, and it from near), `engine.sh` (the same faces, person and raised arm drawn by the engine: look at these before anybody gets it, for `close.py`'s sheets show no relief), `named.py` (its folder under the library's name). Everything a machine needs is one work folder (`again.sh` says what is in it); it lies ready on a build host, and the pictures and meshes, which took the card, a second time at the desk: `~/.local/share/palladion-people/START.md` on the machine that this study was led from says where. New pictures and meshes take a card with the open models: `tools/people/generate/setup.sh` loads them (they lie ready on `l40s` too, which was closed for its cluster's maintenance when this was written).

**Open, each with its first step:**

1. **The rest of the seventeen for the library.** `tools/people/again.sh <work folder> one-patient two-boy three-girl three-gent` makes each again in some 14 minutes from the pictures and meshes that are there, with the pictures from near and the hard poses to look at; the sentences are in `tools/people/people.toml`; then the audition of `pc/library-acts`. C5-cinematic-3d waits for `one-patient`, `two-boy`, `three-girl`, `three-gent` to draw its three films again without touching their scripts; PC-characters-3d for a fisherman whose collar is right (camera (1.5, 2.4, .9)).
2. **The second version in the one command.** `figure.py` still makes the first: the wide stance (`generate/stance.py`), the face drawn anew (`generate/face_anew.py`) and `skin.py` are started by hand. First step: two more lines in `figure.make`.
3. **Hair as strands** (agreed with the strands' maker what a head hands over: `strands.py` writes it; one straight and one curly head lie ready). A solid lump of hair is the last thing that says "toy" in a realistic close-up.
4. **Eyes and mouth in a close-up:** the throat lighter or lit (in the engine it gets none of the light that falls into the mouth); wide open as the picture has them (the nurse's lids stand lower than drawn), and a look at the lash line in profile.
5. **"Worried" that doesn't read as "angry"**, and brows without a fold between them: `play.py` lifts the inner ends by 15 mm now; not looked at in the engine.
6. **Many people:** the goal was forty different ones in 1080p under 20 ms; not measured since the thinning.

### What judges said of the first version

- One judge saw figures and things beside the sentence each was made from, without a word on where they came from, and gave 0 to 10 for close, whole and small in a picture: Rain of the Blender Studio, put among them, 8/8/8; a generated statue 7.5/8/7; a young man 6.5/6/7; the nurse 6.5/7/7; the mother 6.5/6/6; the patient 6/6/6; the boy 5.5/6.5/8; the professor 4.5/5.5/6; the queen 3/4.5/5.
- C5-cinematic-3d's three films with eight of these people stood beside free films of the same kind before three judges, sides by lot: **in all nine comparisons they would clearly rather have made the other film.** The faults of ours that they named first: a loose square of collar at the doctor's neck, a sleeve torn open at the armpit, a seam round a forearm, a face that doesn't carry the turn of the story. The first three are what the second version was made for; the fourth is acting and light as much as the figure.

## By subject and route

Three ways were tried: **numbers** (MakeHuman's body reshaped and dressed from its artists' packs, one call of `cast.py`), **words** (the way above), and **script** (the engine's own solids). "Lines" are what an author writes. Minutes are of machines; none of it waits for a hand.

| subject | way | lines | minutes | folder | what one sees |
|---|---|---:|---:|---:|---|
| old fisherman | numbers | 5 | .1 | 31 MB | good at once: a believable old man, an extra beside others |
| | words | 6 | 12 | 30 MB | a person of his own, closer to a portrait |
| girl of seven | numbers | 6 | .1 | 26 MB | a doll; everything the numbers do to a child is still the same face |
| | words | 6 | 12 | 29 MB | a film's child, freckles, braids that swing |
| astronaut without a helmet | numbers | 3 | .1 | 14 MB | suit fits badly at the neck |
| | words | 6 | 12 | 27 MB | convincing; tubes and patches as in the picture |
| stout man, lanky man, young man | numbers | 4 to 5 | .1 | 16 to 23 MB | recognisably the same family |
| | words | 6 | 12 | 25 to 27 MB | three characters |
| nurse, boy, queen | words | 6 | 12 | 19 to 28 MB | never seen by the maker of the tool; two right at the first try, the queen's hair and gown after two mends |
| eight people of three real films, by three authors who had only the command | words | 6 | 12 | 22 to 28 MB | all eight usable; see below |
| statue's head | words, no bones | 2 | 5 | 7 MB | right |
| bear | words, rigged | 28 of a card | 15 | 30 MB | walks two steps with weight; fur like clay |
| heron | words, rigged | 25 | 12 | 8 MB | walks and looks; wings have no bones |
| rowing boat | words, by parts | 37 | 20 | 44 MB | good wood, lumpy oars, no rowlocks |
| | script | 149 | 30 of an agent | 24 MB as a package | right everywhere, plainer wood |
| brass telescope | words, by parts | 34 | 15 | 10 MB | soft edges on every ring |
| | script | 59 | 20 of an agent | 2 MB as a package | right, and turns about true axes |

The trial by outside authors (three films with eight people: a mother, a boy and a centurion before Carthage; a patient, a professor and a gentleman of Paris in the 1880s; a girl and a stout giver of gifts) was the test of the way itself: sentences in, no questions, no hand of mine. They wrote for a film and not for the tool, so they asked for long skirts, a frock coat, a cloak, sitting, and hands that touch. Their remarks: the style's one sentence held seven of the eight together, only the centurion fell out of it, more lifelike than the others; "a face at rest is worth asking for by itself"; ages come out younger than asked (the mother of 32 looks 25). 

## How a person is made

`python3 tools/people/figure.py draw people.toml` and `... make people.toml nurse=4`. One table of the file is one person:

```toml
[nurse]
face = "a young woman with dark brown skin, a round friendly face, large brown eyes, her black hair in small twists gathered at the back"
wear = "teal medical scrubs with short sleeves, bare forearms, a wristwatch, white trainers"
style = "film"      # film, party (a caricature), real, or a sentence of the author's own
age = 28
man = false
height = 1.68
```

| step | where | what happens | time |
|---|---|---|---|
| draw (`generate/pictures.py`) | card | FLUX.2-klein draws the whole person, four seeds; the author looks and picks | 25 s a picture with the loading, 5 s without |
| wide (`generate/stance.py`) | card | the same person once more with the arms far out and the legs apart: what touches in a picture is one piece in its mesh | the same |
| near | card | the same person's head and shoulders, from a cut round the face of the picture that was picked | the same |
| shape | card | Pixal3D makes a mesh of each picture, 100,000 and 200,000 triangles | 3.3 min for the two |
| face (`wrap.py`, `headed.py`, `lids.py`, `play.py`, `finish.py`) | processor | MakeHuman's face goes on the generated head: 478 points of a detector seen from three sides, then the surface; eyes as balls behind lids that turn about their corners; teeth, tongue, single lashes; its forty shapes scaled to this mouth and these lids | 1.5 min |
| mouth (`mouth.py`) | processor | the lips are shut anew on the shape of this mouth and held against each other in every shape that keeps them shut: no teeth show at rest, in a smile, in a pucker | 0.1 min |
| body (`actor.py`, `bound.py`, `hands.py`) | processor | joints from a body detector and the generated thickness; bones by the way *through* the body; our hands for theirs; braids get bones of their own | 3 min |
| skin (`one.py`, `beneath.py`) | processor | our whole body is laid onto the generated skin, as a plate that bends, from the large shape to the small; under hair and cloth it goes in just so far that nothing of it comes out; what the generated meshes had of skin is taken away | 3 min |
| clothes (`sewn.py`) | processor | a net for clothes in pictures from eight sides and the colours cut the worn surface into garments; hems are drawn smooth, holes filled, the one beneath goes on under the one above; what hangs below the hips goes with both legs; no garment has any weight from the head's bone | 1 min |
| thin (`relief.py`) | processor | some 450,000 triangles, both new skins included, become 65,000 to 83,000, each garment with its own colours, the lost relief as a normal picture; only then come inner walls and hems, for two walls thinned apart come out through each other | 1.5 min |
| colours (`generate/face_anew.py`, `skin.py`) | card, then processor | the picture model draws the face once more, sharp, 1024 across; PRISM takes its light out and gives its relief; landmarks lay it on our face. All other skin takes the tone of the face's, lips lose painted glints, and cloth loses the shades of skin that the generator lets run into it | 10 s; 1.5 min |
| strands (`strands.py`) | processor | hair, brows and beards as strands for `C12-lines-3d`: the way in which the lump's shape and colours change least is the way that hair lies there. A trial, not yet part of a figure | 1 min |

The minutes are those of one figure on a machine that others share; with six cores to itself it takes about half.

What an author never sees but what decides whether it can act:

- **A generator can't make a face that opens.** Its mouth is a painted line, its eyes are bulges. Everything that moves has to be put in, and it is always the same: so it is ours, and only its form and colours come from the generator.
- **Generated hands aren't usable.** Six fingers, fingers grown together, both on good pictures. MakeHuman's hand, as large and as thick as the drawn one and of its colour, takes the place from the sleeve on.
- **Colour drifts.** The mesh model's colours are up to 18 (of 100) from the picture's. They are led back to the picture's; a black dress is left alone.
- **Two pictures of one thing never fit each other**, one collar least of all. The first version moved the join of head and body to plain cloth on the chest; the second has none: from the near mesh come the head and its hair, all cloth is the whole figure's.
- **A skin that is pressed point by point under what covers it folds, and a fold turns inside out.** How far each point must go in is a bound, and the skin is the smoothest plate that keeps to all bounds. Which way *in* is, says the surface without its small shape.
- **The outermost of what covers a place decides, not the nearest.** Deep in a beard or a collar there is always some surface that looks the same way.
- **A knee comes through a skirt that hangs on the hips.** Each place of a skirt goes with the skin of either leg that lies over against it, and across the middle from one leg into the other.
- **A face is 300 to 500 pixels wide in the picture that its mesh is made from.** Pores, lashes and a clean lip line aren't in it, and no later step finds them. One more picture of the face alone brings them.
- **Colour has to know what it lies on.** Skin tones ran onto collars, a helmet and white beards as long as colours were compared; they stopped when each place was first asked what it is.

### What is about people, and what isn't

For whoever makes animals and natural things. **General**, in `generate/` (pictures, meshes, bones, names by place), `glb.py`, `relief.py`, `paint.py` (colours led to the picture, gloss of cloth by the generator's own picture), the drawer's prompts, the one command, the sheet, `beneath.py` (what lies under a thing stays under it) and the hems, inner walls and filled holes of `sewn.py`: drawing, shape, colour, gloss, thinning, relief, layers. **About people only**, in `wrap.py`, `headed.py`, `lids.py`, `mouth.py`, `play.py`, `hands.py`, `finish.py`, `bound.py`, `bust.py`, `one.py`, `cloth.py`, `body.py`, `people.py`, `skin.py`, `strands.py`, `actor.py`: the face and the body that are laid on, lids, mouth, lashes, combed hair, braids, hands, which kinds of garments there are, and the view from the front that a face detector needs. The camera's angle is told to the mesh model (40 degrees for a whole figure, 34 for a head): the drawer always draws so, and saying it made the one non-commercial model needless.

## Things and creatures

- **Generated and rigged** (`generate/rig.py`, SkinTokens): a skeleton in 12 to 33 s after 21 s of loading. It comes without names, some doubled, some weights on the wrong leg. `names.py` names bones by where they lie and takes stray weights away; the bear then walked two steps with weight, the heron too, its wings without bones. Long thin things (a boat with oars) are laid down as parts, because a generator spends its resolution on the longest side.
- **By script** (`generate/solids/`): the telescope 20 minutes, the rowing boat 30, both with the engine's own solids and their edges, and what moves moves about a true axis. A generated telescope has a soft edge on every ring; a generated boat has lumps for oars and no rowlocks.
- **A statue** needs no bones: the generated head stands as it is, 6.5 MB, and is the easiest of all.

## What broke, and what it was

| seen | cause | now |
|---|---|---|
| a pink lump in every open mouth, no lower teeth | the detector's mark for the lower lip lies on the upper lip of a shut mouth, so the lower teeth were lifted to the upper ones | the lip's edge is what moves with the jaw |
| shut eyes cut by dark splinters | lids turned by an angle at the ball's middle, though the brow stands far before the ball | distance across the lid from its rim, about the line through the corners |
| rags in collars, a hole where a white shirt was | sorted by colour: a white shirt is as grey as grey hair | the minimum cut |
| specks on hair and crowns after thinning | the generator's picture has a thousand small pieces, and a longer edge cuts across nothing | a new picture for the thin mesh |
| a crown torn, hair in shreds | a comb that took every thin part for a stray thread | it stops when much is "stray" |
| red gown turned black | colours led to the picture's shadow | what is very dark in the picture says nothing |
| a glossy woollen cloak | the generator takes velvet and wool for leather at times, and its metal picture is of no use | cloth is no glossier than cloth, unless the author's words name leather, silk or metal |
| two loose cubes a metre beside the professor | the generator | pieces that stand apart go |
| flakes on necks, in hair, through a forehead | a generated shell has an inner side a millimetre or two under the outer one, and a thinned triangle cuts through both | the inner side is led further in, not taken away: what no view shows is at times the back of a lock |
| a ring round the raised forearm | the arm was sunk a few millimetres under the edge of our hand, and that edge is jagged | sunk by the hand's true edge, and both turn with the same bones |
| sleeves torn open at the armpit | cloth of the arm and of the side touch in the picture, so the mesh has them as one | cut apart, and a sheet of the cloth's colour between |

## What should be built, by whom, in which order

1. **The command as a part of the product** (`PC-characters-3d` for the figure, `C6`'s materializer for the pictures and meshes). Today it is a study's folder on two machines, reached by ssh. The two models belong behind the materializer as one local provider, so that a person asked for in words is a line in the lockfile and its picture, meshes and figure are blobs like any other; the processor's half (`actor.py`) becomes `palladion figure make`. This is the step that turns the study into something every author has.
2. **Relief on figures** (`PC-characters-3d`): a line in `figures/stage.py` that reads `<mesh>/normal`, as surfaces do that aren't figures. The files carry it; without it a thinned coat loses its weave and an old face its lines.
3. **Garments as cloth** (`P3-simulation`): each figure's file names the faces of its gown, coat, cloak or tunic, now closed shells with a hem and with whole legs beneath, the card says of which stuff, and the body under them is there to be met.
4. **Hair and brows of strands** (`C12-lines-3d`), grown on the generated hair's shape and colours: solid hair is what still says "toy" in a close-up of a realistic person. The same makes fur for animals.
5. **Light in skin and a sheen for wool** (`3d-light`): `flesh` pictures and the card's `[flesh]` are in the files.
6. **Animals and natural things by words**: begun by another agent with the general half of these tools.
7. **A face at rest from its own picture.** The authors of the trial liked faces best when they had asked for them near; a third drawing, the face alone, would sharpen eyes and mouth further.

## What the engine lacks for it

- A figure's normal pictures aren't read: `figures/stage.py` on `main` (776a20696c) takes a mesh's colours and its roughness.
- The clear front of an eye: its roughness of .12 lay as a veil on the iris. Mended by PC-characters-3d for the 55th landing (.04, no gloss of the iris itself, and `glint_out` in a card's `[eyes]`, which the figures write).
- `ImagePaint` is refused on boxes with rounded edges, extrusions and lathed solids, so a scripted thing can't wear a picture where it needs it most.
- No sheen (wool, velvet, dust), no picture for metal on a figure, no `[eyes]` for an animal's glass eyes in a card.
- Many people in one picture: one of these figures took 8 ms of a 1080p frame on an L4, ten 32, forty 90, before thinning; six different ones made a package of 1.3 GB, nearly all of it pictures of 4096.

## Licences and sizes

Nothing here was paid for. **Not for commercial use: MoGe-2** (CC BY-NC-SA 4.0 since 2026-12-11), which the mesh model's own recipe asks for the camera's angle. It is **not used any more**: the angle is known and is told. To be read by a person before a product ships: Meta's DINOv3 licence.

| what | licence | size | used |
|---|---|---:|---|
| FLUX.2-klein-4B, with Qwen3-4B as its reader | Apache-2.0, Apache-2.0 | 4.4 + 5.6 GB | pictures |
| Pixal3D | MIT | 5.6 GB | meshes |
| TRELLIS.2's decoders | MIT | 2.1 GB | meshes |
| DINOv3-L (for Pixal3D) | Meta's own, by request | 1.2 GB | meshes |
| BiRefNet | MIT | .4 GB | the person cut from the picture |
| PRISM-Flux, through DiffSynth | Apache-2.0 | 15 GB | a face's colour and relief without light |
| ComfyUI 0.50 | GPL-3.0 | 77 MB + 6.3 GB of packages | runs the four above, as a program beside |
| MediaPipe's detectors | Apache-2.0 | 42 MB | face, hand and body points |
| MediaPipe's `selfie_multiclass_256x256` | Apache-2.0 | 16 MB | what is skin, hair, cloth, worn |
| Self-Correction Human Parsing, trained on ATR, as ONNX | MIT | 267 MB | which garment a place is of |
| MakeHuman's body, shapes and packs through `anny` | CC0, Apache-2.0 | 107 + 281 MB | our face, hands, teeth, skins |
| some of MakeHuman's packs (hair02, hair03, pants02, shirts02, shoes03, suits03, hats03, bodyparts06) | CC BY | | only the figures by numbers |
| SkinTokens | MIT | 1.6 GB | skeletons of creatures |
| meshoptimizer, xatlas | MIT, MIT | | thinning, new pictures |
| Rain (Blender Studio) | CC BY 4.0 | | to compare with |

Looked at and not needed: Z-Image-Turbo (Apache-2.0), TRELLIS.2-Turbo (MIT), Direct3D-V3 (MIT), UniRig (MIT), HairDeck (Apache-2.0). Looked at and left for their licence: segformer_b2_clothes (NVIDIA's own), UltraTex, FLUX.3-klein-image, BiRefNet-v2, ActionMeshV2, grog3d, the SMPL parts of `anny`; MPFB2 is GPL and wasn't needed.
