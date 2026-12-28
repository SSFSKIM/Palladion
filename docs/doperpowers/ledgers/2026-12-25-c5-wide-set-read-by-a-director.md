# The wide set's first round, read as a director would

`C5-cinematic-3d`, 2026-12-25. Twelve authors who had only the guide made eight seconds each on subjects drawn at random (`perf/c11/wide-1.md` has the set, the judges and what was wanted). This page asks something else: **what would these authors have had to be told, which defaults would have done it for them, and what does the engine lack?** Written before I read that page's findings; the two agree, and the last part says where one adds to the other. Sources: the twelve scripts, reports and finished films, every picture an author looked at in order (from the transcripts, 745 of them), and trials on nine of the scenes with other lamps and another finish.

## In short

1. **The ideas are good and the light is the difference.** Everyone found a moment worth eight seconds. What separates the best (the fruit, the virus, the piano, the antibody) from the weakest (the statue, the astronaut) is one strong light with a direction, a dark to set it off, and a subject that belongs to the air behind it.
2. **Everyone built the same four things by hand:** a finish over the picture (12 of 12), curves through stops in time (11), a sky or surrounding in a shader (9), a blur for the lens (5). The first two are cheap to give and nearly the same in every script.
3. **Two blind judges preferred a simple proposal to today's default lamps** on 5 of 9 of these scenes, and today's on 2 (the dark inside of a piano, letters that glow in the night). Today's are too even, too weak, and stay behind when the camera draws back.
4. **Nobody used `scene.play` or `.animate`**: 0 of 12. All drove their shots by formulas of the time. The guide teaches the pace of a lesson and not that of a shot.
5. **Faces are the weakest thing in every film that has one** (astronaut, statue, bear, boatmen), by their authors' own words too. A third of that is light, which can be given today.

## What is cured where

