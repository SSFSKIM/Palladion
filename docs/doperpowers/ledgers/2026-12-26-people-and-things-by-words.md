# People and things by words

How does an author, an agent that writes code and sees pictures and has no modeller, get the person, animal or thing the story needs, from words, in minutes, good enough for a close-up, ready to act (`P.Figure` and its card)? A study of 2026-12-26, on `scratch/people-by-words` (`tools/people/`).

## The answer

1. **People: one command, from sentences to a figure that acts.** The author writes who it is, what they wear, in which style, and their age, height and build. The tool draws four pictures, the author picks one, and some ten minutes later a folder stands that `P.Figure` opens: a face with every shape a line of speech needs, eyes that look and shut, hands with fingers that grip, clothes named for the cloth solver.
2. **How it is made:** an open picture model draws the person whole and once more near; an open model makes a mesh of each; the near one gives everything down to the chest, bent softly onto the whole one. **Our own face, MakeHuman's with its forty-odd shapes, is laid on the generated one**, and our own hands, teeth, eyes and lashes take the place of the generated ones, which can't act. The skin is painted last, from the face drawn once more sharp and without light. The generator gives the look, the parametric body gives the acting. Neither can do the other's part.
3. **People by numbers alone** (MakeHuman's body reshaped, no generator) take seconds and are right for a plain realistic extra. As soon as they are stylised they all look like the same mannequin.
4. **Things that are grown, worn or sculpted: generate** (a bear, a heron, a statue, an old boat's hull). **Things that are turned, sawn or bolted: write a script** (a telescope, a rowing boat): sharp edges, exact joints, a tenth of the size.
5. **Animals:** the mesh is good at once and the bones are not. An open rigger gives a skeleton in half a minute, and naming its bones by their place made a bear and a heron walk. Fur is a matter for the engine.
6. **It costs** no licence fee and no service: every model that is still in use allows commercial use (one licence, Meta's for DINOv3, is to be read by a person first).
7. **What a figure weighs:** made with 230,000 to 340,000 triangles and then thinned to 45,000 to 60,000, with new pictures of 2048 and the lost relief in a normal map: a package with one of them went from 275 MB to 92. At the size of a face that fills the picture the only visible loss is the outline of loose curls, so curly heads keep more.
8. **Weak now:** the outer corners of eyes on faces with modelled lashes, a gown that moves like trousers until it is cloth, long hair that is one solid piece, wool without sheen.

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
| draw | card | FLUX.2-klein draws the whole person, arms a little away, four seeds; the author looks and picks | 25 s a picture with the loading, 5 s without |
| near | card | the same person's head and shoulders, from a cut round the face of the picture that was picked | the same |
| shape | card | Pixal3D makes a mesh of each picture, 100,000 and 200,000 triangles | 3.3 min for the two |
| face | processor | MakeHuman's face goes on the generated head: 478 points of a detector seen from three sides, then the surface; eyes as balls behind lids that turn about their corners; teeth, tongue, lashes; its forty shapes scaled to this mouth and these lids | 1.5 min |
| body | processor | joints from a body detector and the generated thickness; bones by the way *through* the body, so that an arm that hangs on a coat doesn't take the coat along; our hands for theirs; braids get bones of their own | 1.5 min |
| bust (`bust.py`) | processor | the near mesh gives head, neck, collar and shoulders; below the chin a smooth field bends it onto the whole figure, which it meets on plain cloth, 13 to 22 cm from the neck, in the colours of the near one. Before, the two met at the collar, and no two pictures of one collar ever fit each other | 1 min |
| thin (`relief.py`) | processor | 230,000 to 340,000 triangles become 45,000 to 58,000, with new pictures and the lost relief as a normal map; the inner sides of hair and collars are led further in first, or they stick out of the thinned outer ones as chips; garments get their number and the body under them is written beside | 0.5 min |
| skin (`generate/face_anew.py`, `skin.py`) | card, then processor | the picture model draws the face once more, sharp, 1024 across; PRISM takes its light out and gives its relief; landmarks lay it on our face. All other skin takes the tone of the face's. What is skin, hair, cloth or worn is told by a segmenter in renders of the figure from fourteen sides, and a colour stops where a part does | 10 s; 1.5 min |
| strands (`strands.py`) | processor | hair, brows and beards as strands for `C12-lines-3d`: the way in which the lump's shape and colours change least is the way that hair lies there | 1 min |

What an author never sees but what decides whether it can act:

- **A generator can't make a face that opens.** Its mouth is a painted line, its eyes are bulges. Everything that moves has to be put in, and it is always the same: so it is ours, and only its form and colours come from the generator.
- **Generated hands aren't usable.** Six fingers, fingers grown together, both on good pictures. MakeHuman's hand, as large and as thick as the drawn one and of its colour, takes the place from the sleeve on.
- **Colour drifts.** The mesh model's colours are up to 18 (of 100) from the picture's. They are led back to the picture's; a black dress is left alone.
- **Two pictures of one collar never fit each other.** Every rag at a neck came from head and body both bringing it, however well the cut was chosen. What helped was to move the join to where nothing is: plain cloth on the chest and shoulders.
- **A face is 300 to 500 pixels wide in the picture that its mesh is made from.** Pores, lashes and a clean lip line aren't in it, and no later step finds them. One more picture of the face alone brings them.
- **Colour has to know what it lies on.** Skin tones ran onto collars, a helmet and white beards as long as colours were compared; they stopped when each place was first asked what it is.

### What is about people, and what isn't

For whoever makes animals and natural things. **General**, in `generate/` (pictures, meshes, bones, names by place), `glb.py`, `relief.py`, `paint.py` (colours led to the picture, gloss of cloth by the generator's own picture), the drawer's prompts, the one command, the sheet: drawing, shape, colour, gloss, thinning, relief. **About people only**, in `wrap.py`, `headed.py`, `lids.py`, `play.py`, `hands.py`, `finish.py`, `bound.py`, `bust.py`, `cloth.py`, `body.py`, `people.py`, `skin.py`, `strands.py`, `actor.py`: the face that is laid on, lids, mouth, lashes, combed hair, braids, hands, sleeves and garments, and the view from the front that a face detector needs. The camera's angle is told to the mesh model (40 degrees for a whole figure, 34 for a head): the drawer always draws so, and saying it made the one non-commercial model needless.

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
2. **Relief on meshes that bend** (`C5`, `c5/bent-normals`, and a line in `figures/stage.py` that reads `<mesh>/normal`). The files carry it since today; without it a thinned coat loses its weave and an old face its lines.
3. **Garments as cloth** (`P3-simulation`): each figure's file names the faces of its gown, coat, cloak or tunic, the card says of which stuff, and the body under them is there to be met. Skirts are the one thing that every viewer sees as wrong in a walk.
4. **Hair and brows of strands** (`C12-lines-3d`), grown on the generated hair's shape and colours: solid hair is what still says "toy" in a close-up of a realistic person. The same makes fur for animals.
5. **Light in skin and a sheen for wool** (`3d-light`): `flesh` pictures and the card's `[flesh]` are in the files.
6. **Animals and natural things by words**: begun by another agent with the general half of these tools.
7. **A face at rest from its own picture.** The authors of the trial liked faces best when they had asked for them near; a third drawing, the face alone, would sharpen eyes and mouth further.

## What the engine lacks for it

- A figure's mesh drops its normal map; `c5/bent-normals` has the shader, not the reader.
- The clear front of an eye has a fixed roughness of .12 (`stage.py`, `_look`): wide weak lamps lie on it as a veil that greys the iris in a close-up. .05 would do.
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
| MakeHuman's body, shapes and packs through `anny` | CC0, Apache-2.0 | 107 + 281 MB | our face, hands, teeth, skins |
| some of MakeHuman's packs (hair02, hair03, pants02, shirts02, shoes03, suits03, hats03, bodyparts06) | CC BY | | only the figures by numbers |
| SkinTokens | MIT | 1.6 GB | skeletons of creatures |
| meshoptimizer, xatlas | MIT, MIT | | thinning, new pictures |
| Rain (Blender Studio) | CC BY 4.0 | | to compare with |

Looked at and not needed: Z-Image-Turbo (Apache-2.0), TRELLIS.2-Turbo (MIT), Direct3D-V3 (MIT), UniRig (MIT), HairDeck (Apache-2.0). Looked at and left for their licence: UltraTex, FLUX.3-klein-image, BiRefNet-v2, ActionMeshV2, grog3d, the SMPL parts of `anny`; MPFB2 is GPL and wasn't needed.
