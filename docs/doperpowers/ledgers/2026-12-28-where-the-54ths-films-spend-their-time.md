# Where the 54th's films spend their time

C12, session `incremental-animation`, 28 Dec 2026. The 54th landing's state 4c0d7ae504, before the price cap on materials' edges.

**What was measured.** 1920x1080, a finished video's motion blur, an L4 with nothing else on it. `pld-frame-stages passes` times
each dispatch over seven frames at a place of the film, the first three left out; the tables hold the mean over the film's places.
`pld-frame-stages rate` draws 24 to 120 frames in a row as a film does: "a frame" and "card busy" are from there.
Encoding, building the package and compiling shaders are not in these figures.

## What to take from it

1. **The card is the limit in all 17 films but one.** It is 92 to 99 % busy (buildings of the second round 71 to 83 %); only `kirchhoff`
   (2D, about 2 ms a frame) waits for the processor. Memory's budgets and the processor don't hold these films back on the 54th.
2. **The dearest thing is a frame that falls back to eight whole pictures.** Normally a blurred frame is drawn from two views and
   costs 30 to 210 ms. Something in the air (an author's `ShaderVolume`, `Haze`, `Halo`) or a cut that moves through a solid sends the frame to
   eight pictures, each with its own light. Such frames took 0.2 to 5.3 s: astronomy 2.8 s, drawn_and_strange 5.2 s (for one
   `Haze`), chemistry .7, mathematics .22 to .34 (a moving `cut_by`; the frames without it 43 ms). Astronomy's eight seconds
   at 60 frames a second are 23 minutes of the card.
3. **In two views the money is in the light:** mirrored light and the sky's openness in shiny or hairy scenes, soft shadows, and the
   edges of authors' shaders, asked again up to 37 ms a frame in medicine. No single pass is dear in every film.
4. **"Runs a frame" of 3 is two views and a little.** The third run of the light's passes is for what comes out from behind moving things (`surfaces.under`): in 1-life
   it costs .1 ms where each view's costs 1.4 (resolve) and 7 (the sky's openness). A frame lights two views and no more.
5. **An author's volume that time drives is walked eight times a frame since the 53rd** (6a25f86fc7: a walk was shared among the shutter's steps only where no input of the
   shader changes). The 52nd's state 8634724290 walked it once and drew all of astronomy in 184 s, .38 s a frame. `c12/volume-halves` gives each half of the
   shutter one walk again, for the 54th. Astronomy itself keeps eight: its shader doesn't say where along a ray its light lies, so one walk would smear it.

## The films

"Pictures": 2 = two views and a look-up; 8 = eight whole pictures. First round: `1-`.

| film | places | pictures | a frame, ms | card busy | dearest parts |
|---|---|---|---|---|---|
| drawn_and_strange | 60, 240, 420 | 8 | 5,150 to 5,270 | 99 % | soft shadows 2,200, sky's openness 1,850, hair's shader 450 |
| astronomy | 60, 240, 420 | 8 | 2,450 to 2,940 | 100 % | the author's volume 2,530 (316 to 335 a picture) |
| chemistry | 60, 240, 420 | 8 | 590 to 870 | 97 % | mirrored light 186, volumes 174, shadows 86 |
| mathematics_in_space | 60, 240 / 420 | 8 / 2 | 225 to 340 / 43 | 97 / 94 % | shadows through glass 80, mirrored light 75 |
| buildings_and_cities | 60, 240 / 420 | 2 / 8 | 147, 203 / 335 | 75 / 83 % | authors' shaders 60, 40 lamps' choice 37, light handed on 22 |
| 1-drawn_and_strange | 240 | 2 | 212 | 99 % | sky's openness 110, soft shadows 35 |
| 1-medicine | 240 | 2 | 150 | 94 % | authors' shaders 47, of it their edges 37 |
| 1-life_and_the_body | 240 | 2 | 107 | 98 % | sky's openness 34, authors' shaders 26, mirrored light 24 |
| 1-music | 60, 200, 240, 420 | 2 | 67 to 100 | 92 % | mirrored light 37 to 61, authors' shaders 15 to 18, sky's openness 9 to 18 |
| language_and_letters | 60, 240, 420 | 2 | 62 to 95 | 93 % | authors' shaders 30, of it their edges 18 |
| after_rain | 300, 1200, 2100 | 2 | 72 to 85 | 98 % | mirrored light 38, authors' shaders 17 |
| hub_gear | 500, 1500, 2800 | 2 | 59 to 70 | 98 % | mirrored light 33, soft shadows 9 |
| container_port | 400, 1700, 3200 | 2 | 47 to 65 | 97 % | authors' shaders 22, of it their edges 15 |
| reading_room | 400, 1500, 2700 | 2 | 38 to 63 | 93 % | soft shadows 13, mirrored light 12 |
| saddle | 400, 1500, 2700 | 2 | 44 to 69 | 97 % | authors' shaders 28, of it their edges 17 |
| 1-before_play | 1400 | 2 | 58 | 93 % | mirrored light 12, authors' shaders 11, soft shadows 10 |
| 1-buildings_and_cities | 60 | 2 | 30 | 92 % | light handed on 6, authors' shaders 5, light kept at keys 5 |
| kirchhoff | 500, 1600, 2600 | – | 1 to 4 | 43 to 90 % | 2D |

