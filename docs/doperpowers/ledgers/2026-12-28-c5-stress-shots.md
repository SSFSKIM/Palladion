# Stress-test shots: what each found in the engine, and where it stands

Ledger of `C5-cinematic-3d`, 2026-12-28, written as work pauses. The shots follow the owner's ruling of 2026-12-27: gaps are found by informed shots set beside references and beside filmed people, and no longer by authors who are new to the engine. They are samples. None of them is a goal of its own, and what is asked for below is always the general thing.

A shot is built so that `--light all`, the engine's own path tracer, takes the same script. A picture by it beside the film's says whether a fault is the light's, the shape's or the script's. Moments are looked at as stills first, then the whole in motion.

![The wood, the hands, the night and the linen](2026-12-28-stress-shots/pictures.jpg)

| Shot | Script | Asks for | Stands |
|---|---|---|---|
| **Hands that hold**, 7 s: a watch goes from hand to hand, she holds it to her ear | [hands.py](2026-12-28-stress-shots/hands.py) | fingers on a small thing and on each other, polished metal, a face that listens | film drawn four times on heads of `C2`; the best is the newest, `pc/lies-on` 431c02402b with the code of 15a114186c and a9ba5b62e2 |
| **Night at a ship's rail**, 5 s: the focus goes from her to him | [night.py](2026-12-28-stress-shots/night.py) | a lens: discs of far lamps, glints on water, hair against them | stills at 1.0, 2.4 and 4.2 s beside `--light all`; C12-lens-3d drew 90 frames of it from the one-view lens (`c12/lens` c385eb8aa2, #1259), judged below |
| **A linen sheet lit from behind**, 6 s: a boy's hand meets his mother's shadow | [linen.py](2026-12-28-stress-shots/linen.py) | light through a thin sheet, a shadow on it sharp where it touches, cloth in wind | stills at 1.6, 4.8 and 5.8 s; the film waits for the sheet's branch |
| **A wood after rain**: 154 birches, 620 ferns, a puddle, mist, a gust | [wood.py](2026-12-28-stress-shots/wood.py), [plants.py](2026-12-28-stress-shots/plants.py) | thousands of thin leaves that glow, all of them moving; far ones finer than a pixel | stills, and one second of wind with a still camera, both judged below |
| **A kitchen table in the morning**: milk is poured, tea steams | [table.py](2026-12-28-stress-shots/table.py) | a liquid in a glass, sun through glass and tea, a room lit by one window | script written, never run; needs a tree of `p3/liquids` |
| **A wave that breaks on rocks** | none yet | spray, foam, wet stone | next after the table |

## What was found, and who has it

