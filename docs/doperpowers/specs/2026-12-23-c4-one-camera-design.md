# One camera for everything

> **Parent:** [Phase 1](2026-12-05-phase1-studio-visual-core.md), child `C4`, its aim of 2026-12-23. Status: **to be built**; the owner chose it whole on 2026-12-24 ("All four": camera and lens first, then motion blur, then light above white and the finish) after seeing the study's shot. `C3`, the Phase 1 writer, `C5-3d-content`, `render-research` and `cinematic-2d` read the drafts, and no objection is open. How the engine holds and draws layers is [a page of its own](2026-12-24-c4-world-layers-engine-design.md). A prototype outside the engine draws rules 1, 4, 5, 7 and 9.

## The picture

A drawn scene is a set of layers standing one behind another in the same space as the 3D. One camera moves through them: near things pass quickly, far things hardly move, and what the lens is not focused on is soft. A zoomed inset, a split screen and a 3D view are that camera, or a second one.

A scene that says nothing about depth is what it is today, to the byte, and pays nothing.

## What an author says

```python
scene.add(sky.at_distance(400), hills.at_distance(90), crowd.at_distance(24), palm.at_distance(6))
scene.add(floor.at_distance(bottom=5, top=100))
scene.play(scene.camera.animate.travel(12).set(focus=well, aperture=0.35))
scene.add(gate.at_distance(40, seen_at=arrival))      # laid out for the frame as it is at that moment
scene.play(figure.animate.move_to_distance(12))       # walks up, and grows
label.next_to(scene.camera.project(well), UP)         # where a thing of the world is seen
```

The names are `C3`'s (2026-12-23). `distance` and not `depth`, which in Manim is an object's extent along z. A layer is `C2`'s `P.Layer`; `at_distance` makes any group or shape one. There is one camera class, and the scene's is `scene.camera`, with `look_at`, `distance`, `azimuth`, `elevation`, `fov`, `focus`, `aperture` and `frame`, all of them values that may change or follow others.

## The rules

**1. A layer keeps the look it was drawn with.** An author lays everything out in the frame's 8 units, as now, and gives a layer a depth. Seen from the camera it was laid out for, everything has the place and the size it has without depths; a layer twice as far away is a plane twice as large. (What is half transparent looks lighter, since layers mix as light.) So depth never disturbs a composition. The camera meant is the opening one, or the one at a moment the author names, so that a later composition is laid out like the first. This distance is where the layer is laid out: a constant, and the only thing that sets its scale. **Moving a thing to another distance is a movement:** it keeps its true size, so it grows, softens and passes others. What an author measures (`get_center`, `width`, `next_to`) stays in the layout's numbers, whatever the camera does. *(Rejected: true sizes, where a layer shrinks as its depth grows and the layout is redone for every depth.)*

**2. A thing with a distance is in the world. A thing without one is flat:** drawn over the world, sharp, in its authored colours, and moved by `camera.frame` alone. That is every drawing of today, in 2D scenes and over 3D, and adding a 3D object to a scene changes nothing about the others. What is also fixed to the frame, as a caption is, does not follow `camera.frame` either. **Passing from one to another during a film never jumps:** at that moment the thing keeps its place and size on the screen, and from then on it follows what it now belongs to. So `fix_in_frame()` after a play takes what the camera sees then, and `at_distance` after a play is laid out for the camera of that moment. Only its softness, and what stands before it, change at once.

**3. The camera carries a frame plane, 20 units ahead of it, where the 8 units are true:** a vertical angle of 22.6 degrees, about a 50 mm lens on a wide frame, and where Manim's 3D camera stands. Three movements:
- `camera.frame` moves the camera towards, away from and along that plane. For flat things this is today's pan and zoom exactly; the world, 3D included, shows parallax.
- *Travel* moves the camera and its frame plane together, so it can pass the hills, and flat things stay where they are on the screen. A 3D camera's pose (`look_at`, distance, angles) is this movement in full. There is one camera: its pose, then the frame's shift and zoom on top.
- *The lens*: a change of focal length, where everything grows alike, and a shift of the lens, which looks down or aside without turning, so that standing layers stay upright.

**4. Between layers depth decides what covers what; inside one, `C3`'s drawing order does,** and between layers at one depth. There is no third rule. `C3`'s order by a named object ([the core page](2026-12-23-c3-core-design.md), rule 5) asks that the two be at one distance on every frame on which it holds. A leaning layer is behind a standing one where it is farther and before it where it is nearer.