Music (two `Haze`, so eight pictures) and animals of the second round weren't measured, and food, history, life and medicine couldn't be: they hold meshes whose points are samples over time, which the program couldn't read
(mended by `c12/stages-blobs`). They come with the next run.

## By part, ms of the card a frame

**Second round of films by authors** (and music of the first)

| | astronomy | buildings_and_cities | chemistry | drawn_and_strange | language_and_letters | mathematics_in_space | 1-music (60, 240, 420) |
|---|---:|---:|---:|---:|---:|---:|---:|
| all | 2783.0 | 187.8 | 567.7 | 5059.9 | 65.6 | 217.8 | 88.0 |
| mirrored light | 0.0 | 12.7 | 185.6 | 40.6 | 10.8 | 75.3 | 37.1 |
| lamps' shares (soft shadows) | 0.0 | 36.9 | 85.6 | 2196.6 | 4.9 | 80.4 | 6.6 |
| light kept at keys | 0.0 | 0.0 | 0.0 | 7.8 | 0.0 | 0.0 | 0.0 |
| sky and fill's openness | 0.0 | 10.7 | 53.8 | 1852.9 | 4.6 | 22.7 | 8.5 |
| authors' air (ShaderVolume) | 2525.9 | 0.0 | 173.8 | 0.0 | 0.0 | 0.0 | 0.0 |
| light handed to later frames | 0.0 | 22.3 | 4.9 | 394.3 | 0.3 | 1.6 | 5.4 |
| authors' textures, fields, effects | 19.9 | 24.3 | 0.5 | 0.0 | 1.0 | 0.0 | 2.7 |
| package shaders' materials | 222.1 | 60.2 | 5.5 | 446.6 | 29.6 | 16.1 | 15.1 |
| surfaces lit (lit3d) | 11.0 | 6.5 | 45.6 | 29.5 | 3.1 | 11.5 | 6.1 |
| surfaces found, view | 2.2 | 9.8 | 7.6 | 78.0 | 8.7 | 7.6 | 4.3 |
| blur's look-up | 0.0 | 2.6 | 0.0 | 0.0 | 1.2 | 0.2 | 1.7 |
| glow, finish, out | 0.6 | 0.6 | 0.7 | 1.1 | 0.9 | 0.6 | 0.2 |
| things' copies, rows, structures | 0.0 | 0.7 | 3.1 | 9.0 | 0.6 | 1.0 | 0.3 |
| else | 1.3 | 0.4 | 1.1 | 3.5 | 0.0 | 0.8 | 0.0 |

**First round, slow films**

