# Shot 5, landfall: authoring record

Begun 2026-12-24 16:30Z. Times are the agent's wall time, on shared machines (eng3, 16 processors, load 30 to 40).

## The way taken, and why

A look at how the films do it (makers' accounts on the web, not my own measurements):
- *The Last Wish* (DreamWorks, befores & afters 2023-01-11): a "stamp map": a cloud of points round an object, pictures of brush strokes thrown from the points onto its surface; steady in time because it lives in the object's rest space; can feed any part of the shading; and separate passes of real 3D strokes laid in the composite.
- *The Wild Robot* (DreamWorks, SIGGRAPH 2025 talk "Stylized Organic Environments", Post Magazine): a blade of grass or a leaf is made AS a stroke, with see-through broken edges; a bush isn't filtered into paint, it is drawn; few details in shadow, more marks in the light.
- *Arcane* (Fortiche, secondary sources only): light and shade are painted into the pictures on the models, backgrounds are painted and thrown on simple models; effects on twos.
- The root of all: Meier 1996, "Painterly rendering for animation": particles on the surface, each drawn as a stroke with the colour, direction and size read from pictures of the scene.

Taken: **Meier's marks, with light as chosen tones.** Blender draws no colour at all: per frame two sets of plain passes (place, facing, kind, own coordinates, flow, amount of sun, nearness), one from the camera and one from the camera's image under the water. `shot5_paint` makes the picture: five hand-chosen colours a kind of thing; the amount of light picks one, with a torn edge; about 25,000 marks fixed on surfaces read that colour at their place and are laid as real brush strokes along the form, over what is farther and never over what is nearer; mist as sheets, glints, rigging and birds as marks.
Not taken: a filter over the picture (variant `filter` shows it): it can't know a form, a silhouette or what is behind what. Painted pictures thrown from the camera (Arcane's way): would give richer colour cheaply, but it holds one light, and this shot's event is the light changing.

## By ingredient

