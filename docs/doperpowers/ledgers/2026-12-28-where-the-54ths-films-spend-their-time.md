# Where the 54th's films spend their time

C12, session `incremental-animation`, 28 Dec 2026. Second measurement: the 54th landing's state 39fdf1a34e, with the price cap on materials' edges,
the volumes walked twice a shutter and the false jumps gone. "Before" is the state 4c0d7ae504 of the same morning. The 55th starts from this table.

**What was measured.** 1920x1080, a finished video's motion blur, an L4 with nothing else on it. `pld-frame-stages passes` times
each dispatch over seven frames at a place of the film, the first three left out; the tables hold the mean over the film's places.
`pld-frame-stages rate` draws 24 to 120 frames in a row as a film does: "a frame" and "card busy" are from there.
Encoding, building the package and compiling shaders are not in these figures.

## What to take from it

1. **Nine of the second round's twelve films still draw some or all of their frames as eight whole pictures**, each with its own light,
   because something is in the air (an author's `ShaderVolume`, `Haze`, `Halo`) or a cut moves through a solid. That is why this round is
   slower than the first, whose films measured here all take two views. Mathematics shows the size of it: 44 ms a frame in two views, 230 to 360 with the moving cut.
   All of its causes have a branch for the 55th (below).
2. **What the day's landing brought:** astronomy 2,783 → 580 ms, medicine of the first round 85 → 43, saddle 50 → 27, container_port 55 → 38, chemistry 568 → 447,
   buildings 188 → 133. Three things did it: a march that is five times as quick (`c12/n6-march-54`: astronomy, which is
   still walked eight times), volumes that time drives walked twice (chemistry: 174 → 43 ms), and the edges of authors' shaders asked by price. Drawn_and_strange didn't move.
3. **Fur and hair under soft lamps are the dearest thing left, with two views as with eight.** animals_and_people takes two views and still 1.3 to 1.6 s a frame, 1.2 s
   of it one pass family, `lamp_shares` (its rays to the lamps 730 ms, the rest of the penumbra 310); drawn_and_strange 2.3 of 5.1 s. The sky's openness on the same hair is next (250 ms, and 2.0 s).
   Going to two views gives drawn_and_strange a factor of about three; only fewer or cheaper rays from strands help further.
4. **life_and_the_body's 40 lamps** cost 340 ms for choosing and asking (`many_lamps`) beside eight pictures' light; history the same passes 71 ms.
5. **The card is the limit nearly everywhere** (82 to 99 % busy); buildings_and_cities of both rounds (68 to 82 %) and reading_room at one place (79 %) wait for the processor as well.
6. **To look at:** a few products made to be kept appear at the same price as the pass that made them, each once a frame (buildings' formula surfaces 4.8 and 4.8 ms, music's refitted structures 1.9 and 1.9,
   the texture of 1-language_and_letters 2.6 and 2.5). Either one dispatch is counted under two names or the work is done twice. Not settled.

## The films

"Pictures": 2 = two views and a look-up; 8 = eight whole pictures. First round: `1-`. "The same before": 4c0d7ae504, mostly at the same places (1-buildings at one place of two, 1-music over three). `kirchhoff` (2D, 1 to 4 ms a frame) wasn't measured again; `1-before_play` has no package here.

| film | places | pictures | a frame, ms | card busy | sum of its passes, ms | the same before | dearest parts, ms |
|---|---|---|---:|---|---:|---:|---|
| drawn_and_strange | 240 | 8 | 4966 | 99 % | 5081 | 5,060 | lamps' shares (soft shadows) 2340, sky and fill's openness 2011, package shaders' materials 512 |
| animals_and_people | 60, 240, 420 | 2 | 1253 to 1557 | 99 % | 1550 | – | lamps' shares (soft shadows) 1184, sky and fill's openness 254, mirrored light 42 |
| life_and_the_body | 60, 240, 420 | 8 | 551 to 1533 | 98 % | 1045 | – | lamps' shares (soft shadows) 538, sky and fill's openness 210, surfaces lit (lit3d) 89 |
| astronomy | 240 | 8 | 579 | 99 % | 580 | 2,783 | authors' air (ShaderVolume) 512, package shaders' materials 29, authors' textures, fields, effects 24 |
| chemistry | 60, 240, 420 | 8 | 275 to 707 | 97 % | 447 | 568 | mirrored light 188, lamps' shares (soft shadows) 86, sky and fill's openness 54 |
| history | 60, 240, 420 | 8 | 235 to 380 | 96 % | 285 | – | lamps' shares (soft shadows) 101, surfaces lit (lit3d) 86, surfaces found, view 39 |
| mathematics_in_space | 60, 240, 420 | 8, 420: 2 | 44 to 356 | 97 % | 228 | 218 | lamps' shares (soft shadows) 84, mirrored light 79, sky and fill's openness 24 |
| 1-drawn_and_strange | 240 | 2 | 178 | 95 % | 189 | 188 | sky and fill's openness 109, lamps' shares (soft shadows) 35, surfaces found, view 11 |
| buildings_and_cities | 60, 240, 420 | 2, 420: 8 | 103 to 286 | 74 % | 133 | 188 | lamps' shares (soft shadows) 40, light handed to later frames 17, authors' textures, fields, effects 15 |
| music | 60, 240, 420 | 8 | 86 to 104 | 90 % | 98 | – | package shaders' materials 18, sky and fill's openness 17, surfaces lit (lit3d) 16 |
| 1-life_and_the_body | 240 | 2 | 92 | 94 % | 94 | 110 | sky and fill's openness 35, mirrored light 24, package shaders' materials 10 |
| 1-music | 240 | 2 | 85 | 91 % | 81 | 88 | mirrored light 38, sky and fill's openness 13, lamps' shares (soft shadows) 7 |
| medicine | 60, 240, 420 | 8 | 73 to 88 | 98 % | 76 | – | surfaces found, view 29, authors' air (ShaderVolume) 19, surfaces lit (lit3d) 17 |
| after_rain | 300, 1200, 2100 | 2 | 62 to 68 | 95 % | 67 | 78 | mirrored light 38, package shaders' materials 8, sky and fill's openness 7 |
| hub_gear | 500, 1500, 2800 | 2 | 61 to 67 | 94 % | 66 | 63 | mirrored light 34, lamps' shares (soft shadows) 10, sky and fill's openness 5 |
| language_and_letters | 60, 240, 420 | 2 | 59 to 81 | 90 % | 52 | 66 | package shaders' materials 17, mirrored light 10, surfaces found, view 9 |
| before_play | 1400 | 2 | 54 | 82 % | 50 | 53 | mirrored light 11, lamps' shares (soft shadows) 10, package shaders' materials 9 |
| 1-food | 240 | 2 | 54 | 93 % | 48 | – | mirrored light 17, authors' textures, fields, effects 8, lamps' shares (soft shadows) 7 |
| reading_room | 400, 1500, 2700 | 2 | 35 to 67 | 83 % | 47 | 48 | lamps' shares (soft shadows) 13, mirrored light 12, sky and fill's openness 6 |
| 1-language_and_letters | 240 | 2 | 48 | 93 % | 46 | – | package shaders' materials 30, authors' textures, fields, effects 3, surfaces lit (lit3d) 3 |
| 1-medicine | 240 | 2 | 49 | 92 % | 43 | 85 | surfaces found, view 11, sky and fill's openness 9, mirrored light 5 |
| food | 60, 240, 420 | 2 | 38 to 46 | 94 % | 43 | – | mirrored light 14, package shaders' materials 7, authors' textures, fields, effects 6 |
| container_port | 400, 1700, 3200 | 2 | 39 to 51 | 88 % | 38 | 55 | mirrored light 12, package shaders' materials 6, lamps' shares (soft shadows) 6 |
| 1-buildings_and_cities | 60, 240 | 2 | 21 to 28 | 74 % | 29 | 32 | sky and fill's openness 4, light handed to later frames 4, mirrored light 3 |
| saddle | 400, 1500, 2700 | 2 | 25 to 29 | 86 % | 27 | 50 | package shaders' materials 7, surfaces found, view 4, mirrored light 4 |
| down_landscape | 500, 1700 | 2 | 19 to 20 | 87 % | 19 | – | surfaces found, view 4, package shaders' materials 3, surfaces lit (lit3d) 3 |

## By part, ms of the card a frame

**Second round of films by authors**

| | drawn_and_strange | animals_and_people | life_and_the_body | astronomy | chemistry | history |
|---|---:|---:|---:|---:|---:|---:|
| all | 5081.2 | 1550.5 | 1044.6 | 580.3 | 446.6 | 285.1 |
| light handed to later frames | 7.5 | 7.5 | 10.9 | 0.0 | 5.0 | 0.1 |
| mirrored light | 42.0 | 41.6 | 47.8 | 0.0 | 188.0 | 0.0 |
| lamps' shares (soft shadows) | 2340.5 | 1184.0 | 538.2 | 0.0 | 85.7 | 100.6 |
| light kept at keys | 23.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| sky and fill's openness | 2010.8 | 253.9 | 210.5 | 0.0 | 54.1 | 0.0 |
| authors' air (ShaderVolume) | 0.0 | 0.0 | 84.7 | 512.3 | 42.7 | 12.4 |
| authors' textures, fields, effects | 0.0 | 0.3 | 0.0 | 23.8 | 0.5 | 13.5 |
| package shaders' materials | 511.9 | 11.0 | 2.8 | 28.7 | 6.0 | 27.1 |
| surfaces lit (lit3d) | 30.9 | 7.5 | 89.3 | 11.4 | 52.0 | 86.2 |
| surfaces found, view | 82.9 | 15.7 | 53.6 | 2.6 | 7.7 | 38.6 |
| blur's look-up | 0.0 | 12.3 | 0.0 | 0.0 | 0.0 | 0.0 |
| glow, finish, out | 1.1 | 1.3 | 0.8 | 0.6 | 0.7 | 0.8 |
| things' copies, rows, structures | 27.1 | 15.4 | 4.4 | 0.0 | 3.1 | 3.3 |
| else | 3.5 | 0.0 | 1.7 | 0.9 | 1.1 | 2.4 |

| | mathematics_in_space | buildings_and_cities | music | medicine | language_and_letters | food |
|---|---:|---:|---:|---:|---:|---:|
| all | 228.2 | 133.4 | 97.9 | 76.1 | 52.1 | 42.9 |
| light handed to later frames | 1.6 | 16.8 | 5.6 | 0.0 | 0.3 | 1.2 |
| mirrored light | 78.6 | 13.6 | 13.4 | 0.0 | 10.4 | 14.4 |
| lamps' shares (soft shadows) | 84.4 | 40.0 | 7.0 | 0.0 | 4.9 | 4.2 |
| sky and fill's openness | 23.6 | 11.5 | 17.3 | 0.0 | 4.6 | 2.6 |
| authors' air (ShaderVolume) | 0.0 | 0.0 | 0.0 | 18.6 | 0.0 | 0.0 |
| authors' textures, fields, effects | 0.0 | 14.9 | 0.6 | 0.4 | 0.9 | 5.8 |
| package shaders' materials | 17.0 | 14.7 | 17.7 | 8.9 | 16.8 | 6.9 |
| surfaces lit (lit3d) | 12.2 | 6.6 | 16.0 | 16.9 | 2.6 | 3.5 |
| surfaces found, view | 7.9 | 10.5 | 15.6 | 29.0 | 8.8 | 2.7 |
| blur's look-up | 0.2 | 2.9 | 0.0 | 0.0 | 1.2 | 0.9 |
| glow, finish, out | 0.6 | 0.7 | 0.7 | 0.7 | 0.8 | 0.6 |
| things' copies, rows, structures | 1.1 | 0.7 | 3.2 | 0.1 | 0.6 | 0.1 |
| else | 0.8 | 0.4 | 1.0 | 1.6 | 0.0 | 0.0 |

**First round**

| | 1-drawn_and_strange | 1-life_and_the_body | 1-music | 1-food | 1-language_and_letters | 1-medicine | 1-buildings_and_cities |
|---|---:|---:|---:|---:|---:|---:|---:|
| all | 188.9 | 94.2 | 81.1 | 48.3 | 45.7 | 43.0 | 28.9 |
| light handed to later frames | 2.3 | 0.3 | 1.2 | 0.2 | 2.7 | 0.4 | 4.1 |
| mirrored light | 6.4 | 23.6 | 37.7 | 17.4 | 2.2 | 5.2 | 3.5 |
| lamps' shares (soft shadows) | 35.1 | 5.3 | 7.4 | 6.9 | 1.1 | 3.5 | 3.0 |
| light kept at keys | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 3.1 |
| sky and fill's openness | 109.4 | 34.6 | 12.8 | 4.8 | 1.1 | 8.7 | 4.2 |
| authors' textures, fields, effects | 0.7 | 2.3 | 2.8 | 7.5 | 3.0 | 2.7 | 0.2 |
| package shaders' materials | 3.2 | 10.4 | 4.7 | 4.5 | 30.1 | 4.6 | 3.1 |
| surfaces lit (lit3d) | 7.9 | 6.5 | 6.1 | 2.9 | 2.9 | 3.0 | 2.5 |
| surfaces found, view | 11.4 | 7.9 | 5.3 | 2.8 | 1.5 | 10.6 | 3.3 |
| blur's look-up | 8.8 | 2.6 | 2.3 | 0.8 | 0.8 | 3.6 | 1.2 |
| glow, finish, out | 0.2 | 0.2 | 0.2 | 0.1 | 0.2 | 0.2 | 0.1 |
| things' copies, rows, structures | 3.6 | 0.5 | 0.6 | 0.3 | 0.2 | 0.6 | 0.5 |

**Films of the lamps' set**

| | after_rain | hub_gear | before_play | reading_room | container_port | saddle | down_landscape |
|---|---:|---:|---:|---:|---:|---:|---:|
| all | 67.3 | 65.7 | 49.8 | 46.7 | 38.1 | 26.8 | 18.8 |
| light handed to later frames | 0.1 | 1.6 | 0.8 | 0.7 | 0.2 | 0.2 | 0.1 |
| mirrored light | 38.2 | 34.4 | 11.3 | 12.3 | 12.4 | 3.6 | 2.7 |
| lamps' shares (soft shadows) | 4.5 | 9.7 | 9.9 | 13.2 | 5.9 | 1.3 | 2.5 |
| sky and fill's openness | 6.8 | 5.1 | 5.8 | 6.1 | 4.6 | 2.3 | 2.1 |
| authors' textures, fields, effects | 0.2 | 0.0 | 0.6 | 1.0 | 0.3 | 0.2 | 0.4 |
| package shaders' materials | 7.6 | 0.0 | 8.6 | 2.8 | 6.2 | 6.8 | 3.4 |
| surfaces lit (lit3d) | 4.0 | 4.3 | 4.5 | 3.4 | 4.6 | 3.2 | 2.8 |
| surfaces found, view | 3.4 | 2.7 | 4.4 | 3.8 | 2.2 | 4.0 | 3.6 |
| blur's look-up | 2.4 | 3.7 | 2.8 | 2.4 | 1.1 | 2.1 | 1.0 |
| glow, finish, out | 0.2 | 0.9 | 0.2 | 0.1 | 0.2 | 0.1 | 0.1 |
| 2D cover, cards, lines | 0.0 | 2.9 | 0.0 | 0.0 | 0.0 | 2.6 | 0.0 |
| things' copies, rows, structures | 0.1 | 0.4 | 0.9 | 1.0 | 0.4 | 0.3 | 0.1 |

## Who is on what

| part | who | when |
|---|---|---|
| air under blur (eight pictures) | C12-densities `c12/air-blur-54`; lines with air incremental-animation `c12/air-lines` | 55th |
| a moving cut under blur (eight pictures) | incremental-animation `c12/moving-cuts` | 55th |
| the film's report names the cause and the thing | incremental-animation `c12/why-steps` (holds `c12/moving-cuts`) | 55th |
| a shared walk for volumes that say nothing of their places (astronomy's eight) | C12-package-shaders | 55th |
| authors' shaders that answer light (hair, skin) | incremental-animation `c12/lit-shaders` | 55th |
| the sky's openness | render-delivery `c12/n4-rays-lent` | 55th |
| soft shadows on fur and hair | 3d-light, after the sky's openness by the same way | open |
| 40 lamps' choice | 3d-light | open |
| mirrored light: own rays instead of the neighbour frames | measured, dearer on hub_gear by 16 to 38 ms; the neighbours stay | open |
| one view instead of two | Palladion-advisor's `c12/one-view-54` | 55th |

## Every pass over 1 ms

"Runs a frame" counts how many times a pass did something; "kept:" names what was made to be kept for later frames.

**1-buildings_and_cities** (two views, two views; sum 28.9 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| kept: key_light.key_light.own | 3.0 | 0.1 |
| key_light.key_light.own | 2.4 | 0.1 |
| lit3d.materials.wide.resolve | 2.1 | 3.0 |
| materials.wide.materials | 1.6 | 4.0 |
| surfaces.wide.opaque | 1.4 | 3.0 |
| sky_mirror.mirror.spread | 1.3 | 3.0 |
| all others | 17.1 | |

**1-drawn_and_strange** (two views; sum 188.9 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| sky_light.sky_light.own | 42.9 | 3.0 |
| sky_now.sky_now.own | 31.8 | 2.0 |
| sky_light.sky_light.ask | 17.4 | 3.0 |
| lamp_shares.shadows.own | 15.1 | 2.0 |
| lamp_shares.shadows.rest | 10.2 | 2.0 |
| sky_now.sky_now.ask | 5.8 | 2.0 |
| surfaces.wide.opaque | 5.4 | 3.0 |
| lit3d.materials.wide.resolve left | 5.1 | 3.0 |
| lamp_shares.shadows.first | 4.5 | 2.0 |
| surfaces.wide.surfaces left | 2.8 | 3.0 |
| lit3d.materials.wide.resolve | 2.8 | 3.0 |
| sky_mirror.mirror.spread | 2.5 | 3.0 |
| scene_rays.scene_rays.build | 2.3 | 2.0 |
| shutter.lookup.shutter.shapes.under | 2.2 | 1.0 |
| shutter.need.shutter.shapes0 | 2.1 | 1.0 |
| shutter.motion.shutter.shapes1 | 2.1 | 1.0 |
| sky_light.sky_light.alone | 1.9 | 3.0 |
| sky_light.sky_light.missing | 1.8 | 3.0 |
| lamp_shares.from_first.shadows.own | 1.7 | 1.0 |
| materials.wide.where answers bend | 1.4 | 4.0 |
| sky_light.sky_light.down | 1.4 | 3.0 |
| sky_light.sky_light.across | 1.3 | 3.0 |
| lamp_shares.shadows.alone | 1.2 | 2.0 |
| kept: scene_rays.scene_rays.build | 1.1 | 1.0 |
| surfaces.under.wide.opaque | 1.1 | 1.0 |
| lamp_shares.from_first.shadows.from_first | 1.0 | 1.0 |
| surfaces.wide.formula tiles | 1.0 | 3.0 |
| all others | 18.9 | |

**1-food** (two views; sum 48.3 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| package.filter.package.filter | 7.3 | 1.0 |
| mirror_record.mirror.first | 3.1 | 1.0 |
| sky_mirror.mirror.spread | 2.9 | 3.0 |
| materials.wide.materials | 2.6 | 3.8 |
| lit3d.materials.wide.resolve | 2.5 | 3.0 |
| lamp_shares.shadows.rest | 2.4 | 2.0 |
| sky_mirror.mirror.find | 2.2 | 3.0 |
| mirror_rays.mirror.first | 1.8 | 1.0 |
| lamp_shares.shadows.first | 1.7 | 2.0 |
| sky_mirror.mirror.over | 1.3 | 3.0 |
| sky_mirror.mirror.over2 | 1.2 | 2.5 |
| sky_mirror.mirror.over4 | 1.1 | 2.5 |
| surfaces.wide.opaque | 1.1 | 2.8 |
| mirror_record.mirror.share | 1.1 | 1.0 |
| materials.wide.where answers bend | 1.0 | 3.8 |
| all others | 14.8 | |

**1-language_and_letters** (two views; sum 45.7 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials | 29.2 | 4.0 |
| lit3d.materials.wide.resolve | 2.9 | 3.0 |
| package.texel.half4.package.texel.half4 | 2.6 | 1.0 |
| kept: package.texel.half4.package.texel.half4 | 2.5 | 1.0 |
| all others | 8.4 | |

**1-life_and_the_body** (two views; sum 94.2 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| sky_light.sky_light.own | 12.9 | 3.0 |
| sky_mirror.mirror.own | 9.5 | 3.0 |
| sky_now.sky_now.own | 7.6 | 2.0 |
| materials.wide.materials' edges | 5.8 | 4.0 |
| sky_light.sky_light.ask | 4.6 | 3.0 |
| sky_mirror.mirror.spread | 4.4 | 3.0 |
| surfaces.wide.opaque | 4.2 | 3.0 |
| lit3d.materials.wide.resolve left | 3.6 | 3.0 |
| lit3d.materials.wide.resolve | 2.9 | 3.0 |
| materials.wide.where answers bend | 2.3 | 4.0 |
| surfaces.wide.surfaces left | 1.9 | 3.0 |
| sky_mirror.mirror.find | 1.8 | 3.0 |
| mirror_rays.mirror.first | 1.8 | 1.0 |
| materials.wide.materials | 1.7 | 4.0 |
| package.effect.package.effect | 1.7 | 2.0 |
| lamp_shares.shadows.first | 1.7 | 2.0 |
| sky_now.sky_now.ask | 1.6 | 2.0 |
| mirror_record.mirror.first | 1.5 | 1.0 |
| sky_light.sky_light.missing | 1.5 | 3.0 |
| sky_mirror.mirror.join | 1.2 | 2.5 |
| sky_light.sky_light.alone | 1.2 | 3.0 |
| surfaces.under.wide.opaque | 1.1 | 1.0 |
| shutter.lookup.shutter.picture | 1.0 | 1.0 |
| all others | 16.9 | |

**1-medicine** (two views; sum 43.0 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| surfaces.wide.opaque | 5.2 | 3.0 |
| materials.wide.materials | 2.7 | 4.0 |
| lit3d.materials.wide.resolve | 2.3 | 3.0 |
| surfaces.wide.surfaces left | 1.9 | 3.0 |
| sky_mirror.mirror.spread | 1.8 | 3.0 |
| surfaces.under.wide.opaque | 1.7 | 1.0 |
| sky_now.sky_now.own | 1.2 | 2.0 |
| lamp_shares.shadows.first | 1.2 | 2.0 |
| sky_mirror.mirror.find | 1.2 | 3.0 |
| materials.wide.where answers bend | 1.1 | 4.0 |
| sky_light.sky_light.left | 1.1 | 3.0 |
| all others | 21.6 | |

**1-music** (two views; sum 81.1 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| sky_mirror.mirror.own | 11.8 | 3.0 |
| sky_mirror.mirror.spread | 4.8 | 3.0 |
| sky_mirror.mirror.join | 4.3 | 2.8 |
| lit3d.materials.wide.resolve | 4.1 | 3.0 |
| mirror_rays.mirror.first | 3.4 | 1.0 |
| sky_mirror.mirror.find | 3.3 | 3.0 |
| mirror_record.mirror.first | 2.4 | 1.0 |
| lit3d.materials.wide.resolve left | 2.0 | 3.0 |
| sky_light.sky_light.ask | 1.9 | 3.0 |
| surfaces.wide.opaque | 1.8 | 3.0 |
| lamp_shares.shadows.rest | 1.8 | 2.0 |
| lamp_shares.shadows.first | 1.7 | 2.0 |
| lamp_shares.shadows.own | 1.6 | 2.0 |
| materials.wide.materials | 1.6 | 4.0 |
| sky_light.sky_light.own | 1.6 | 3.0 |
| materials.wide.where answers bend | 1.6 | 4.0 |
| sky_light.sky_light.missing | 1.5 | 3.0 |
| sky_mirror.mirror.over | 1.4 | 3.0 |
| shutter.lookup.shutter.picture | 1.3 | 1.0 |
| sky_mirror.mirror.over2 | 1.3 | 2.8 |
| surfaces.wide.surfaces left | 1.2 | 3.0 |
| sky_mirror.mirror.over4 | 1.2 | 2.2 |
| sky_light.sky_light.left | 1.1 | 3.0 |
| sky_mirror.mirror.over8 | 1.0 | 2.5 |
| all others | 21.5 | |

**animals_and_people** (two views, two views, two views; sum 1550.5 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lamp_shares.shadows.own | 728.4 | 2.0 |
| lamp_shares.shadows.rest | 308.2 | 2.0 |
| lamp_shares.shadows.first | 117.1 | 2.0 |
| sky_now.sky_now.own | 115.2 | 2.0 |
| sky_light.sky_light.own | 72.7 | 3.0 |
| sky_light.sky_light.ask | 41.0 | 3.0 |
| lamp_shares.from_first.shadows.own | 25.3 | 1.0 |
| sky_mirror.mirror.own | 23.1 | 3.0 |
| sky_now.sky_now.ask | 13.1 | 2.0 |
| scene_rays.scene_rays.build | 12.4 | 2.2 |
| surfaces.wide.opaque | 7.8 | 3.0 |
| lit3d.materials.wide.resolve left | 4.9 | 3.0 |
| mirror_record.mirror.first | 4.9 | 1.0 |
| kept: scene_rays.scene_rays.build | 4.8 | 1.0 |
| materials.wide.where answers bend | 4.7 | 4.0 |
| materials.wide.materials | 4.2 | 4.0 |
| mirror_rays.mirror.first | 4.0 | 1.0 |
| sky_mirror.mirror.spread | 3.8 | 3.0 |
| surfaces.wide.surfaces left | 3.6 | 3.0 |
| shutter.lookup.shutter.shapes.under | 3.6 | 1.0 |
| shutter.motion.shutter.shapes1 | 3.3 | 1.0 |
| shutter.need.shutter.shapes0 | 3.2 | 1.0 |
| lit3d.materials.wide.resolve | 2.6 | 3.0 |
| sky_light.sky_light.missing | 2.3 | 3.0 |
| lamp_shares.shadows.alone | 2.0 | 2.0 |
| sky_mirror.mirror.find | 1.7 | 3.0 |
| surfaces.under.wide.opaque | 1.4 | 1.0 |
| sky_light.sky_light.alone | 1.4 | 3.0 |
| sky_light.sky_light.across | 1.3 | 2.2 |
| sky_light.sky_light.down | 1.3 | 2.4 |
| lamp_shares.from_first.shadows.from_first | 1.2 | 1.0 |
| scene_rays.scene_rays.place | 1.2 | 2.2 |
| surfaces.wide.formula tiles | 1.1 | 3.0 |
| materials.wide.find materials | 1.1 | 4.0 |
| sky_light.sky_light.settle | 1.0 | 3.0 |
| lamp_shares.shadows.across | 1.0 | 2.0 |
| all others | 20.5 | |

**astronomy** (whole pictures; sum 580.3 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| space.what a shader draws in space | 512.3 | 8.0 |
| materials.materials | 27.0 | 8.0 |
| package.texel.half4.package.texel.half4 | 23.8 | 3.0 |
| lit3d.materials.resolve | 11.4 | 8.0 |
| surfaces.surfaces | 1.2 | 8.0 |
| materials.where answers bend | 1.1 | 8.0 |
| all others | 3.5 | |

**buildings_and_cities** (two views, whole pictures, two views; sum 133.4 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| many_lamps.many_lamps.rest | 16.6 | 4.7 |
| many_lamps.many_lamps.own | 9.4 | 4.7 |
| many_lamps.many_lamps.sort | 5.5 | 4.7 |
| materials.wide.materials | 5.0 | 2.7 |
| expr_surface.expr.evaluate | 4.8 | 1.0 |
| kept: expr_surface.expr.evaluate | 4.8 | 1.0 |
| materials.materials | 4.3 | 3.0 |
| many_lamps.many_lamps.alone | 4.2 | 4.2 |
| surfaces.opaque | 3.9 | 2.8 |
| sky_mirror.mirror.spread | 3.2 | 4.7 |
| surfaces.wide.opaque | 2.8 | 2.0 |
| lit3d.materials.resolve left | 2.5 | 2.7 |
| lit3d.materials.resolve | 2.5 | 2.7 |
| mirror_rays.mirror.first | 2.4 | 3.0 |
| sky_mirror.mirror.find | 2.3 | 4.7 |
| materials.materials' edges | 2.0 | 3.0 |
| kept: key_light.key_light.own | 1.8 | 0.1 |
| sky_now.sky_now.own | 1.7 | 4.0 |
| sky_light.sky_light.own | 1.4 | 4.7 |
| package.texel.half4.package.texel.half4.6 | 1.3 | 40.9 |
| package.texel.half4.package.texel.half4.5 | 1.2 | 40.9 |
| surfaces.surfaces left | 1.2 | 2.8 |
| many_lamps.many_lamps.need | 1.2 | 4.7 |
| package.texel.half4.package.texel.half4.1 | 1.2 | 40.9 |
| sky_now.sky_now.ask | 1.2 | 4.0 |
| sky_light.sky_light.ask | 1.2 | 4.7 |
| kept: package.texel.half4.package.texel.half4.6 | 1.1 | 39.6 |
| package.texel.half4.package.texel.half4.3 | 1.1 | 40.9 |
| many_lamps.many_lamps.down | 1.1 | 4.7 |
| kept: package.texel.half4.package.texel.half4.5 | 1.1 | 39.6 |
| package.texel.half4.package.texel.half4.2 | 1.1 | 40.9 |
| package.texel.half4.package.texel.half4.4 | 1.0 | 40.9 |
| kept: package.texel.half4.package.texel.half4.1 | 1.0 | 39.6 |
| many_lamps.many_lamps.across | 1.0 | 4.2 |
| surfaces.under.wide.opaque | 1.0 | 0.7 |
| materials.wide.materials' edges | 1.0 | 2.7 |
| lit3d.materials.wide.resolve | 1.0 | 2.0 |
| all others | 32.5 | |

**chemistry** (whole pictures, whole pictures, whole pictures; sum 446.6 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| sky_mirror.mirror.own | 82.0 | 8.0 |
| lit3d.materials.resolve | 51.9 | 8.0 |
| space.what a shader draws in space | 42.7 | 6.0 |
| sky_mirror.mirror.join | 35.2 | 8.0 |
| lamp_shares.shadows.own | 31.0 | 21.3 |
| mirror_rays.mirror.own | 29.0 | 7.0 |
| lamp_shares.shadows.rest | 19.2 | 21.3 |
| lamp_shares.shadows.first | 14.8 | 21.3 |
| sky_now.sky_now.own | 14.7 | 8.0 |
| mirror_rays.mirror.first | 14.1 | 7.0 |
| sky_light.sky_light.own | 11.4 | 8.0 |
| sky_mirror.mirror.spread | 8.1 | 8.0 |
| lamp_shares.shadows.alone | 7.8 | 21.3 |
| lamp_shares.shadows.across | 6.8 | 21.3 |
| sky_now.sky_now.ask | 6.3 | 8.0 |
| mirror_record.mirror.own | 6.1 | 2.3 |
| lamp_shares.shadows.down | 5.7 | 21.3 |
| sky_light.sky_light.ask | 5.6 | 8.0 |
| surfaces.opaque | 4.1 | 7.6 |
| sky_mirror.mirror.find | 3.9 | 8.0 |
| mirror_record.mirror.first | 3.4 | 2.3 |
| materials.materials | 3.0 | 8.8 |
| scene_rays.scene_rays.build | 2.4 | 2.2 |
| kept: scene_rays.scene_rays.build | 2.2 | 2.0 |
| surfaces.surfaces left | 2.1 | 7.6 |
| sky_now.sky_now.alone | 1.7 | 8.0 |
| sky_light.sky_light.alone | 1.7 | 8.0 |
| materials.where answers bend | 1.6 | 8.8 |
| sky_light.sky_light.missing | 1.6 | 8.0 |
| sky_now.sky_now.across | 1.5 | 8.0 |
| sky_now.sky_now.down | 1.5 | 8.0 |
| surfaces.surfaces | 1.4 | 7.6 |
| sky_light.sky_light.apart | 1.4 | 8.0 |
| sky_now.sky_now.settle | 1.4 | 8.0 |
| mirror_rays.mirror.share | 1.4 | 7.0 |
| materials.find materials | 1.2 | 8.8 |
| sky_light.sky_light.knots | 1.1 | 8.0 |
| sky_light.sky_light.left | 1.1 | 8.0 |
| composite.compose.0 | 1.1 | 1.0 |
| all others | 13.7 | |

**drawn_and_strange** (whole pictures; sum 5081.2 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lamp_shares.shadows.own | 1524.0 | 8.8 |
| sky_now.sky_now.own | 852.0 | 8.8 |
| sky_light.sky_light.own | 734.9 | 8.8 |
| lamp_shares.shadows.rest | 521.4 | 8.8 |
| materials.lit.their light at edges | 330.2 | 8.8 |
| lamp_shares.shadows.first | 246.0 | 8.8 |
| sky_light.sky_light.ask | 208.5 | 8.8 |
| sky_now.sky_now.ask | 115.4 | 8.8 |
| surfaces.opaque | 63.1 | 8.0 |
| materials.lit.painted surfaces' light | 57.7 | 8.8 |
| materials.lit.materials' edges | 54.4 | 8.8 |
| lit3d.materials.resolve | 30.8 | 8.0 |
| materials.lit.find materials | 26.5 | 8.8 |
| scene_rays.scene_rays.build | 23.0 | 3.8 |
| materials.lit.where answers bend | 22.1 | 8.8 |
| lamp_shares.shadows.alone | 20.5 | 8.8 |
| key_light.key_light.own | 20.4 | 0.2 |
| materials.lit.materials | 19.4 | 8.8 |
| lamp_shares.shadows.across | 15.6 | 8.8 |
| sky_light.sky_light.alone | 13.7 | 8.8 |
| sky_light.sky_light.across | 13.3 | 8.8 |
| sky_light.sky_light.down | 13.1 | 8.8 |
| surfaces.surfaces left | 13.0 | 8.0 |
| lamp_shares.shadows.down | 12.8 | 8.8 |
| sky_light.sky_light.missing | 11.9 | 8.8 |
| sky_mirror.mirror.spread | 11.8 | 8.0 |
| sky_now.sky_now.alone | 9.2 | 8.8 |
| sky_now.sky_now.across | 8.5 | 8.8 |
| sky_now.sky_now.down | 8.5 | 8.8 |
| mirror_rays.mirror.first | 8.2 | 7.0 |
| sky_light.sky_light.settle | 8.0 | 8.8 |
| sky_mirror.mirror.own | 5.9 | 8.0 |
| sky_now.sky_now.settle | 5.5 | 8.8 |
| sky_mirror.mirror.find | 4.4 | 8.0 |
| kept: surfaces.opaque | 4.4 | 0.8 |
| mirror_record.mirror.first | 3.8 | 4.0 |
| mirror_rays.mirror.own | 3.6 | 7.0 |
| composite.compose.0 | 3.5 | 1.0 |
| surfaces.formula tiles | 3.5 | 8.0 |
| sky_now.sky_now.near | 3.2 | 8.8 |
| scene_rays.scene_rays.place | 2.4 | 3.8 |
| mirror_record.mirror.own | 2.1 | 4.0 |
| sky_light.sky_light.knots | 2.1 | 8.8 |
| sky_light.sky_light.apart | 2.0 | 8.8 |
| surfaces.surfaces | 2.0 | 8.0 |
| materials.lit.copies' materials | 1.6 | 8.8 |
| key_light.key_light.ask | 1.3 | 0.2 |
| kept: surfaces.surfaces left | 1.1 | 0.8 |
| all others | 11.0 | |

**food** (two views, two views, two views; sum 42.9 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials | 5.4 | 4.0 |
| package.filter.package.filter.1 | 3.5 | 1.0 |
| lit3d.materials.wide.resolve | 3.1 | 3.0 |
| mirror_record.mirror.first | 3.0 | 1.0 |
| sky_mirror.mirror.spread | 2.4 | 3.0 |
| package.filter.package.filter.0 | 2.0 | 1.0 |
| lamp_shares.shadows.first | 1.9 | 2.0 |
| sky_mirror.mirror.find | 1.8 | 3.0 |
| surfaces.wide.opaque | 1.2 | 3.0 |
| sky_mirror.mirror.over | 1.0 | 3.0 |
| mirror_rays.mirror.first | 1.0 | 1.0 |
| all others | 16.8 | |

**history** (whole pictures, whole pictures, whole pictures; sum 285.1 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lit3d.materials.resolve | 84.3 | 8.0 |
| many_lamps.many_lamps.rest | 31.3 | 10.7 |
| surfaces.drawn.opaque | 28.5 | 8.0 |
| materials.materials | 25.5 | 8.0 |
| many_lamps.many_lamps.own | 18.3 | 10.7 |
| many_lamps.many_lamps.sort | 12.6 | 10.7 |
| space.what a shader draws in space | 12.4 | 2.0 |
| many_lamps.many_lamps.alone | 8.7 | 7.3 |
| lamp_shares.shadows.own | 6.8 | 10.7 |
| surfaces.drawn.surfaces left | 5.8 | 8.0 |
| lamp_shares.shadows.rest | 4.4 | 10.7 |
| expr_surface.expr.evaluate | 4.1 | 1.0 |
| lamp_shares.shadows.first | 4.1 | 10.7 |
| many_lamps.many_lamps.across | 2.3 | 7.5 |
| lamp_shares.shadows.alone | 2.1 | 10.7 |
| many_lamps.many_lamps.need | 2.1 | 10.7 |
| many_lamps.many_lamps.down | 2.1 | 7.7 |
| many_lamps.many_lamps.plain | 1.8 | 10.7 |
| posed_rays.posed_rays.refit | 1.8 | 10.0 |
| surfaces.drawn.surfaces | 1.6 | 8.0 |
| composite.compose.0 | 1.5 | 1.0 |
| materials.find materials | 1.5 | 8.0 |
| lit3d.materials.build | 1.4 | 8.0 |
| surfaces.drawn.formula tiles | 1.4 | 8.0 |
| lamp_shares.shadows.across | 1.2 | 10.7 |
| package.texel.half4.package.texel.half4.6 | 1.2 | 40.3 |
| package.texel.half4.package.texel.half4.1 | 1.1 | 40.3 |
| package.texel.half4.package.texel.half4.5 | 1.1 | 40.3 |
| package.texel.half4.package.texel.half4.3 | 1.1 | 40.3 |
| package.texel.half4.package.texel.half4.2 | 1.0 | 40.3 |
| all others | 12.0 | |

**language_and_letters** (two views, two views, two views; sum 52.1 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials | 15.8 | 4.0 |
| surfaces.wide.opaque | 3.6 | 3.0 |
| surfaces.wide.surfaces left | 2.6 | 3.0 |
| sky_mirror.mirror.spread | 2.4 | 3.0 |
| lit3d.materials.wide.resolve | 2.3 | 3.0 |
| sky_mirror.mirror.find | 1.9 | 3.0 |
| lamp_shares.shadows.first | 1.3 | 2.7 |
| lamp_shares.shadows.own | 1.1 | 2.7 |
| surfaces.under.wide.opaque | 1.0 | 1.0 |
| lamp_shares.shadows.rest | 1.0 | 2.7 |
| all others | 18.9 | |

**life_and_the_body** (whole pictures, whole pictures, whole pictures; sum 1044.6 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| many_lamps.many_lamps.rest | 187.7 | 2.7 |
| many_lamps.many_lamps.own | 154.2 | 2.7 |
| lamp_shares.shadows.own | 104.8 | 10.7 |
| lit3d.materials.resolve | 89.3 | 8.0 |
| sky_now.sky_now.own | 89.3 | 8.0 |
| space.what a shader draws in space | 84.7 | 4.0 |
| sky_light.sky_light.own | 62.2 | 8.0 |
| surfaces.opaque | 49.0 | 8.0 |
| lamp_shares.shadows.rest | 39.9 | 10.7 |
| sky_light.sky_light.ask | 24.0 | 8.0 |
| lamp_shares.shadows.first | 21.8 | 10.7 |
| sky_now.sky_now.ask | 15.5 | 8.0 |
| mirror_rays.mirror.first | 11.7 | 7.0 |
| sky_mirror.mirror.spread | 11.0 | 8.0 |
| sky_mirror.mirror.own | 8.3 | 8.0 |
| many_lamps.many_lamps.sort | 7.5 | 2.7 |
| many_lamps.many_lamps.alone | 7.3 | 2.7 |
| kept: surfaces.opaque | 5.5 | 1.0 |
| lamp_shares.shadows.alone | 4.7 | 10.7 |
| sky_mirror.mirror.find | 4.4 | 8.0 |
| surfaces.surfaces left | 3.6 | 8.0 |
| scene_rays.scene_rays.build | 3.2 | 3.0 |
| sky_light.sky_light.missing | 3.0 | 8.0 |
| mirror_rays.mirror.own | 2.8 | 7.0 |
| sky_light.sky_light.alone | 2.8 | 8.0 |
| lamp_shares.shadows.across | 2.6 | 10.7 |
| sky_now.sky_now.alone | 2.2 | 8.0 |
| mirror_rays.mirror.share | 2.2 | 7.0 |
| many_lamps.many_lamps.down | 2.1 | 2.7 |
| lamp_shares.shadows.down | 2.1 | 10.7 |
| many_lamps.many_lamps.across | 2.1 | 2.7 |
| sky_light.sky_light.across | 1.8 | 8.0 |
| kept: scene_rays.scene_rays.build | 1.7 | 2.2 |
| sky_light.sky_light.down | 1.6 | 8.0 |
| composite.compose.0 | 1.6 | 1.0 |
| sky_now.sky_now.across | 1.5 | 8.0 |
| sky_now.sky_now.down | 1.5 | 8.0 |
| mirror_record.mirror.first | 1.5 | 1.0 |
| materials.where answers bend | 1.5 | 9.0 |
| kept: key_light.key_light.own | 1.4 | 0.2 |
| sky_mirror.mirror.over | 1.1 | 8.0 |
| sky_light.sky_light.settle | 1.1 | 8.0 |
| materials.find materials | 1.0 | 9.0 |
| all others | 15.8 | |

**mathematics_in_space** (whole pictures, two views, whole pictures; sum 228.2 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lamp_shares.shadows.rest_through | 28.4 | 11.8 |
| lamp_shares.shadows.through | 20.4 | 12.0 |
| mirror_rays.mirror.first | 16.7 | 5.0 |
| lamp_shares.shadows.own_through | 16.3 | 12.0 |
| sky_mirror.mirror.spread | 12.8 | 6.3 |
| lamp_shares.shadows.first | 11.5 | 12.0 |
| materials.materials' edges | 10.3 | 6.0 |
| sky_mirror.mirror.find | 9.4 | 6.3 |
| lit3d.materials.resolve | 7.3 | 5.3 |
| sky_now.sky_now.ask | 7.1 | 6.0 |
| mirror_rays.mirror.share | 7.1 | 5.0 |
| sky_now.sky_now.own | 5.7 | 6.0 |
| mirror_rays.mirror.own | 5.5 | 5.0 |
| surfaces.opaque | 5.0 | 5.3 |
| sky_mirror.mirror.over | 4.6 | 6.3 |
| sky_mirror.mirror.over2 | 4.4 | 6.2 |
| sky_mirror.mirror.over4 | 4.2 | 6.2 |
| lit3d.materials.resolve left | 3.8 | 5.3 |
| sky_mirror.mirror.over8 | 3.7 | 6.1 |
| sky_mirror.mirror.own | 3.5 | 6.3 |
| lamp_shares.shadows.alone | 2.9 | 12.0 |
| mirror_record.mirror.first | 2.4 | 1.0 |
| materials.where answers bend | 2.2 | 6.0 |
| lamp_shares.shadows.across | 2.1 | 12.0 |
| materials.wide.materials' edges | 1.8 | 1.3 |
| lamp_shares.shadows.down | 1.7 | 11.8 |
| sky_light.sky_light.ask | 1.5 | 6.3 |
| sky_light.sky_light.own | 1.5 | 6.3 |
| mirror_record.mirror.share | 1.4 | 1.0 |
| materials.materials | 1.2 | 6.0 |
| all others | 22.0 | |

**medicine** (whole pictures, whole pictures, whole pictures; sum 76.1 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| surfaces.drawn.opaque | 25.0 | 8.0 |
| space.what a shader draws in space | 18.6 | 2.0 |
| lit3d.materials.resolve | 16.5 | 8.0 |
| materials.materials | 5.3 | 8.0 |
| surfaces.drawn.surfaces left | 2.2 | 8.0 |
| materials.where answers bend | 1.9 | 8.0 |
| surfaces.drawn.surfaces | 1.8 | 8.0 |
| all others | 4.8 | |

**music** (whole pictures, whole pictures, whole pictures; sum 97.9 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lit3d.materials.resolve | 15.9 | 8.0 |
| materials.materials | 15.6 | 9.0 |
| surfaces.formula hits | 9.7 | 8.0 |
| sky_now.sky_now.ask | 4.4 | 8.0 |
| sky_mirror.mirror.spread | 3.6 | 8.0 |
| lamp_shares.shadows.first | 3.4 | 8.0 |
| mirror_rays.mirror.first | 3.3 | 7.0 |
| sky_mirror.mirror.find | 2.5 | 8.0 |
| surface_rays.surface_rays.refit | 1.9 | 1.0 |
| kept: surface_rays.surface_rays.refit | 1.9 | 1.0 |
| surfaces.opaque | 1.8 | 8.0 |
| sky_now.sky_now.down | 1.7 | 8.0 |
| sky_now.sky_now.across | 1.6 | 8.0 |
| surfaces.surfaces | 1.5 | 8.0 |
| sky_light.sky_light.apart | 1.5 | 8.0 |
| sky_now.sky_now.settle | 1.4 | 8.0 |
| sky_now.sky_now.alone | 1.4 | 8.0 |
| surfaces.formula tiles | 1.3 | 8.0 |
| lamp_shares.shadows.own | 1.3 | 8.0 |
| sky_now.sky_now.own | 1.3 | 8.0 |
| surfaces.surfaces left | 1.3 | 8.0 |
| materials.where answers bend | 1.1 | 9.0 |
| kept: surfaces.formula hits | 1.1 | 1.0 |
| lamp_shares.shadows.rest | 1.1 | 8.0 |
| sky_light.sky_light.own | 1.0 | 8.0 |
| all others | 15.3 | |

**after_rain** (two views, two views, two views; sum 67.3 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| sky_mirror.mirror.own | 9.9 | 3.0 |
| sky_mirror.mirror.join | 9.1 | 2.2 |
| sky_mirror.mirror.spread | 5.0 | 3.0 |
| materials.wide.materials | 3.4 | 4.2 |
| lit3d.materials.wide.resolve | 2.7 | 3.0 |
| sky_mirror.mirror.find | 2.7 | 3.0 |
| mirror_record.mirror.first | 2.4 | 1.8 |
| mirror_record.mirror.share | 2.0 | 1.8 |
| materials.wide.where answers bend | 1.9 | 4.2 |
| mirror_rays.mirror.first | 1.8 | 1.0 |
| materials.wide.materials' edges | 1.7 | 4.2 |
| lamp_shares.shadows.first | 1.6 | 4.0 |
| lit3d.materials.wide.resolve left | 1.2 | 3.0 |
| mirror_rays.mirror.share | 1.1 | 1.0 |
| surfaces.wide.drawn.surfaces left | 1.0 | 3.2 |
| surfaces.wide.drawn.opaque | 1.0 | 3.2 |
| all others | 18.6 | |

**before_play** (two views; sum 49.8 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials' edges | 4.2 | 4.0 |
| lamp_shares.shadows.rest | 3.4 | 2.0 |
| lit3d.materials.wide.resolve | 3.0 | 3.0 |
| materials.wide.materials | 2.5 | 4.0 |
| lamp_shares.shadows.first | 2.3 | 2.0 |
| lamp_shares.shadows.own | 2.3 | 2.0 |
| sky_mirror.mirror.spread | 2.1 | 3.0 |
| mirror_rays.mirror.first | 1.9 | 1.0 |
| mirror_record.mirror.first | 1.7 | 1.0 |
| materials.wide.where answers bend | 1.6 | 4.0 |
| surfaces.wide.opaque | 1.5 | 3.0 |
| lit3d.materials.wide.resolve left | 1.4 | 3.0 |
| sky_mirror.mirror.find | 1.3 | 3.0 |
| surfaces.wide.surfaces left | 1.0 | 3.0 |
| all others | 19.7 | |

**container_port** (two views, two views, two views; sum 38.1 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lit3d.materials.wide.resolve | 3.6 | 3.0 |
| sky_mirror.mirror.spread | 2.7 | 3.0 |
| materials.wide.materials' edges | 2.4 | 4.0 |
| sky_mirror.mirror.find | 1.9 | 3.0 |
| materials.wide.materials | 1.9 | 4.0 |
| lamp_shares.shadows.first | 1.9 | 2.7 |
| mirror_rays.mirror.first | 1.7 | 1.0 |
| materials.wide.where answers bend | 1.5 | 4.0 |
| lamp_shares.shadows.rest | 1.5 | 2.7 |
| mirror_record.mirror.first | 1.4 | 1.0 |
| lit3d.materials.wide.resolve left | 1.0 | 3.0 |
| surfaces.wide.opaque | 1.0 | 3.0 |
| all others | 15.6 | |

**down_landscape** (two views, two views; sum 18.8 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lit3d.materials.wide.resolve | 2.6 | 3.0 |
| materials.wide.materials | 1.7 | 4.0 |
| surfaces.wide.opaque | 1.6 | 3.0 |
| lamp_shares.shadows.first | 1.2 | 2.0 |
| all others | 11.8 | |

**hub_gear** (two views, two views, two views; sum 65.7 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| mirror_rays.mirror.own | 9.8 | 1.0 |
| mirror_record.mirror.own | 8.2 | 1.0 |
| mirror_rays.mirror.first | 3.7 | 1.0 |
| lit3d.wide.resolve | 3.6 | 3.0 |
| lamp_shares.shadows.rest | 3.3 | 2.0 |
| mirror_record.mirror.first | 3.2 | 1.0 |
| sky_mirror.mirror.own | 2.3 | 3.0 |
| lamp_shares.shadows.first | 2.0 | 2.0 |
| sky_mirror.mirror.spread | 1.9 | 3.0 |
| shutter.lookup.shutter.picture | 1.8 | 1.0 |
| lamp_shares.shadows.own | 1.7 | 2.0 |
| sky_mirror.mirror.find | 1.6 | 3.0 |
| shutter.motion.shutter.search1 | 1.1 | 1.0 |
| all others | 21.4 | |

**reading_room** (two views, two views, two views; sum 46.7 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lamp_shares.shadows.first | 3.7 | 7.0 |
| lamp_shares.shadows.rest | 3.1 | 7.0 |
| mirror_record.mirror.first | 2.7 | 1.0 |
| sky_mirror.mirror.spread | 2.4 | 3.0 |
| lit3d.materials.wide.resolve | 2.4 | 3.0 |
| lamp_shares.shadows.own | 2.0 | 7.0 |
| surfaces.wide.drawn.opaque | 1.3 | 3.0 |
| sky_mirror.mirror.find | 1.3 | 3.0 |
| materials.wide.materials | 1.2 | 4.0 |
| materials.wide.where answers bend | 1.0 | 4.0 |
| lamp_shares.shadows.alone | 1.0 | 7.0 |
| lit3d.materials.wide.resolve left | 1.0 | 3.0 |
| all others | 23.6 | |

**saddle** (two views, two views, two views; sum 26.8 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials | 5.5 | 4.0 |
| lit3d.materials.wide.resolve | 3.0 | 3.0 |
| surfaces.wide.formula hits | 1.4 | 3.0 |
| surfaces.wide.opaque | 1.0 | 3.0 |
| all others | 15.8 | |