| | 1-before_play | 1-buildings_and_cities | 1-drawn_and_strange | 1-life_and_the_body | 1-medicine |
|---|---:|---:|---:|---:|---:|
| all | 52.5 | 31.5 | 188.3 | 109.7 | 85.2 |
| mirrored light | 11.5 | 2.8 | 6.4 | 23.9 | 5.5 |
| lamps' shares (soft shadows) | 9.9 | 2.0 | 34.5 | 5.2 | 3.3 |
| light kept at keys | 0.0 | 5.0 | 0.0 | 0.0 | 0.0 |
| sky and fill's openness | 5.9 | 3.1 | 109.6 | 34.1 | 8.4 |
| light handed to later frames | 0.8 | 6.1 | 1.7 | 0.3 | 0.4 |
| authors' textures, fields, effects | 0.6 | 0.2 | 0.6 | 2.3 | 2.6 |
| package shaders' materials | 10.9 | 5.4 | 4.1 | 25.9 | 47.2 |
| surfaces lit (lit3d) | 4.6 | 2.2 | 7.9 | 7.0 | 3.3 |
| surfaces found, view | 4.4 | 3.0 | 10.7 | 7.7 | 10.4 |
| blur's look-up | 2.7 | 1.0 | 8.8 | 2.6 | 3.4 |
| glow, finish, out | 0.2 | 0.1 | 0.2 | 0.2 | 0.2 |
| things' copies, rows, structures | 0.9 | 0.5 | 3.6 | 0.5 | 0.6 |

**Films of the lamps' set, and music of the first round**

| | after_rain | container_port | hub_gear | kirchhoff | 1-music (200) | reading_room | saddle |
|---|---:|---:|---:|---:|---:|---:|---:|
| all | 77.6 | 55.3 | 62.7 | 5.2 | 128.6 | 47.9 | 50.4 |
| mirrored light | 37.8 | 12.6 | 33.1 | 0.0 | 60.9 | 12.3 | 3.6 |
| lamps' shares (soft shadows) | 4.5 | 5.7 | 9.4 | 0.0 | 7.6 | 12.9 | 1.3 |
| light kept at keys | 0.9 | 0.5 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| sky and fill's openness | 6.9 | 4.5 | 4.9 | 0.0 | 17.6 | 6.0 | 2.2 |
| light handed to later frames | 0.1 | 0.9 | 0.8 | 0.0 | 5.8 | 0.7 | 2.3 |
| authors' textures, fields, effects | 0.2 | 0.2 | 0.0 | 0.0 | 2.6 | 1.0 | 0.2 |
| package shaders' materials | 16.6 | 21.6 | 0.0 | 0.0 | 18.2 | 4.3 | 28.4 |
| surfaces lit (lit3d) | 4.3 | 5.4 | 4.2 | 0.0 | 8.4 | 3.4 | 3.8 |
| surfaces found, view | 3.5 | 2.1 | 2.6 | 0.0 | 4.6 | 3.7 | 3.6 |
| blur's look-up | 2.5 | 1.1 | 3.6 | 4.1 | 2.7 | 2.4 | 2.0 |
| glow, finish, out | 0.2 | 0.2 | 0.9 | 0.0 | 0.2 | 0.1 | 0.1 |
| 2D cover, cards, lines | 0.0 | 0.0 | 2.8 | 1.1 | 0.0 | 0.0 | 2.7 |
| things' copies, rows, structures | 0.1 | 0.4 | 0.4 | 0.0 | 0.0 | 1.0 | 0.2 |

## Who is on what

| part | who | when |
|---|---|---|
| air under blur (eight pictures) | C12-densities `c12/air-blur-54`; lines with air `c12/air-lines` | 55th |
| the author's volume itself (316 ms a picture in astronomy) | C12-densities | open |
| a moving cut under blur (eight pictures) | incremental-animation `c12/moving-cuts` | 55th or 56th |
| the film's report names the cause and the thing | incremental-animation `c12/why-steps` | 55th |
| edges of authors' shaders | C12-package-shaders `c12/n6-edges-by-price` | 54th or 55th |
| authors' shaders that answer light (hair, skin) | incremental-animation `c12/lit-shaders` | 55th |
| the sky's openness | render-delivery `c12/n4-rays-lent` | 55th |
| soft shadows | 3d-light, after the sky's openness by the same way | open |
| mirrored light, records of the frames beside | 3d-light `c5/mirrors-53`; the order of the records incremental-animation `c12/record-behind` | 55th |
| 40 lamps' choice | 3d-light | open |
| light handed on (kept products; `c12/n4-kept-names` tells whose each is) | 3d-light | open |

## Every pass over 1 ms

"Runs a frame" counts how many times a pass did something.

