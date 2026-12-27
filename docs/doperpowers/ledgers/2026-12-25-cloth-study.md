# How a cloth is worked out: the solver study

For [simulation's first slice](../specs/2026-12-25-simulation-design.md), "The solver study". By `P3-simulation`, begun 2026-12-25. Source beside this page in `2026-12-25-cloth-study/src/`. **Status: explicit small steps are chosen (2026-12-26); the job in the daemon comes next.**

## The choice

**Explicit small steps.** They pass by eye on the flag, the drape and a figure's shirt, let nothing through, give the same bits, need no sum over the whole cloth, and what they show doesn't hang on the number of points: 38,000 and 151,000 points lay the linen in the same folds at the same places at every one of 12 moments. No rival was built. Where a rival could win is known and written down (stiff things, very many points), and the job doesn't ask how a solver solves, so one can stand beside this one later.

*How the cost grows.* With the points: a step gets shorter as they come closer, so four times the points cost eight times as much by reckoning, 5.8 times measured (38,000 to 151,000). With stiffness over weight: by its root. With contacts: little; a figure's shirt has 7 contacts a point and costs 1.9 times what the drape with 4 costs per point and step. With what stands around: a body costs by its pieces near the cloth, but finding where a skin has folded into itself walks all of it, 25 ms twice a frame for 66,000 points, a third of the shirt's time. That one is to be made a tree before a dressed figure stands among furniture.

*What room it leaves for what films ask:*

| | What this method has for it | What is still missing |
|---|---|---|
| a dress in a dance | layers are contact like any other; a point that moves fast is looked for further out; seams are shared points, hems are layers along an edge | gathers in the cut; the fold search as a tree |
| a tent in a storm, a sail that bursts | steps shrink by the root of stiffness over weight, and canvas is both stiffer and heavier: it costs what linen does. A tear is a face that is dropped and a point that is doubled, with nothing to factor anew | ropes and poles; the list of pieces made again as faces part |
| a knot, a wound scarf | rubbing sticks and doesn't creep (0.000 mm at 15°) | not tried under strong pull |
| a bag, a balloon, a cushion | one sum of the volume a period, one push along each face | all of it; the sum in a fixed order |
| paper, foil, creased leather | bending is a spring per hinge, so a bend that stays is one number a hinge more | the number. Paper resists stretch some 150 times as much as linen at half the weight (3 GPa, .1 mm): 18 times the steps. **Here a rival may win** |
| knitted, quilted, fur-lined | stretch is one function in one kernel | the functions; layers sewn together at points |
| a cloth that somebody grips | a pin is a point that goes along with a body's, by turns | pins that come and go |

*And beyond cloth:* its contact (pairs found once a period on straight ways, never left out, rubbing that holds, the same bits) serves stiff bodies as it is, as they need the same steps to stack without humming; their own part is a sum of pushes a body.

## The method: explicit small steps

No system is solved. The cloth takes steps as short as the fastest wobble of its mesh asks for, some 700 to 1,800 a frame of 1/60 s, each one kernel over tiles of 64 points that read their rim and add up nothing across tiles. Agreed with `Palladion-advisor` as the one to beat: rivals are tried where it is weak and not on every scene.

- *Stretch* along warp and weft and shear by triangle; *bending* by hinges whose weights are fitted once per mesh, so that a cylinder costs what the fabric's number says (within .5 % along warp and weft; up to 34 % too stiff on the bias of an even grid, 16 % on a free mesh).
- *Air:* see "How the air is worked out" below.
- *Which pairs can meet* is asked once a period of 1 ms, along each point's **mean** speed over the last period and as far to its side as it strayed before. A point that strays further has the frame done again in periods half as long, so nothing that could meet is ever left out. Periods are tried longer again after 4 good frames, then 8, 16, up to 64.
- *Contact:* in each step pairs push and rub, added as whole numbers so that no order shows. *Friction holds:* each pair has a spring from where it stuck, carried from period to period; past Coulomb's limit it slides. *Cloth doesn't bounce:* a pair that parts is pushed no more, and a point's force is shared by all pairs about to push it.
- *The bound:* no point goes further in one step than .45 of its distance to the nearest thing. Pushes alone let one pair of edges through in an elbow: up to 49 contacts share a point's force there, and each got weak.
- *A list that runs over* is made longer and the frame done again; no pair is left out.
- *Where a body's skin has folded into itself* it is no obstacle: a point is told by its winding number two gaps outside the skin, on the card, for the points near the cloth. The run gives the list of points left out.

### How the air is worked out

*(Since 2026-12-26, after the first author's flag flew in a breath of wind and knotted itself in a strong one. The program beside this page still has the first form: each triangle dragged on its own, 1.6 times half the density times speed times speed across.)*

What meets a triangle is told apart in two. **What meets the cloth in the large** presses on it: half the density times the speed squared times x (.5 + .9 x), where x is the sine of the angle between the wind and a face that is seven parts the smoothed one and three the triangle's own. A sheet face on so has 1.4, as a plate or an open cup has, and a sheet nearly along the wind far less. **How a triangle goes against what is round it** is braked with 1.6, which is what dies small wrinkles down. Along the face it is .05.

**Layers share the wind.** Every fourth period the cloth's faces are added up in cubes (their side .15 of the root of the cloth's area, .4 m at most): how much cloth stands across each direction, which way it faces in the sum, how it goes. The share that a triangle gets of the wind is one part of as many as there are layers in its cube across that wind. Without it a flag hanging in ten folds meets ten times the wind that it does, and flies when it should hang.

A nylon flag of 2.4 x 1.6 m, points 8 cm apart, how far its fly edge stands out from hanging: 22° at 1 m/s, 53° at 2, 75° at 3.5, 83° at 7 (before: 38° at 1, 78° at 2). The rule by which sailors read a flag, four degrees a mile an hour, gives 9°, 18°, 31° and 63° for heavier flags, so ours is still the livelier of the two; nylon is made to be. A metre of silk let go flat comes down at .9 m/s as long as it lies across its fall, as its weight and 1.4 say, and at 3.5 m/s once it has turned on its edge, where nothing but the .05 holds it: likely faster than a real one, which flutters.

A better founded air was built and lost. In it the sheet parts a flow without friction: where it pushes air across itself the pressure jumps, long waves take much air along and short ones little, and air running along a wave drives it on. It costs a third more and does what it says: a flag beats by itself, 2.7 times a second, without any gust. But small wrinkles then live on, because plain drag is what dies them down (within 10 ms): the flag of 45,000 points looked like crumpled paper, while plain drag gives broad folds with fine ones where the cloth is pulled. It stays in the source (`air=True`), off. Two things from it: a flag beats some 3 times a second either way; and gusts of 60 % of the wind, with which the first flags ran, are a storm that crumples any flag. 30 % is a lively day.

## Measured

Seconds of an L4 for a second of film, with contact, three frames at each scene's start, other jobs on the card at the same time (upper bounds). Before the bound was added.

| | 10,000 points | 40,000 | 160,000 |
|---|---|---|---|
| flag, 3 x 2 m nylon | 2.9 | 3.2 | 28 |
| drape, 1.8 m linen | .6 | 2.6 | 23 |

What goes through, counted as edges that cross a face, in 64 bits, on the solver's own triangles:

| Run | Points | With the bound | Crossings |
|---|---|---|---|
| flag 3 s and 4 s, linen drape 2 s, silk drape 2.6 s (L4) | 40,000 | no | 0 at 8 or 9 moments each |
| elbow without room (L4) | 5,500 | no | 4, cloth in cloth, from 1.85 s until it straightens |
| elbow that closes tightly, to 2.7 s (processor) | 5,500 | yes | 0 at 54 moments |
| elbow without room, 1.65 to 2.05 s, folded skin left out (processor) | 5,500 | yes | 0 at 24 frames |

With the bound and the friction that holds (all 0 at every moment looked at): flag 40,000 to 2.85 s, silk and linen drapes 40,000 to 4 s, **a figure's shirt of 22,456 points over 11 s of acting** (28 moments; a body of 66,403 points). The surface that is drawn, refined 3 parts an edge, doesn't cross itself or the refined body either in the flag, both drapes and the tight elbow.

| On an L4, others beside | Points | Seconds of card for a second of film |
|---|---|---|
| linen drape, 3 s | 37,900 | 5.1 (13.6 with a full card) |
| the same, stretch a quarter as stiff | 37,900 | 3.3 |
| the same at full stiffness, finer | 150,700 | 29 |
| silk drape, 4 s | 37,900 | 15.4 with a full card |
| flag, 7.5 s | 44,900 | 12.3, with hems 8.7 |
| the same, stretch a quarter as stiff | 44,900 | 5.5 |
| figure's shirt, 11 s | 22,500 | 9.4 |

*How much softer stretch may be* (linen drape): a quarter as stiff looks the same at every one of 12 moments, folds in the same places; 99 of 100 edges then stretch under 1.6 %, the worst 4 %, and it takes half the steps. A sixteenth looks alike in a still, but stretches 6 and 14 %, and the points stray so far that periods get short and it costs twice the time instead of half. The flag at a quarter beats alike, as high and as often, with the same folds; 99 of 100 edges under 4 %, the worst 17 % for a moment where the corner whips. **So a quarter is the rule, and full stiffness is there for who asks.**
*Stretch:* 99 of 100 edges under 1 % in the drapes, 2 % in the shirt (single edges 10 %), 2.5 % in the flag.
*Bits:* a run done again, and one stopped and gone on with, give the same bits on the L4 with contact, lists that ran over and shortened periods; so do runs whose memory was filled with anything beforehand.
*Slope:* on a board at 15° a cotton patch moves 0.000 mm in half a second; at 25° it gathers speed at 1.32 m/s² where Coulomb says 1.03 (friction 9 % low).
*Rest:* cloth loses .05 m/s² to rubbing in itself, whatever its speed (half a hundredth of gravity). So a linen drape lies still after 6 s and silk after 4.5. The solver's bytes go on changing, by what floats round, .002 mm a second in the middle; a sample that lies within .02 mm of the last is therefore given as that one, and the frame isn't drawn again.
*Hems* are layers along an edge, 2.5 cm, 3 times the weight and stretch, 8 times as stiff to bend: the flag's free edge crumples less (28° over 5 cm for 31).

*The laboratories' drape test* (30 cm of cloth over an 18 cm disc, share of the ring in shadow and number of folds, at 9 mm):

| | here | measured |
|---|---|---|
| silk .055 kg/m² | 55 %, 8 folds | |
| cotton .12 | 51, 9 | 62 to 66 (cotton with polyester, .14 to .25) |
| linen .17 | 69, 7 | 76 to 82 (.19 to .24) |
| wool .25 | 49, 8 | |
| denim .40 | 78, 7 | 77 to 89 (.30 to .35) |
| leather .70 | 95, 7 | |

Measured values: Indian Journal of Fibre & Textile Research 48 (2023), p. 99, fifteen cloths; none found yet for silk, wool and leather.

*How coarse a draft may be* (2026-12-26, the study's program on an L4, both with hems; card seconds a second of film at 60 steps a second):

| | points | card, s |  what is as in the finest |
|---|---|---|---|
| flag 3 x 2 m, 12.5 mm | 45,000 | 5.9 | |
| 25 mm | 11,300 | 2.2 | every fold that is wider than a hand, the edge, the corners, at each moment looked at over 3 s |
| 40 mm | 4,500 | 1.4 | the same large shapes and the same moments; the fine creases by the pole are gone |
| cloth over a round table, 9.9 mm | 38,700 | 11.8 | |
| 20 mm | 9,600 | 1.3 | the corners, the hang and the number of folds; single folds stand elsewhere by up to a fold |
| 30 mm | 4,300 | .7 | likewise |
| 40 mm | 2,500 | .65 | likewise, and the hem begins to look cut |

So a draft of some 5,000 points shows an author where the cloth goes and when, for a flag in a wind to the fold. For what falls and folds by chance, no two spacings give the same folds, and a draft tells its hang and not its folds. Below 5,000 points the card waits for the number of dispatches and not for the points.

## What went wrong, and what it taught

- **A test that asked for the impossible.** The first arm folded through itself from 1.7 s on, and the cloth was blamed. The arm is now checked for crossing itself. Real elbows and armpits do this, so it stays as a test of its own.
- **Dropped pairs looked like a result.** The first sleeve ran with a list that had overflowed; the picture looked fine.
- **A card that failed, 2026-12-25 06:04Z** (Xid 109, a dispatch that held the card too long; one job of another session was lost). Changed kernels had run on a processor's driver only and then beside other people's jobs. It could not be repeated: the failed source three at once with empty caches ran 6 times of 6, and filled memory gives the same bits. The first cause stays unknown; the drawing kernel that walked the whole picture for each of thousands of blown-up triangles explains how it held the card, and has a ceiling now, as every loop has. Rule since: a changed kernel runs alone first, after a run in filled memory on a processor.
- **A record that grew and a buffer that didn't.** One number was added to the box of a piece, and its buffer stayed 16 numbers wide: kernels wrote 4 bytes a piece past the end. On a processor's driver every second run died or gave other numbers; it was found the hour before the card would have run it. Now the widths are read from the kernels' own text and compared, and the filled-memory run looks behind every buffer's end.
- **Speeds of one instant are not the speeds to store.** In resting silk single points quiver at up to 15 m/s within a frame and move by under .5 m/s from frame to frame. A sample has to store the mean over a short time, or motion blur shows the quiver.

- **Friction that only slowed** let leather slide off its disc within 7 s. A pair needs to remember where it stuck.
- **A start under strain** (a shirt sewn from flat pieces round a body) snapped points further than anybody had looked. Now a point that strays is noticed, and such a start comes loose at a bounded speed.

- **What a run needs, asked of a run that had gone mad (2026-12-26).** When a list ran over, the frame went on to its end without contact, the cloth went through itself, and the longest list of that was taken for what was needed: 20 GB for a dust sheet over a chair. Counting now stops where a list first runs over, and so does the work.
- **A bound that pinned what it guarded.** No point goes further in a step than .45 of its way to the nearest thing. Taken without looking at how that thing moves, a point beside a body that comes nearer got no room at all: it stood still and the body ran over it. That was the corner that hung from the plinth, and the hem that stuck out in the air. The bound now holds how two things go *against each other*; what they do together is free. So it is between two layers of cloth, or a skirt wrung tight could not turn.
- **Tried on a skirt wrung round a pole,** which has a test now (2.5 turns in 2.7 s, a cloth of 2,304 points), four more things let cloth through a body, each worth a part of it: how a body goes was taken in the mean of all places where a point touches it, though a point between two of them is led by neither (the body's turning is now followed to each point's own place); the nearest place on a face two metres long and two centimetres wide was millimetres off in 32 bits (its last part is now worked out from what is left over); an edge that had got in was pushed further in, as two edges know no inside (a body's edge now asks which way its skin faces); and what was in was held there by the bound itself (it now comes out). 199 points deep in the pole became none.
- **A seam shook itself to pieces.** The small step is as short as the fastest wobble asks. That was reckoned with a seam's three layers of weight and one layer of pull, so the step came out too long wherever the seam's triangles were the smallest, which is every cloth that is cut round. The hard small wrinkles over a whole silk, a skirt that crumpled on the spot and lists of a million places came from there.
- **A read past the end that only a card minds** (2026-12-26, some fifty losses of a shared card in two spells, 08:32 to 08:44Z and 09:36 to 09:41Z). The kernel that asks which way a body's skin faces looked a body's points up in a table that held the cloth's alone, took other data for places in memory, and read gigabytes away. It takes pins and bodies in one scene to meet it, so neither the tests nor the bounded first run did; the processor's driver mostly let it pass, and a script that began again by itself repeated the loss. Now that table holds both; the test for reads past the end works out a scene with a cut, a hole, a seam, pins and a body of many points, and fails on the old kernel; and a cloth's scripts never repeat a run that failed.
- **A long list is a long dispatch.** One dispatch goes over all places that nearly touch. That list has a ceiling now, of 200 a point and 8 million in all, as has that of tiles, 60 a tile and 65,536 in all; past it the run ends with a message. Measured alone on an L4, each scene whole: no dispatch of the seven scenes held the card for more than 20 ms (submissions of 70 to 160 dispatches took 10 to 20 ms in four of them; in the other three, cut to at most 8 dispatches a submission, 7, 15 and 18 ms).
- **A pin that is one point** carries a sail by one thread's end, which pulls out into a needle. A corner or a place is held by a patch now, sewn up in layers that run out into the cloth, as a sailmaker does. And threads that lie straight pull harder: past 2 % a fabric is two and a half times as stiff.

## Not done

A flag's pull on its pole against measured drag; how a sheet flutters that falls on its edge; silk, wool and leather against measured drapes; the elbow without room over its whole course; the shirt and the hemmed flag in our own picture; a tree for skin that folded into itself.