**5. A layer is a picture of its own, laid on what is behind it by its own blend mode, as light.** Its drawings mix with each other by their own rules. Laid on normally, adding (a sunbeam, haze) or multiplying (a shade, a shadow thrown on the wall behind), a layer needs nothing else to act on the world behind it. Light added between layers does not stop at white: two beams of 0.8 make 1.6, for the finish to work on. No drawing blends with another layer by itself.

**6. Focus is a place, and the aperture is a width in units.** Focus is a depth, a point or a drawing, and may move. `aperture` is how large, in the frame's units, a far point of light becomes when the frame plane is in focus; 0, the default, is no blur. A drawing at distance `d` with focus at `s` is blurred over `aperture · |d − s| / d`, measured at the focus. *(In f-stops the blur would need the scene's real size: a frame 8 metres high at f/2 has almost none, and one on a desk a great deal. Stops can be offered as a conversion that asks for that size.)*

**7. The shutter, then the lens, layer by layer.** A layer is added up over the instants of the shutter as it and the camera move, in as many instants as it moves pixels; that picture is blurred by the lens as it stands in the middle of the shutter; then the layers are combined. Two shapes that must stay joined while they move belong in one layer. The shutter is a choice per layer: a drawing held on twos does not move inside it, and *Spider-Verse* and *Wish* used little or no blur on drawn figures. In place of blur a layer may split its colours apart, by its speed or its softness; built after the shutter and lens themselves.

**8. A layer the camera comes close to grows, softens and fades out** over the last stretch before the lens, from a twentieth to a fortieth of the camera's `frame_distance` (1 unit to half a unit by default). It never vanishes from one frame to the next.

**9. 3D is in the same space, and what covers what is exact.** A layer stands on the plane that faces the camera it was laid out for. When the camera turns, it keeps facing the camera, as a painted tree does, or stays and is seen at an angle; the first is the default.

**10. A layer may lean.** A depth at its top edge and another at its bottom make a floor, a ceiling, a street wall or a table top. It moves in perspective, and its blur changes along it.

**11. A second camera is a value of the same kind.** A *view* is a set of things, a camera and a moment, shown through a drawing. A zoomed inset is a view whose frame is smaller; two views side by side are a split screen. The record, what a view shows and who builds it are on [the page about views](2026-12-25-views.md) (2026-12-25, `C7-media-assembly`): a view is a picture wherever a picture can stand, views show views, and only a circle is refused.

**The finish** (bloom, halation, grain, grade), where an author asks for one, covers everything but what is fixed to the frame, such as captions. The film contrast that 3D light gets by default stays on the world alone.

## What it asks of the renderer

- **Each layer is blurred by itself, before layers are combined.** What a sharp layer hides is still there when the thing before it goes soft, which a blur of the finished picture by its depth cannot give. A standing layer's blur is one shape everywhere.
- **A layer that only moves is drawn once and sampled** (`render-research`; its first trial of a push to 1.6 is 0.11 of 255 from exact frames on average, not yet looked at in motion). So what makes a layer's picture holds neither camera nor depth. A layer blurred by `r` pixels is kept at `r/4` to `r/8` pixels a cell, so a soft layer is cheaper than a sharp one, and a focus pull or a leaning layer mixes two blurred copies of a ladder.
- **A texture that keeps its size on the screen (paper, halftone) is put on when the layer is laid down,** not into its kept picture: the kept colours and the texture are read together, the texture by points fixed in the layer (Burley and others, 2024, used on *Wish*). So such a layer stays kept. A flat layer has one scale everywhere, so two sizes of the texture, mixed, are enough. Only a line that keeps its width in pixels is drawn afresh.
- **How a kept layer is read decides a slow pan.** In `cinematic-2d`'s test a bilinear read at one cell a pixel lost up to 28% of the fine contrast and got it back once every pixel it slid; a nine-cell spline at 1.5 cells lost 2%. The density and the filter are `render-research`'s; a slow pan that breathes is a failure of step 1.
- **There are several clocks.** The camera, each part of a figure, boil and effects hold their own times, and a kept picture is named by the held time.
- **3D without a cut that shows** (`C5-3d-content`'s objection: a surface cut at a layer's plane leaves half-covered pixels on both sides, and a thin line of background between). A layer that needs no blur is a card in the 3D pass, tested sample by sample. For a blurred one, all the 3D is drawn, the layer is laid on it, and what stands before the plane is drawn again on top, so on the cut the same surface lies under itself. Glass before such a layer is cut or refused by name. Shadows, sky and fill are always the whole scene's.
- **A soft floor spreads over the feet of who stands on it.** After a standing layer, the part of a leaning one that lies before it is laid on again where it is blurred, over the same floor, so that no cut shows. The prototype does this.
- **The lens works on light, above white too.** A small bright thing becomes a bright disc.
- **The still-overlay rule of `I4` stays** for flat things over sharp 3D. Over 3D that the lens has blurred they may meet the one finished value, as over motion blur.