**1-before_play** (two views; sum 52.5 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials' edges | 7.3 | 4.0 |
| lamp_shares.shadows.rest | 3.4 | 2.0 |
| lit3d.materials.wide.resolve | 3.0 | 3.0 |
| lamp_shares.shadows.first | 2.3 | 2.0 |
| lamp_shares.shadows.own | 2.2 | 2.0 |
| sky_mirror.mirror.spread | 2.2 | 3.0 |
| mirror_rays.mirror.first | 1.9 | 1.0 |
| materials.wide.where answers bend | 1.9 | 4.0 |
| mirror_record.mirror.first | 1.7 | 1.0 |
| lit3d.materials.wide.resolve left | 1.6 | 3.0 |
| surfaces.wide.opaque | 1.4 | 3.0 |
| sky_mirror.mirror.find | 1.3 | 3.0 |
| materials.wide.materials | 1.3 | 4.0 |
| surfaces.wide.surfaces left | 1.0 | 3.0 |
| all others | 19.9 | |

**1-buildings_and_cities** (two views; sum 31.5 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| published product | 6.1 | 1.0 |
| key_light.key_light.own | 4.0 | 0.2 |
| materials.wide.materials | 2.9 | 4.0 |
| lit3d.materials.wide.resolve | 2.0 | 3.0 |
| materials.wide.materials' edges | 1.5 | 4.0 |
| surfaces.wide.opaque | 1.3 | 3.0 |
| sky_mirror.mirror.spread | 1.1 | 3.0 |
| all others | 12.6 | |

**1-drawn_and_strange** (two views; sum 188.3 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| sky_light.sky_light.own | 43.3 | 3.0 |
| sky_now.sky_now.own | 31.7 | 2.0 |
| sky_light.sky_light.ask | 17.5 | 3.0 |
| lamp_shares.shadows.own | 14.8 | 2.0 |
| lamp_shares.shadows.rest | 10.0 | 2.0 |
| sky_now.sky_now.ask | 5.7 | 2.0 |
| lit3d.materials.wide.resolve left | 5.2 | 3.0 |
| surfaces.wide.opaque | 5.0 | 2.8 |
| lamp_shares.shadows.first | 4.5 | 2.0 |
| lit3d.materials.wide.resolve | 2.7 | 3.0 |
| surfaces.wide.surfaces left | 2.6 | 2.8 |
| sky_mirror.mirror.spread | 2.5 | 3.0 |
| scene_rays.scene_rays.build | 2.5 | 2.2 |
| shutter.lookup.shutter.shapes.under | 2.2 | 1.0 |
| shutter.need.shutter.shapes0 | 2.1 | 1.0 |
| shutter.motion.shutter.shapes1 | 2.1 | 1.0 |
| sky_light.sky_light.alone | 1.9 | 3.0 |
| sky_light.sky_light.missing | 1.8 | 3.0 |
| published product | 1.7 | 1.0 |
| lamp_shares.from_first.shadows.own | 1.7 | 1.0 |
| materials.wide.where answers bend | 1.4 | 3.8 |
| sky_light.sky_light.down | 1.3 | 2.8 |
| sky_light.sky_light.across | 1.3 | 3.0 |
| surfaces.under.wide.opaque | 1.2 | 1.0 |
| lamp_shares.shadows.alone | 1.1 | 2.0 |
| materials.wide.materials | 1.1 | 3.8 |
| lamp_shares.from_first.shadows.from_first | 1.0 | 1.0 |
| all others | 18.2 | |

**1-life_and_the_body** (two views; sum 109.7 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials' edges | 19.2 | 4.0 |
| sky_light.sky_light.own | 12.7 | 3.0 |
| sky_mirror.mirror.own | 9.7 | 3.0 |
| sky_now.sky_now.own | 7.4 | 2.0 |
| sky_light.sky_light.ask | 4.6 | 3.0 |
| sky_mirror.mirror.spread | 4.5 | 3.0 |
| surfaces.wide.opaque | 4.1 | 3.0 |
| lit3d.materials.wide.resolve left | 4.1 | 3.0 |
| materials.wide.materials | 3.3 | 4.0 |
| lit3d.materials.wide.resolve | 2.9 | 3.0 |
| materials.wide.where answers bend | 2.8 | 4.0 |
| sky_mirror.mirror.find | 1.8 | 3.0 |
| mirror_rays.mirror.first | 1.8 | 1.0 |
| surfaces.wide.surfaces left | 1.8 | 3.0 |
| package.effect.package.effect | 1.7 | 2.0 |
| lamp_shares.shadows.first | 1.6 | 2.0 |
| sky_now.sky_now.ask | 1.6 | 2.0 |
| sky_light.sky_light.missing | 1.5 | 3.0 |
| mirror_record.mirror.first | 1.5 | 1.0 |
| sky_mirror.mirror.join | 1.2 | 2.4 |
| surfaces.under.wide.opaque | 1.2 | 1.0 |
| sky_light.sky_light.alone | 1.2 | 3.0 |
| shutter.lookup.shutter.picture | 1.0 | 1.0 |
| all others | 16.7 | |

**1-medicine** (two views; sum 85.2 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials' edges | 37.4 | 4.0 |
| materials.wide.materials | 7.6 | 4.0 |
| surfaces.wide.opaque | 5.1 | 3.0 |
| lit3d.materials.wide.resolve | 2.3 | 3.0 |
| sky_mirror.mirror.spread | 2.0 | 3.0 |
| surfaces.wide.surfaces left | 1.8 | 3.0 |
| materials.wide.where answers bend | 1.8 | 4.0 |
| surfaces.under.wide.opaque | 1.6 | 1.0 |
| sky_mirror.mirror.find | 1.2 | 3.0 |
| lamp_shares.shadows.first | 1.2 | 2.0 |
| sky_now.sky_now.own | 1.1 | 2.0 |
| sky_light.sky_light.left | 1.1 | 3.0 |
| lit3d.materials.wide.resolve left | 1.1 | 3.0 |
| all others | 20.1 | |

**1-music, 200** (two views; sum 128.6 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| sky_mirror.mirror.own | 29.9 | 3.0 |
| materials.wide.materials' edges | 12.4 | 3.7 |
| sky_mirror.mirror.join | 11.2 | 3.0 |
| published product | 5.8 | 1.0 |
| sky_mirror.mirror.spread | 5.1 | 3.0 |
| lit3d.materials.wide.resolve | 4.7 | 3.0 |
| sky_light.sky_light.ask | 3.9 | 3.0 |
| lit3d.materials.wide.resolve left | 3.7 | 3.0 |
| mirror_rays.mirror.first | 3.2 | 1.0 |
| sky_light.sky_light.own | 3.2 | 3.0 |
| sky_mirror.mirror.find | 3.2 | 3.0 |
| materials.wide.materials | 2.8 | 3.7 |
| materials.wide.where answers bend | 2.4 | 3.7 |
| sky_light.sky_light.across | 1.9 | 3.0 |
| lamp_shares.shadows.rest | 1.8 | 2.0 |
| mirror_record.mirror.first | 1.7 | 0.7 |
| lamp_shares.shadows.first | 1.7 | 2.0 |
| sky_light.sky_light.alone | 1.7 | 3.0 |
| surfaces.wide.opaque | 1.7 | 2.7 |
| sky_light.sky_light.down | 1.6 | 3.0 |
| shutter.lookup.shutter.picture | 1.5 | 1.0 |
| lamp_shares.shadows.own | 1.5 | 2.0 |
| sky_light.sky_light.missing | 1.3 | 3.0 |
| sky_light.sky_light.left | 1.3 | 3.0 |
| sky_mirror.mirror.over | 1.1 | 3.0 |
| sky_light.sky_light.settle | 1.0 | 3.0 |
| all others | 17.3 | |


**astronomy** (whole pictures, whole pictures, whole pictures; sum 2783.0 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| space.what a shader draws in space | 2525.9 | 8.0 |
| materials.materials' edges | 168.2 | 8.0 |
| materials.materials | 50.4 | 8.0 |
| package.texel.half4.package.texel.half4 | 19.9 | 3.0 |
| lit3d.materials.resolve | 11.0 | 8.0 |
| materials.where answers bend | 3.0 | 8.0 |
| composite.compose.0 | 1.3 | 1.0 |
| surfaces.surfaces | 1.0 | 8.0 |
| all others | 2.3 | |

**buildings_and_cities** (two views, whole pictures, two views; sum 187.8 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| published product | 22.3 | 0.9 |
| materials.wide.materials | 21.5 | 2.7 |
| materials.materials | 16.5 | 3.1 |
| many_lamps.many_lamps.rest | 15.4 | 4.7 |
| materials.materials' edges | 12.7 | 3.1 |
| many_lamps.many_lamps.own | 8.5 | 4.7 |
| materials.wide.materials' edges | 6.7 | 2.7 |
| package.field.half4.field | 5.1 | 40.4 |
| many_lamps.many_lamps.sort | 5.0 | 4.7 |
| expr_surface.expr.evaluate | 4.6 | 1.0 |
| package.field.half4.field means | 4.2 | 40.4 |
| many_lamps.many_lamps.alone | 3.9 | 4.2 |
| surfaces.opaque | 3.8 | 2.8 |
| sky_mirror.mirror.spread | 3.0 | 4.7 |
| lit3d.materials.resolve left | 2.7 | 2.7 |
| surfaces.wide.opaque | 2.6 | 2.0 |
| lit3d.materials.resolve | 2.3 | 2.7 |
| mirror_rays.mirror.first | 2.2 | 3.0 |
| sky_mirror.mirror.find | 2.1 | 4.7 |
| sky_now.sky_now.own | 1.5 | 4.0 |
| package.texel.half4.package.texel.half4.6 | 1.5 | 41.1 |
| package.texel.half4.package.texel.half4.1 | 1.5 | 41.1 |
| package.texel.half4.package.texel.half4.5 | 1.5 | 41.1 |
| package.texel.half4.package.texel.half4.3 | 1.4 | 41.1 |
| package.texel.half4.package.texel.half4.2 | 1.3 | 41.1 |
| package.texel.half4.package.texel.half4.4 | 1.3 | 41.1 |
| sky_light.sky_light.own | 1.2 | 4.7 |
| materials.where answers bend | 1.2 | 3.1 |
| surfaces.surfaces left | 1.2 | 2.8 |
| sky_now.sky_now.ask | 1.1 | 4.0 |
| many_lamps.many_lamps.need | 1.1 | 4.7 |
| sky_light.sky_light.ask | 1.1 | 4.7 |
| many_lamps.many_lamps.down | 1.0 | 4.7 |
| all others | 24.8 | |

**chemistry** (whole pictures, whole pictures, whole pictures; sum 567.7 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| space.what a shader draws in space | 173.8 | 24.0 |
| sky_mirror.mirror.own | 80.8 | 8.0 |
| lit3d.materials.resolve | 45.5 | 8.0 |
| sky_mirror.mirror.join | 34.7 | 8.0 |
| lamp_shares.shadows.own | 31.1 | 21.3 |
| mirror_rays.mirror.own | 28.7 | 7.0 |
| lamp_shares.shadows.rest | 19.2 | 21.3 |
| sky_now.sky_now.own | 14.7 | 8.0 |
| lamp_shares.shadows.first | 14.6 | 21.3 |
| mirror_rays.mirror.first | 13.9 | 7.0 |
| sky_light.sky_light.own | 11.3 | 8.0 |
| sky_mirror.mirror.spread | 8.0 | 8.0 |
| lamp_shares.shadows.alone | 7.8 | 21.3 |
| lamp_shares.shadows.across | 6.8 | 21.3 |
| sky_now.sky_now.ask | 6.3 | 8.0 |
| mirror_record.mirror.own | 6.1 | 2.3 |
| lamp_shares.shadows.down | 5.7 | 21.3 |
| sky_light.sky_light.ask | 5.6 | 8.0 |
| published product | 4.9 | 0.8 |
| surfaces.opaque | 4.1 | 7.6 |
| sky_mirror.mirror.find | 3.8 | 8.0 |
| mirror_record.mirror.first | 3.3 | 2.3 |
| materials.materials | 2.6 | 8.8 |
| scene_rays.scene_rays.build | 2.4 | 2.2 |
| surfaces.surfaces left | 2.1 | 7.6 |
| sky_now.sky_now.alone | 1.7 | 8.0 |
| sky_light.sky_light.alone | 1.7 | 8.0 |
| materials.where answers bend | 1.6 | 8.8 |
| sky_light.sky_light.missing | 1.5 | 8.0 |
| sky_now.sky_now.across | 1.5 | 8.0 |
| sky_now.sky_now.down | 1.5 | 8.0 |
| surfaces.surfaces | 1.4 | 7.6 |
| sky_light.sky_light.apart | 1.4 | 8.0 |
| mirror_rays.mirror.share | 1.4 | 7.0 |
| sky_now.sky_now.settle | 1.3 | 8.0 |
| materials.find materials | 1.1 | 8.8 |
| sky_light.sky_light.knots | 1.1 | 8.0 |
| composite.compose.0 | 1.1 | 1.0 |
| sky_light.sky_light.left | 1.1 | 8.0 |
| all others | 10.7 | |

**drawn_and_strange** (whole pictures, whole pictures, whole pictures; sum 5059.9 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lamp_shares.shadows.own | 1442.9 | 8.2 |
| sky_now.sky_now.own | 770.6 | 8.2 |
| sky_light.sky_light.own | 690.9 | 8.2 |
| lamp_shares.shadows.rest | 474.7 | 8.2 |
| published product | 394.3 | 0.9 |
| materials.lit.their light at edges | 288.2 | 8.2 |
| lamp_shares.shadows.first | 232.4 | 8.2 |
| sky_light.sky_light.ask | 192.8 | 8.2 |
| sky_now.sky_now.ask | 102.9 | 8.2 |
| surfaces.opaque | 59.9 | 7.3 |
| materials.lit.materials' edges | 50.9 | 8.2 |
| materials.lit.painted surfaces' light | 42.3 | 8.2 |
| lit3d.materials.resolve | 29.4 | 8.0 |
| materials.lit.find materials | 24.7 | 8.2 |
| materials.lit.where answers bend | 20.9 | 8.2 |
| lamp_shares.shadows.alone | 19.1 | 8.2 |
| materials.lit.materials | 18.0 | 8.2 |
| lamp_shares.shadows.across | 14.8 | 8.2 |
| sky_light.sky_light.across | 13.6 | 8.2 |
| sky_light.sky_light.down | 13.5 | 8.2 |
| sky_light.sky_light.alone | 13.2 | 8.2 |
| lamp_shares.shadows.down | 12.4 | 8.2 |
| surfaces.surfaces left | 12.1 | 7.3 |
| sky_mirror.mirror.spread | 11.8 | 8.0 |
| sky_light.sky_light.missing | 10.9 | 8.2 |
| sky_mirror.mirror.own | 8.8 | 8.0 |
| sky_now.sky_now.alone | 8.4 | 8.2 |
| sky_now.sky_now.down | 7.9 | 8.2 |
| mirror_rays.mirror.first | 7.9 | 7.0 |
| sky_now.sky_now.across | 7.8 | 8.2 |
| scene_rays.scene_rays.build | 7.6 | 1.2 |
| sky_light.sky_light.settle | 7.5 | 8.2 |
| key_light.key_light.own | 7.0 | 0.1 |
| sky_now.sky_now.settle | 5.1 | 8.2 |
| sky_mirror.mirror.find | 4.5 | 8.0 |
| composite.compose.0 | 3.5 | 1.0 |
| mirror_rays.mirror.own | 3.4 | 7.0 |
| surfaces.formula tiles | 3.1 | 7.3 |
| sky_now.sky_now.near | 2.9 | 8.2 |
| sky_light.sky_light.knots | 2.0 | 8.2 |
| sky_light.sky_light.apart | 1.9 | 8.2 |
| surfaces.surfaces | 1.8 | 7.3 |
| materials.lit.copies' materials | 1.5 | 8.2 |
| mirror_record.mirror.first | 1.3 | 1.3 |
| all others | 8.6 | |

**language_and_letters** (two views, two views, two views; sum 65.6 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| materials.wide.materials' edges | 18.1 | 4.0 |
| materials.wide.materials | 9.6 | 4.0 |
| surfaces.wide.opaque | 3.6 | 3.0 |
| surfaces.wide.surfaces left | 2.6 | 3.0 |
| sky_mirror.mirror.spread | 2.5 | 3.0 |
| lit3d.materials.wide.resolve | 2.3 | 3.0 |
| sky_mirror.mirror.find | 2.0 | 3.0 |
| materials.wide.where answers bend | 1.5 | 4.0 |
| lamp_shares.shadows.first | 1.3 | 2.7 |
| surfaces.under.wide.opaque | 1.1 | 1.0 |
| mirror_rays.mirror.first | 1.1 | 1.0 |
| lamp_shares.shadows.own | 1.0 | 2.7 |
| lamp_shares.shadows.rest | 1.0 | 2.7 |
| all others | 18.0 | |

**mathematics_in_space** (whole pictures, two views, whole pictures; sum 217.8 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| lamp_shares.shadows.rest_through | 27.1 | 11.3 |
| lamp_shares.shadows.through | 19.4 | 12.0 |
| mirror_rays.mirror.first | 16.0 | 5.0 |
| lamp_shares.shadows.own_through | 15.5 | 12.0 |
| sky_mirror.mirror.spread | 12.2 | 6.3 |
| lamp_shares.shadows.first | 10.9 | 12.0 |
| materials.materials' edges | 9.7 | 6.0 |
| sky_mirror.mirror.find | 9.0 | 6.3 |
| lit3d.materials.resolve | 6.8 | 5.3 |
| sky_now.sky_now.ask | 6.7 | 6.0 |
| mirror_rays.mirror.share | 6.7 | 5.0 |
| sky_now.sky_now.own | 5.4 | 6.0 |
| mirror_rays.mirror.own | 5.2 | 5.0 |
| surfaces.opaque | 4.8 | 5.3 |
| sky_mirror.mirror.over | 4.4 | 6.3 |
| sky_mirror.mirror.over2 | 4.2 | 6.0 |
| sky_mirror.mirror.over4 | 4.0 | 6.2 |
| sky_mirror.mirror.over8 | 3.5 | 6.0 |
| lit3d.materials.resolve left | 3.5 | 5.3 |
| sky_mirror.mirror.own | 3.4 | 6.3 |
| lamp_shares.shadows.alone | 2.8 | 12.0 |
| mirror_record.mirror.first | 2.3 | 1.0 |
| materials.where answers bend | 2.1 | 6.0 |
| lamp_shares.shadows.across | 2.0 | 12.0 |
| materials.wide.materials' edges | 1.8 | 1.3 |
| lamp_shares.shadows.down | 1.6 | 11.7 |
| published product | 1.6 | 1.0 |
| sky_light.sky_light.ask | 1.5 | 6.3 |
| sky_light.sky_light.own | 1.4 | 6.3 |
| mirror_record.mirror.share | 1.4 | 1.0 |
| materials.materials | 1.2 | 6.0 |
| all others | 19.8 | |

**1-music, 60, 240, 420** (two views; sum 88.0 ms)

| pass | ms a frame | runs a frame |
|---|---:|---:|
| sky_mirror.mirror.own | 14.1 | 3.0 |
| materials.wide.materials' edges | 9.7 | 4.0 |
| published product | 5.4 | 1.0 |
| sky_mirror.mirror.join | 4.5 | 2.4 |
| sky_mirror.mirror.spread | 4.1 | 3.0 |
| lit3d.materials.wide.resolve | 3.5 | 3.0 |
| mirror_rays.mirror.first | 2.9 | 1.0 |
| materials.wide.materials | 2.8 | 4.0 |
| sky_mirror.mirror.find | 2.7 | 3.0 |
| lit3d.materials.wide.resolve left | 2.6 | 3.0 |
| mirror_record.mirror.first | 2.2 | 1.0 |
| materials.wide.where answers bend | 2.1 | 4.0 |
| surfaces.wide.opaque | 1.6 | 3.0 |
| lamp_shares.shadows.rest | 1.6 | 2.0 |
| lamp_shares.shadows.own | 1.5 | 2.0 |
| lamp_shares.shadows.first | 1.4 | 2.0 |
| sky_light.sky_light.left | 1.2 | 3.0 |
| sky_mirror.mirror.over | 1.1 | 3.0 |
| sky_light.sky_light.ask | 1.1 | 3.0 |
| all others | 21.9 | |