| What went wrong or was done by hand | In how many of 12 | Cured by | State |
|---|---|---|---|
| Glow, dark corners, contrast, colour, grain in a shader of their own | 12 | **a default** ([below](#the-finish)) | words in the 51st, all off; dark corners have no word |
| "Through these values at these seconds", written anew by each; four more wrote an ease from one second to another | 7 + 4 | **a word** ([below](#a-value-through-stops)) | missing |
| A sky, a sea of air, a night behind the scene, by a shader on a ball | 9 | a word: `P.Scene(sky=)` in the 51st, `P.ClearSky` on its way (`C5-water`); thin cloud and a night after that | partly |
| Subject and background lit by two different suns | statue, rabbit in part | the same; a sentence in the guide | |
| Lamps placed and measured by trial | 9 of the 9 that light with the engine's lamps | **a default and four named lights** ([below](#light)) | missing |
| Air that parts near from far, written into each material | 7 | `P.Haze`, 51st | the guide should say *when*: every shot deeper than about five times its subject |
| Lens blur wanted, refused; five wrote one | 9 | `C12-lens-3d`, 52nd | |
| Own material on many copies refused, so meshes were merged or left out | 7 | `C5-3d-content`, 52nd | |
| Copies that can't read a table; one fitted polynomials to go round it, one routed trackers | 4 | the engine | `C3`, data from data |
| Bodies, cloth, paper, wrinkles that bend | 7 | shapes by samples, 52nd; skeletons (`PC-characters-3d`) | |
| Light that comes through flesh, leaf, paper | 5 | the engine (`3d-light`) | |
| What glows lights nothing | 4 | the engine, 53rd | in the 51st the guide says so and what to do |
| Neighbours aren't mirrored | 4 | mirrored rays, 52nd | |
| Soft shade in corners left out, because the processors' renderer gives up after 20 s | 6 | **the round itself:** pictures on a card | things float, plates lie flat |
| `emission` found in the library's source; six read the source at all | 8 use it | the guide | `glow=`, 51st |
| The last two to four seconds bring nothing new | 5 (fruit, piano, boat, astronaut, statue) | a sentence in the guide | |

## Light

**What the authors chose.** Seven of the nine put the main lamp beside or *behind* the subject, 95 to 178 degrees round from the camera, 7 to 36 degrees high, at 5 to 17 lux. The next lamp gives about a sixth of it (the middle one of nine; a thirteenth for the astronaut, as much as the main one in the piano). Ours: from behind at 4 lux, a rim at 1.7, a fill from the camera at 1 and .2 from all round, so a bit over 2 to 1. That is why it looks like a catalogue.

**What fails besides.** The three panels are sized and placed by what the camera first sees. Where a script has a sky on a ball, they fit the ball: for a rabbit 2 m high they stand 1,500 m off and shine at a point 430 m behind him. Where the camera draws back (more than four times in five of nine shots), they stay where they were: the dragon curve goes black in mid-shot, the field of letters is lit in one spot.

**Proposal for the default,** tried on nine scenes ([picture](2026-12-25-wide-set/lamps.jpg): author, today's default, proposal):

| Lamp | Round from the camera | High | Lux | Colour (linear) | Shadows |
|---|---|---|---|---|---|
| main, a far lamp .3 rad wide | 65° to its left | 30° | 9 | 1, .88, .72 | yes |
| edge, far | 140° to its right | 22° | 2.2 | .55, .72, 1 | yes |
| from all round, darker in corners (`fill`) | – | – | .4 | .80, .87, 1 | – |

- *Far lamps, not panels:* nothing to fit, nothing left behind.
- *Round from the camera's middle place over the shot,* not its first: two of these cameras go 60 and 95 degrees round.
- Two blind judges, pairs in random order, no word of what differs. Both took it for the statue, the rabbit, the fruit (large), the dragon curve (large) and the virus; both took today's for the piano and the glowing letters; they split over the antibody and the astronaut.
- *Where it fails:* black lacquer and brass go grey under light from the front, and nothing can glow in daylight. With .22 from all round and an edge of 1.6 the piano gets its blacks back and the astronaut's face goes darker, so the number lies between the two. No single default is right for a night, hence the names:

| `P.Scene(light=...)`, or whatever word `C3` finds | Main lamp | Beside it | Tried on seven scenes |
|---|---|---|---|
| `"day"`, the default | as above | as above | – |
| `"evening"` | 50° left, 18° high, 9 lux, 1 .62 .33, sharp | edge 1.4, blue; sky .7 with a pink horizon, casting shade | by my eye the best on the statue: she belongs to her sky at last |
| `"backlit"` | 160° round, 24° high, 11 lux, 1 .80 .58 | 1.8 from the front left without shadows, .45 all round | tissue, fur and leaves; dull on opaque things with no bright ground |
| `"night"` | 150° round, 30° high, 2.6 lux, .50 .68 1 | a warm lamp .9 at 70° right, .10 all round | the astronaut; for things that glow |

Each is a start an author then changes lamp by lamp; that is worth more than the numbers. The numbers are one person's eye and two judges on stills 400 pixels wide, nothing in motion.

## A face

Three faces, the main lamp at five places round each ([picture](2026-12-25-wide-set/faces.jpg); −90, −45, 0, +45, +90 degrees from where the *face* looks, 35° high, 8 lux, edge of 2 from behind it, .5 all round):

- **45 degrees from where the face looks, on the side towards the camera,** is best or as good as any on all three: a woman in profile, a statue in three quarters, a rabbit from the front. In front of the face flattens the rabbit and leaves the profile dark. At 90 half of a face seen from the front is gone.
- So a light for a face can't be placed from the camera alone. It takes one more fact, the way the face looks: `P.Lamp(aim=head, from_side=45°)` on a figure that knows its front (`PC-characters-3d`), or a sentence in the guide until then.
- The astronaut's author went from .16 to .42 lux on that side and added a third lamp, against 5 lux from behind, and her face is still darker than anything round it but the sky. In the candle shot of the main study the face stood one stop under a middle grey. *My rule of thumb, not tried: at most 1.5 stops darker than what it stands before, or a silhouette on purpose.*

## The finish

Every one of the twelve wrote it, and nearly the same. The middle values: corners darkened by .42 of the light, an S-curve mixed in by .35, colour 1.12, grain .022, a glow of what is above half of white.

One finish with about those numbers, laid over eight scenes in place of their own ([picture](2026-12-25-wide-set/finish.jpg): without, the author's, one for all): both blind judges preferred it to none in 7 of 8, in 4 of them both "clearly"; the eighth is the piano, dark already. Against the author's own it is as good in six by my eye; the antibody wants more contrast, the burning dragon curve a glow that starts lower.

**Proposal:** a lit 3D scene starts with a finish. In the words of the 51st that is about `contrast=1.1, contrast_around=.25` (*corrected on 26 December:* `1.15` round .18, as this page had it first, burns whites that the shader's S-curve keeps; this pair is the nearest by numbers), `saturation=1.1`, `bloom=1, bloom_from=.6`, `grain=1`, and a new word for the corners, `corners=.4`. `scene.camera.set(finish=None)` takes it off. *Against it:* a colour that carries a meaning shifts, and flat 2D must keep its bytes; so for 3D scenes alone, and not over diagrams.

## A value through stops

Seven authors wrote a function that takes `(second, value)` pairs and gives a smooth curve that never swings past a stop; four more an ease from one second to another. It is how a shot is thought: *at 1.2 s still close, at 3.2 s out, at 5 s on the whole.* The library has the two halves (`X.sampled(X.SampledTable(...))`, `X.time()`) and no word.

```python
view.distance  = P.stops({0: 42, 1.2: 43, 3.2: 82, 5: 104, 8: 53})      # by ratio, as a distance is
view.elevation = P.stops({0: -15, 3.2: -5, 8: 3}) * P.DEGREES
sun.strength   = P.stops({0: 1, 5.4: .1})
```

A monotone curve (five of the seven took a cubic from SciPy or wrote one out; *since then* one of the fifth degree, which needs no rounding of its corners), at rest at both ends unless said; points and colours too; read by anything that takes a value, **copies' formulas included**.

**How fast a camera may go,** from nine films (camera read from the scripts, 481 moments each):

| Pull back | Times wider | Seconds | Fastest widening a second |
|---|---|---|---|
| statue | 2.5 | 4.6 | .39 |
| letters | 4.3 | 3.6 | .59 |
| virus | 7 | 3.9 | .95 |
| antibody | 16 | 4.1 | 1.15 |
| piano, a whip on the chord | 14 | about 3 | 1.46 |

- Four of the five that drew back more than four times (these four and the dragon curve, less the piano) went by ratio, by hand. `C4` has settled that for the 52nd; this is its confirmation.
- **When a move has no `run_time`:** 2 seconds for each time the view grows e-fold (2.7 times), never under 1; so 3.9 s for seven times. A turn: 5 to 20 degrees a second, 40 only as a whip.
- Under Manim's `smooth` the same way is a third faster in its middle than under the quintic ease that six of them wrote (4.9 against 3.65 for seven times in one unit of time). For camera moves the quintic is the better default.

## Sentences for the guide

The guide (51st) has 114 kB and tells how each thing is said. Nothing tells how a shot is made. A section of its own, **"A shot of a few seconds"**, first among the 3D parts:

> **Decide what the last frame shows, and let every second go there.** Eight seconds hold one event: something is seen, it changes, and the change shows what it was. If nothing new happens after the event, end there, or keep something alive: light that goes on moving, dust, breath, a slow push of the camera (2 to 4 % of the distance a second).
>
> **One thing is brightest, or stands dark against the brightest.** Shrink the picture to a stamp: if the subject isn't the first thing you see, change the light, not the subject.
>
> **One lamp does the work.** Give the main light five times what all others give together. From the side it shows form, from behind it shows edges, fur, leaves, glass and mist. From the camera it shows nothing.
>
> **The subject stands in the same air as its background.** Where the sky is brightest, the main lamp comes from; its colour is the sky's there. A drawn sky that doesn't light the scene needs lamps that agree with it.
>
> **Near, middle, far:** something soft and dark close to the lens, the subject, and haze that takes the far things' contrast away.
>
> **A face:** the lamp stands 45° from where the face looks, on the camera's side; put a small bright reflection in each eye.
>
> **Keep the many equal things quiet.** Two hundred plates of one brightness are noise. Let them differ in light and distance, let most of them lie in shade, and light the few that matter.
>
> **Look at it move:** a strip of every fourth frame through the fastest second and the last two. What jumps, stops dead or holds still is seen there and in no still.

And one worked example, a shot in some 80 lines with stops, a sky, haze, one lamp, a face and an end, in `examples/`, which all twelve looked into before they wrote a line.

## The twelve, one line each

| Film | What carries it | What I would change first |
|---|---|---|
| Fruit on a counter | days and nights sweep over things that ripen; real light through a window | the last two seconds: the camera has landed and nothing goes on |
| The giant virus | the plain is a creature; the small one as a silhouette in the light at the end | the first second is still; shafts cross what stands before them |
| Inside the piano | cold light runs along a string at each blow | after the chord three seconds of the same picture |
| The antibody | red to blue is understood without a word | burnt spots on the skin in front take the eye |
| Two black holes | the merger, and the Earth on the ripple | the grid's knots above the holes; the first four seconds repeat a turn |
| The dragon curve | the last burning image | from 5 to 6 s the figure is dull on dull; the light leaves too early |
| Two lanterns, engraved | a style held to the end | half as many lines in the sky; let the lanterns be the only warm thing sooner |
| A and all the letters | the rise over the lit field | four beige seconds; let the evening begin while the ox still turns |
| The rabbit and the clock | the sneeze, and what he wears afterwards | limbs and face without fur beside a furry back |
| Bear and whale | the cut to the sunset | the net crosses his face in the one moment they meet |
| The astronaut | the focus goes from her to the Moon | her face; after 3.5 s nothing happens |
| The statue | her skin comes off as plates | she isn't lit by her own sky; the plates all weigh the same; end on the people inside |

## For the next round

- **Pictures on a card** (`benchmark-evidence-audit` has it in its plan): six authors took soft shade out because a processor gave up.
- **Let them see it move.** None saw their film play, and what holds still too long is the one thing a still can't show.
- With the defaults above in one arm and not in the other, the same twelve subjects would tell what they are worth.

## Beside the judges' reading

`perf/c11/wide-1.md` names faces and bodies first, then too many things of equal weight, then a subject that can't be seen well. The second and third are light and air here: the fruit at night, the small dragon on an empty floor, the antibody among a hundred others are cured by the same sentences. What this page adds is what no author *asked* for, since each had made it by hand: the finish, the stops, the default light, the sky.

## How the trials were made

`src/wide_relight.py` runs an author's script unchanged and swaps its lamps (`RELIGHT=theirs|engine|<a set in wide_sets.json>`) or its finish (`FINISH=none|common`, the shader in `wide_common.slang`) before it is built; frames are twelve over the shot at 480 × 270, tree 4b3ac101a7 and the fiftieth as it landed, on an L4. The boat, the bear and the black holes were left out: their light is in their shaders. The antibody's cell and the letters' stone are tuned to their own lamps and suffer under any other. Two judges (Opus, one each) saw every pair as two rows of four frames, upper and lower by lot, in opposite order.