**Blend modes above white.** Today's formulas hold up to white; beyond it `screen`, `overlay` and `soft light` turn over (2 on 2 gives 0). The rule: each colour is split into its part up to white and the rest. The formula takes the first parts, and the rest is added to the result (for `overlay` and `soft light` the backdrop's rest times the source's first part; `multiply`, `darken`, `lighten` and `plus` need no split, but `plus` stops at white today and must stop at the brighter of white and the backdrop). Checked on a grid from 0 to 4: equal bytes up to white, never negative, never darker for a brighter backdrop.

## What the shot showed

Shot 3 of `cinematic-2d`'s four (a square in Syene at noon: 70 drawn layers, a run of 13 metres through them, a 3D well with drawn hands on its rim), drawn by the prototype in [`spikes/c4-camera`](../../../spikes/c4-camera/README.md), whole and with each part left out; and shot 2, a lamp at night, for the light. The owner saw them in `cinematic-2d`'s set. What is an engineering result:

- **The draughtsman's layers landed on the camera without a change,** each given by a distance, a scale and the pixel at the world's origin. Layers moved by hand give the same movement, so the camera's gain is the work saved and the shared space with 3D, and the visible gain comes from the lens.
- **Drawn figures stay sharp under the shutter by default; scenery blurs** (told to the owner with the question, who had no objection). The blur ate a flying bird's outline and a child's face. An author may choose otherwise for any layer (rule 7).
- **Layers seen through the camera mix as light.** Mixed as displayed values, a dark leaf out of focus spreads far over the bright square behind it; as light it is thin at its edge, as through a lens. Between sharp layers no difference was seen. Text and diagrams, which are flat, keep today's mixing.
- **How light above white reaches a screen.** Holding the hue and paling it turned a flame white. Each channel bending towards the peak by itself, after a small part of the excess runs over into the others, takes a flame from orange through yellow to white and paper to white. Colours up to white pass unchanged on either screen. The formula, on linear light in the output's own primaries (so that a colour only `Display P3` can show is not taken for light above white), with white at 1, `P` the output's peak over white (1 on an ordinary screen, 1000/203 for `PQ`'s 1,000 nits), channels below 0 taken as 0: `o = max(largest channel − 1, 0)`; each channel gets `x = c + 0.035 · o · exp(−o / 40)`; then `x` up to 1 stays, and above it becomes `1 + (P − 1) · (1 − 1 / (1 + (x − 1) / (P − 1)))`, which is 1 where `P` is 1.
- **Glow needs true brightness.** A flame painted at 8 times white gave almost none, at 70 times a lamp's. So the guide must tell authors to give a light its brightness, and leave the glow to the finish. *For 3D light,* which passes through a look first, bloom starts from that look with a peak of 100 times white, for every output (`GLOWS_TO` in `spikes/c4-camera/film.py`): under a look that ends at a 1,000-nit screen's 4.9, a flame of 90 times white keeps a twelfth of its light and hardly glows, with 100 four tenths; between 100 and 400 no difference is seen. A lit wall gives more by that look than the screen shows of it, so what is spread is added, and what it spread is taken away, up there too: the picture goes up by the look's own shoulder, a grey's curve from this screen's peak to 100, and comes down again (`spreadShown` in `shaders/loop/finish_picture.slang`; the page says it exactly). So a wide even surface keeps its brightness, whatever that is; what lies beside a lamp nears the lamp's white and never passes it, so nothing burns out and no lamp is darker than its glow. Where there is no 3D, light is added to what is shown. *Paper is no lamp:* in a scene with 3D, what comes without a look (drawings, the page, solids that keep their colours) spreads only what is above white, though `bloom_from` lies lower for lit light. Otherwise a white page glows into the black words on it. *A lit thing begins to glow slowly* (`glowBegins` in `glow_source.slang`): of `t` above the level it spreads `t²/(t + 4)`. A sunlit floor is 1 or 2 above it and as large as the frame, a lamp 10 to 100: in proportion, the floor took a dark label before it from code 58 to 100; so it stays at 60, the lamps keep nearly all, and the wide scenes come nearer to the pictures that the judges and the owner saw (18 to 5 codes more than those in the brightest places of one, 6 to 1 in another).
- **Two choices keep a finish from dulling a bright drawing** (`cinematic-2d`'s finding on the first grade, where noon turned grey). Glow can come from all the light, as in a real lens, which veils the blacks, or only from what is brighter than a level; for ink on white paper it is the second. Contrast needs a pivot the author can move: about middle grey it lightens a bright picture, near white it keeps the paper white and deepens every colour below. And it needs a shoulder: as a power of the light, which it was in the 51st, 1.15 about a middle grey takes a sky at 90% of white to 99% and burns what is brighter. So above 1 it works on each channel's code as a share `t` of the brightest: `t / (1 − t)` goes to the power, with the pivot kept. It is as steep as the power at the pivot, falls to black in the same way, and takes nothing to white. The twelve authors' S-curve, 35% of a smoothstep over the codes, is this at 1.175 about 0.214, within .005 of a code's full range. All of them, exposure too, move during a shot.
- **A blinding light needs a veil, `glare`** (`science-animation`'s star, 420 times white: without one it is a paper disc that ends in black, the largest loss of that shot). At `a` degrees from light of `E`, in multiples of white times steradians, `10 E / (a² + 0.25²)` is added, the eye's rule (Stiles and Holladay). It starts from the light itself and not from the look with a peak of 100, only from what is shown brighter than white, and is given the 3D's look by itself before it is added. In a drawing without a camera of its own the angles are those of the lens that nobody chose, 22.6° from top to bottom. Known: a light that leaves the frame takes its veil with it; a solid narrower than about four pixels flickers as it moves, by 13% from frame to frame at two pixels and 4% at four, since its own pixels do.
- **A small lamp in a drawing counts by the share of a pixel that it covers.** The overlay keeps codes, so a lamp a pixel wide that lies over four pixels is there as four quarters of its code, which as light is a few hundredths of the lamp, and its glow came and went by 36% from frame to frame. The bright part of the finish takes such a pixel's light as cover times the lamp's light instead: at the lamp's edge only, by how much less its neighbours have, and over empty ground only, since over something opaque the record no longer says what is lamp. The pixel itself is shown as before. The same dot then changes by 2%, one three pixels wide by .5%. *Left:* a small lamp over opaque ground flickers as before.
- **A point of light, `P.PointSource`,** is the way for whatever is smaller than a few pixels: a star, a far lamp, a spark. It has no size, only a strength, the light that reaches the camera, so it is as bright from any distance and in any lens. In 3D it is drawn as a soft ball of light 5 of 1080 parts of the frame's height across, whose edge moves smoothly over pixels; from 10,000 on it grows, by the root, in place of getting brighter, since a half-precision picture ends at 65,504. A drawing without 3D takes a radial gradient that is added in its place. Strength 1 is a white dot without any glare. It lights nothing: a lamp beside it does.
- **Darker corners, `vignette`:** with `q = x² + y²` in half widths and half heights, light is multiplied by `1 − k · smoothstep(.35, 1.9, q)`; `k` is 0.4 at 1, which leaves a corner 60% of its light, the middle of a side 85% and the inner part all of it. That is the middle of what twelve authors wrote by hand ([C5's reading](../ledgers/2026-12-25-c5-wide-set-read-by-a-director.md), "The finish"). It is a lens's, so it comes after the glow and before the grade, multiplies light and not codes, and has no edge anywhere. What is fixed to the frame isn't under it.
- **At noon, light above white shows little;** the lamp at night shows it.
- **Work asked for:** 4 screens of layers laid down in an average frame and 16 in the busiest, 2 screens blurred by the lens. Estimated on an L4, not measured: 5 ms an average frame at 1080p, 10 to 15 ms the busiest, four times that at 4K.

**The order of the finish,** agreed with `C12-package-shaders`: the composed picture, bloom, halation and glare, vignette, grade, an author's own effects, the bend of what is above white to the output's peak, grain, what is fixed to the frame, the output's codes. Effects read and return light that is not clamped.

## The finish in a package, and its words

Agreed with `C3` on 2026-12-24. The passes are built (`c4/finish`); this is what stands between an author and them.

```python
scene.camera.set(bloom=1, halation=1, grain=1)                       # 0, the default, is none; 1 the natural amount; 2 twice that
scene.camera.set(contrast=1.2, contrast_around=0.9, saturation=1.05)
scene.camera.set(tint_darks=P.TEAL, tint_lights=P.ORANGE, tint=0.15)
scene.play(scene.camera.animate.set(exposure=-2))
```

| Word | Default | In the record |
|---|---|---|
| `bloom` | 0 | the share of light scattered, 0.28 at 1; no more than 1 |
| `bloom_from` | 1 | the level above which light glows, white being 1; 0 is all light |
| `halation` | 0 | 0.15 at 1 |
| `glare` | 0 | as it is: 1 is an eye's |
| `vignette` | 0 | 0.4 at 1 |
| `contrast`, `contrast_around` | 1, 0.18 | as they are |
| `saturation` | 1 | as it is |
| `tint_darks`, `tint_lights`, `tint` | none, none, found by eye | three numbers for each: `tint` times what the encoded colour differs from its own grey. So only hue and saturation count, and a tint neither lightens the blacks nor greys the paper |
| `grain` | 0 | 0.0075 at 1 |
| `exposure` | 0 | stops |

- **All move in a play,** with 2D alone too. What is fixed to the frame is under none of them, so a fade to black by `exposure` leaves the captions, and its docstring says so.
- **`exposure` is the whole picture's:** 3D light is multiplied before its look, drawn light as light, the background with it. The bare property of that name on the core's camera node, which acts on 3D alone and which no script uses, isn't offered on `scene.camera`.
- **For a whole video** the same words are given once where `look` is given for the film; a scene's own win, word by word.
- **`scene.camera.finish = "film"`** says several at once, by a name (`SETS` in `python/palladion/core/finish.py`); a word said after it changes it, `None` takes it off. **Every picture of lit things starts with it** (the owner, 2026-12-26: `OF_A_LIT_SCENE`), as a scene that states no lamp starts with some. What has none of itself: flat drawings, solids that keep their own colours, and clean mathematics: something drawn from a formula or coloured by its values, and all else there to read it by (axes, lines, a plain floor, bodies as markers, a bare mesh at most a quarter as large). A model, an image, a shader, metal, a light of its own, a sky, mist, or bodies without a formula make a picture. The owner's "Clean on black", `examples/ripple`, is the measure (`lighting.clean_mathematics`, which the light a scene has of itself asks too). It is decided once, of the whole scene as it is handed over, what a later play brings included. *A page with an inset is a page:* where a view shows solids that the scene's own camera doesn't see at the start, or a filled rectangle as large as the frame lies over them, there is no finish. *Whoever has effects of his own on the whole picture finishes it himself* and gets none: they come after bloom, which would spread light that they were to replace, and grain and corners would be laid twice. *A nearly white bare page keeps its corners* (`lighting.on_a_pale_page`): darkened, they read as dirt and not as light that falls off, which they do on a ground, a wall or a dark page. One word said by the scene or its film replaces that word alone. Its numbers are the finish that two blind judges preferred to none in 7 of 8 scenes, matched on 24 frames of them. Its `bloom` is .5 because what 3D spreads is its light on a far brighter screen, laid on up there: at .5 a lamp in the dark glows as strongly as in the pictures that they saw, or a little more, and at 1 about twice as much.
- **A second camera** (`P.View(camera)`) refuses them by name until the first step of that page is in.

**The record:** a node of its own kind, `Finish`, which draws nothing and holds the numbers of the table's last column as properties; `Composition.finish` names it, at most one. So values, clips, tracks and reads work on it as on any node. The frame's description holds them beside the effects, where they are part of the frame's name; a frame whose finish changes nothing has the name, the bytes and the time of one without. The mark that a picture may hold light above white, and so has the bend, is one for the whole scene and not each frame's: a finish that fades in would otherwise start the bend with a jump.

## Order of building

1. Standing layers with depth, `camera.frame`, travel, aperture and focus, 2D alone.
2. Leaning layers, and 3D in the same space.
3. Views, by [their own page](2026-12-25-views.md).

## Open, with who decides

| | |
|---|---|
| A lamp for layers: from their distances, the shadow one throws on the next is one more read of its kept blur, by `cinematic-2d`'s derivation | `light-transport`, with these distances |
| Haze that thickens with distance: one colour and one length for the scene | step 1, if the shot shows its worth |
| A camera that breathes like a held one | later, an animation helper |