- **Sky and brushes** (generated pictures, $0.119 for three): a sheet of 24 real strokes, white on black, good at the first try and used everywhere; a sky painted twice, the second time with the place of the glow said in percent of the frame. The sky is not shown: it is the colour source, and my own marks repaint it, so the hand is the same as on the land.
- **Land** (code): a hill is one word with a height, two radii, a cliff amount and ribs; 11 hills on the two shores and 11 far ones, placed by working out where they fall in the frame. Right at the second look.
- **Forest** (code): palm of 14 to 18 fronds, a frond = 5 or 6 pairs of broad pointed blades; 12 meshes (4 plants x 3 phases of the wind) in 7,283 places with the bushes. Bushes are smooth lumps: their leaves are the brush's.
- **Village, boats, front plants** (code): 13 houses and a church by hand-set numbers.
- **Ship** (library, shot 1's): see below.
- **Light**: the painter's sun is not where the sun is. It hangs inside the bay (75, 300, 140), beside the headland; the disc in the sky is only drawn. With a true sun behind the land everything we see is its own shadow side. First tries at (62, 455, 185) left the cliffs one grey violet mass; moving it was the largest single gain of the shot, one number.
- **The event**: first light comes down from the heights over the bay in about 1.5 s for each place, from the right to the left, by a rule on the place (height, across, depth), while the disc clears the palms.

## Where a photographic model was wrong for the painting

1. **Rigging** (978 pieces, ropes one pixel wide): grey fuzz, dots where ropes end between pixels. All ropes, ratlines and blocks taken out by the measure of each piece (thinner than 13 cm, shorter than 1.7 m), 60 lines drawn instead with a pen's least width.
2. **Sails**: reefed, furled, shaded by a photograph of dirt. Replaced by six full ones with a designed belly; the storm's tears are now sewn patches in two reds (the story says it and the eye has a spot of colour).
3. **Hull texture**: planks, stains and carved work are smaller than a mark. Its brightness only chooses between two woods, dark work and light work; marks read the average round their place, which simplifies it by the size of the brush.
4. **Hull below the water**: in the way of the camera from under the water; cut.
5. **Yards** braced for the storm: turned 16 degrees the other way so that the sails show their width.
6. **Sea**: shot 1's calm sea still carries the ship (heave, pitch, roll), but its surface is not drawn: small waves at this distance are noise. The water is a mirror read in level strokes that each look a little too high or too low.

## What went wrong, and what it cost

1. **The picture under the water came out as the picture over it** (one function forgot the mirror): grey water in the first look, 5 min. A mirror done by hand is one more camera to keep in step.
2. **Marks without a rule for the outline.** Strokes on rock ran down the slope everywhere: tops of boulders got battlements. Rule added: where a surface turns away from us the brush follows the outline. Strokes on leaves seen end-on stuck out as bars: a mark's length now shrinks with the foreshortening of its surface, and its width near a leaf's tip.
3. **Colours too bright for the finish.** The engine's `vivid` look can't show a fully saturated colour at full brightness; my undoing of the look went wrong there and the peach sky turned white. Codes are held under .975.
4. **Averaged passes.** Any anti-aliasing in the kind/place passes makes a thin line of a third kind along every outline. Passes are taken at pixel centres at twice the size and the finished painting is reduced.
5. **Build time**: many small tubes made after the forest took 60 s (each one evaluates the whole scene); made before it, 10 s.
6. **Birds** seen along their flight had their wings edge-on: true and unreadable. The wings are turned to the camera.
7. **Light as a dimmer.** First version: everything rose together in 3 s. The light is now an edge that travels: heights at 1.2 s, down the cliff, village at 3 s, over the water from left to right, the ship's bow at 4.3 s and along her until 5.5 s.

## The step after the render, described for the engine

One call: `paint(passes, camera, mirrored passes, mirrored camera, marks, lines) -> picture`, a pure function of the frame, 4 s at 3840 x 2160 on 3 processors, in 5 parts that could each be a thing of its own:

- `tones(light amount, five colours, grain in the surface's own metres)`: the light picks a colour from a short list. Asks of the renderer: the amount of light (with its shadow) as a value a material can read BEFORE colour, from a lamp chosen for that thing.
- `marks`: points on surfaces chosen once per shot (so many per picture area, taken at three moments, a later one only filling what the earlier did not see), each with size on the screen, brush, lot. Per frame: project, ask how much of the place is seen (25 samples of the depth and kind pictures; under 12 % it fades out), read the colour there, angle from the surface's own flow, stamp back to front with a depth test that lets a mark run over what is farther. 25,000 marks; on a card this is one instanced draw of textured quads with a depth test and one read each of the lit picture.
- `glaze`: sheets of mist at stated depths and shafts from the sun, by the depth picture.
- water: marks that read the mirrored picture a little too high or low.
- `lines`, birds, glints: marks from points given by a formula.

## What an agent writing for Palladion would need to say or have

- `paint=Paint(colours=[deep, shadow, half, light, edge], marks=Marks(length, width, cover, brush, along="flow" | "outline" | (vector), loose=0..1))` on any mesh, group or instance; the rest by default.
- A light for some things only ("this sun lights the land and the ship, that disc is only seen"), and an arrival of light by place and time.
- Instances with their own values that a material can read (I needed: the light on the big form below, a lot).
- Mist by the sheet: a depth, a height, an extent, a softness, a colour by the angle to the sun.
- A picture of the scene in the water that a material can read at another place than its own.
- Generated pictures as sources of brushes and colour, by one call; both worked at once and cost 12 cents.

## What a viewer loses, most seen first (stills at frame 124, by eye)

1. **Chosen shadow colours** (`no-colour`, shadow only darker): violet and teal go, the bay turns brown; it is an ordinary render at once. Largest loss of all, and the cheapest thing to have.
2. **The painter's light and everything with it** (`photo`): real surfaces, a real morning sky, the sun where it is. A good photograph, and nearly all of it is silhouette: no village, no cliff, no story told by light.
3. **The filter alone** (`filter`): soft patches without a hand; edges melt where they should be hard, leaves become blots.
4. **Light arriving by place** (`no-dawn`): the last frame is the same, the shot has no event.
5. **Marks** (`no-marks`): still handsome, like cut paper; the grain at the edge of the light shows as blots, rock and foliage are plastic, silhouettes are the model's. The step from "stylized 3D" to "painting".
6. **Water in strokes** (`no-water`): a perfect mirror doubles every detail and pulls the eye down from the ship.
7. **Haze in layers** (`no-haze`): cliff, far hills and ship lie in one plane.
8. **Forest** (`no-scatter`): scale is lost, the bay is a model; the composition holds.
9. **Marks on the glass** (`screen-marks`): a still hides much of it, but marks cross outlines and point the wrong way.
10. **Shade in shapes** (`no-shapes`): small here, because the marks themselves cut a smooth shade into patches. Expected it near the top.
11. **Loose edges** (`no-edges`): only near by.
12. **Birds, wind, twos** (`no-life`): nothing in a still; the clip has to say.

`planned` holds the staging, the sky and the mist well; missing against the target: marks, light for a chosen thing, colour of the shadow by thing. `today` has the colours but no shadow, no mist, no mirror.

## Running it

- `run.py -- shot5 --v <variant>` as every shot; the painting is inside it, the EXR is the finished picture as light. At 1920 x 1080 it takes 17 to 26 s a frame on the busy L40S, of which 4 s are the painting. `SS=1` paints at the picture's own size (looks), 2 is the default.
- Finish: `get.sh shot5 <variant> $(cat src/shot5_finish.txt)`; `photo` with `shot5_finish_photo.txt`; no other keys, the colours are already what was chosen.
- After a change of `shot5_paint.cpp`: `s5build.sh` (the L40S has no C++ compiler).
- `s5look.sh`, `s5prev.sh`: looks and a moving preview on eng3. `shot5_repaint.py`: the painting again from kept passes (`KEEP=1`), without Blender.

Whole shot: about 2 h 20 min of the agent's time, 16:30Z to 18:50Z, half of it waiting. Pictures bought: $0.119.