| Fault or gap | Where it was seen | Owner | Stands |
|---|---|---|---|
| Her arm jumps on its way to the ear, by some 350 pixels between two neighbouring eighths of one exposure | hands, 4.08 s, on `pc/keeps-clear`; not on `pc/gives` | PC-characters-3d | mended on `pc/on-55` a9ba5b62e2 (#1206): the side an elbow goes to was worked out for a straight arm, which has none. Measured 192 times a second, no act of four scenes jumps now |
| Blur spreads such a jump into a sweep that never happened, cut off in steps of 16 pixels | the same frame | incremental-animation | mended on `c12/for-55` 4154457fde, for the 55th: the wash over the shelf is gone (14.51 there, 14.53 in 64 moments drawn one by one, 55.3 before) |
| Pupils, the look that throws the head round, the way to the ear over the eye, elbows before the face | hands | PC-characters-3d | mended and seen in the film: the dial is free from 0 to 2.3 s and she takes the watch from below on her open hand, her eyes let go before the hand sets out, the hand goes up outside the cheek |
| The watch isn't at the ear: it stops some 4 cm behind and below it, on the fingertips of an open hand | hands, from 4.4 s to the end, on every head so far | PC-characters-3d | cause known: a hand keeps the hold it took a thing with, and has to change it on the way to one that suits where the thing will lie. First on their list after the pause; the script stays as it is, it is the test |
| Seams at the neck and wrists, ragged ends of sleeves and hair | hands, linen | people by words | a second make with one closed skin |
| The camera's finish oversaturates warm skin by lamp light | hands | `C4` | the owner chose .35 for the finish's `contrast_color`; when a head has it, `finish` goes on again in such shots |
| Discs with holes and dark lines, a line on a forehead, dots round eyes | night | C12-lens-3d | mended on `c12/lens` c385eb8aa2 (#1259) |
| Glints on water become a few discs that change from frame to frame; twice a pale square of 20 pixels stands there for one frame | night, after 2.5 s; 1.625 and 1.875 s | C12-lens-3d | first after the join; the squares were found in the film and told |
| A crack one pixel wide between lid and eye, through which a lamp shines, in the exact picture as well | night, about 0.65 s | people by words | for the second make |
| A shadow on linen too soft or too light where something touches it | linen | `c5/sheet-wip` | open; hems are a stated limit |
| Light that should go straight through several sheets | linen, wood | `c12/sheets-straight` | open |
| Shelves and books as plain boxes | hands | modelling (#1176) | the words exist, the shot's shelf is written with them and not in yet |
| **Plants**: no word for them | wood | [plants and wind](../specs/2026-12-28-plants-and-wind.md) | a grower beside the shot, proposed as a word |
| **One wind for the whole scene**: `P.Wind` blows on cloth and smoke, nothing else can read it | wood | the same page | proposed |
| **Shafts of sun through leaves**: `P.Haze` is lit evenly and takes no shadow, `P.LightShaft` takes none either | wood | C12-densities with 3d-light | to be asked |
| A leaf has one look for both sides | wood | C5-3d-content | proposed in the same page |
| `--light all` refuses a scene under `P.ClearSky` and one with haze, so no outdoor shot can be set beside it as it is | wood | the exact renderer | to be asked; for now the script has a plain sky and a lamp (`PLAIN=1`) |
| **A cut of the camera between two frames shows both shots in one.** The camera's place is a function of time that jumps at 6.12 s; at 60 frames a second that is a fifth of the way into frame 367, and its open shutter mixes the two. A scene has no word for a cut that would lie on a frame, and nothing warns | the scene of three, 6.12 s, on every head | C4, the camera | to be asked: a word for a cut that goes to the next frame, or a shutter that stays on one side of a jump |
| `P.Smoke` is worked out and not yet drawn | table | `c12/smoke` | known |

## The wood, judged

**One second of wind**, 24 frames of 1920x1080 with blur, the camera still, the gust strongest at frame 14. Looked at frame by frame in five places by measuring and by a model that watches film:

- **Far leaves don't flicker.** The crowns sway together; white points on them are glints that stay from frame to frame. Over three frames a pixel's grey there strays from a steady change by 3.4 steps of 255 on average.
- **The sun spots on the path stand still** where their leaves do, without crawling or steps. One glint of a pixel or two comes and goes at frames 7 to 13.
- **The puddle is a stable mirror**, a little coarse when enlarged.
- **No ghost, double edge or tile edge** in the blur.
- **The near ferns ripple like cloth.** That is the script's: their tremble was a wave a hand wide and 1 cm high. It is a third as high and shorter now, and hasn't been drawn since in motion. What a frond needs is leaflets that move each by itself about its stalk, which a bend by place can't say; that belongs to the word for plants.

**Beside `--light all`**, the same moment under a plain sky with a lamp for the sun, 128 samples a pixel: the engine's film light agrees with it to a few percent. Red, green and blue of the engine as a share of the path tracer's: the whole frame 1.02, 1.02, 1.07; the path .98, 1.00, .98; the fallen leaves .99, 1.00, 1.00; the crowns 1.04, 1.04, 1.18; the ferns 1.07, 1.04, 1.12; the puddle .93, .94, .81. So thousands of leaves that let light through are lit rightly; under them the engine has a little too much blue, and in the puddle too little.

**It also found a fault of mine.** The trunks were black in the path tracer's picture and olive in the engine's: the grower made its stems with their fronts inwards. The two renderers disagree about such a mesh, and neither says a word. It is mended in the script and drawn again: the trunks are pale birch bark with dark marks, bright on the side of the sun (the picture above). For after the pause: `P.Mesh` could say that a mesh is inside out when it is built, as `clear=` already turns one.

## The night, judged

Ninety frames of the harbour by the one-view lens, looked at one by one and at normal speed. **The discs keep their size, edge and brightness**, the focus goes over to him without a jump, ladder and helmet cut the discs cleanly, and her hair and braid sit on the lamps without a halo. What one sees first is the glints on the water after 2.5 s. From 3.5 s a lamp shows inside her soft brow with a ragged edge: a sharp cut is right there, the notches are to be set beside the exact picture.

## The scene of three, judged

An older scene, a girl and an old man on a seesaw, drawn again on `C2`'s newest head because the rule for elbows is new there. **Her arms are right now:** bent over the handle at 2.6 s both upper arms hang, where they stood up before her chin and hid her mouth on the head before. Looked at frame by frame from 2.45 to 4.83 s and across the whole: no elbow turns over, no sleeve tears, both mittens stay on the grips and his fingers on the hat's brim. What is left is the script's: his bald head comes through the front of the hat until he lifts it (4.85 to 5.2 s), her raised arm stands behind her own head at the end, and the cut in the table above.

## How to go on

1. The wood's whole move of the camera; crowns that flutter leaf by leaf; someone who walks towards us and brushes a fern, and drops that fall from it.
2. Put linen and night on their owners' next heads: same moments, same path-traced pictures.
3. Build a tree of `p3/liquids` and run the table.
4. Put the second make of the people, the lens and the new shelves into the hands, and draw it once more, for the last time.
