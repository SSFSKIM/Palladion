# The shots in Palladion itself: authoring record

Two engines: **today** = `main` at 971e68a2 (2026-12-24), **planned** = `c5/clean-set` at 61d5c6cf0 (3d-light's line: soft shadows, panels, sky, fill, glass, images; the older sky). Road: `run.py -- shot3 --export <dir>` (`to_palladion.py`, in Blender) writes `shot.json` + `shot.npz`; `engine_shot.py` is the SDK script that draws them, on both engines unchanged but for `LIGHTS=suns` on main. Agent's own time, 13:35Z begun: exporter 10 min, SDK script 20 min, first still 14:05, both whole clips (168 frames, 1920x1080) 14:22.

## Shot 3, walls in the order met

1. **A thing cannot be turned by a value (SDK).** `P.Group(...).rotate(X.sampled(...))` and `P.Mesh(...).rotate(a)`: "TypeError rotate by an expression (...) makes the points vary: build the path from expressions on an expression path (C3 AD6), constructed with `expression_points=True` ...". The advice is about 2D paths and leads nowhere here. Moving by a value works (`.shift((a, 0, 0))`). Way out: `palladion.core.Group(*nodes)` with `.rotation` = four samples of a quaternion. A wheel that follows a computed angle is the commonest thing in a machine; this was the only motion the shot needed. (`P.Rotate` with a rate function would do for one turn, not for data.) 5 min. *C5-3d-content, later the same day: taken on `c5/copies` from 981c287429 on (not run here yet).*
2. **No public word for baked motion (docs).** `X.SampledTable(0, seconds, rows)` with `X.sampled(table, X.time(), i)` is exact, fast and just right, and authoring.md names it only for "read a list at a moving index". Found by reading the source.
3. **No lamp in `P` (SDK and docs).** `from palladion.core import Light`, `P.Mobject(lamp)`. authoring.md on main says "Light is there without a word" and no more; how to state a lamp stands only in `examples/gearbox` and the class's docstring. The docstring is very good.
4. **No opacity on a mesh when it is made (SDK).** `P.Mesh(opacity=.5)`: unexpected keyword. `mesh.node.opacity` or `.set_opacity`. *C5-3d-content: `opacity=` comes with the next commit on `c5/copies`.*
5. **No exposure, aperture, focus or roll on `scene.camera` (SDK).** "Camera has no 'aperture': look_at, distance, azimuth, elevation, fov". Exposure by `scene.camera.node.exposure`. A lens blur does not exist on either engine: of all gaps the most visible in this shot, where nine tenths of a target frame are soft. `look_at`, `distance`, `azimuth`, `elevation` and `fov` all follow samples without trouble.
6. **Nothing from data can bend (engine and SDK).** The hairspring's shape a frame has no way in. Said again as a formula, `P.ParametricSurface` with the balance's angle in a `ValueTracker` that follows the samples: works, 576 x 24, smooth, exactly on the target's. Possible because the spring *is* a formula; a sail, a sleeve or a face is not.
7. **Main has no panels, sky or fill (engine):** "error NOT_DRAWN_YET: node 221 (Light "pane00") is a Rectangle light, which is not drawn yet; a Directional and an Environment are (Leave it out. ...)", one for each lamp, with the line. Model messages. Stand-in: a sun for each (window, candle, edge) with the lux that the panel gives where the camera looks, and an even light.
8. **At most 9 lamps that cast (planned engine):** "shadows: more than 9 lamps that cast; the present renderer would leave out the shadows of its lights, so it draws it only by name". It comes at the first frame, not at the build, and says neither which lamps nor what to do. The window's twelve panes became six, two by two; the crossbars in the mirrored window went with them.
9. **`c5/sky-key-views` and `c5/copies` still refuse panels at the build** (`check_drawn` in `cpp/eval/src/lights.cpp`), though their renderer draws them; only `c5/clean-set` lets them by.
10. **The fill nobody states drowns metal (engine's default).** See "What the engine does not get right", 1.
11. **Thousands of one thing on main:** no `P.Copies`; 6,000 specks and fibres of dust and the chain's rivets are merged into one mesh for each body. Cheap and no harm for a still thing.
12. **A picture must lie beside the script:** "ASSET_NOT_IMPORTED: ... is outside the project ... run `palladion-materializer import ...` first ... Put the picture beside the script". Clear; 1 min.

## What went well

- Both clips came out whole at the first try on the card. The framing and every part's place lie on the target's.
- Lamps in lumens and metres: a Blender panel of P watts is P lumens, colour for colour; with `exposure = -log2(1.2)` the engine's light is Cycles' own number for number, and the same `film` look. No tuning by eye was needed to compare the two.
- The build takes 1 to 5 s for 212 meshes and 500,000 triangles; a still at 960x540 on a machine **without a card** 10 to 30 s. That loop (edit, still, look) is much shorter than Blender's.
- Soft shadows, the panel mirrored in a polished disc, a jewel's light and highlight, the gilding's engraved picture and the spotted plate's normal picture are all there on the planned engine, by one word each (`color=P.ImagePaint(...)`, `normal=P.ImagePaint(..., spread="repeat")`).
- The scale: the clock in true millimetres (0.001) and as large as a house (1) are the same picture on main, once `P.Camera(near=)` is said.

## What the engine does not get right

Pictures: `notes/engine-repro/`. All on the planned engine unless said.

1. **The automatic fill** near panel lamps is so bright that polished metal, which mirrors it as one even tone, reads as grey plaster. `Light(kind="fill")` with a stated colour and .06 lux (warm, 1/.6/.32) is far nearer the target: window clear in the steel disc, dark walls. The clip uses that; `clips/shot3-engine-planned-automatic-fill.mp4` keeps the other. Told 3d-light, who mends the default.
2. **The fill's reach is 1.2 m, fixed.** The same scene in true millimetres is dark and blotchy, at 1 unit = 1 m flat and bright; .1 (reach 12 mm) was right here. No word for the reach. Told 3d-light. This is the one thing that breaks at the clock's own scale.
3. **Fast turns blur along straight chords** (both engines): the balance wheel turns up to 58 degrees in the shutter; rim screws become polygons, highlights straight lines over the round rim, on main the arm a dotted screen. `--shutter-steps 8` keeps the arc and shows eight copies, and took 4.4 s for a frame. `engine-repro/spin.py`. Told incremental-animation: goes into the design of the next blur.
4. **Square blocks with noise** where the blurred, lit wheel lies over other things (frame 152), and **a comb of ticks** along the lit edge of the arm in slow frames (frame 40): `engine-repro/planned-frames-94-95-152-40.png`. Told both.
5. **Thin polished edges sparkle:** the gold spring and bevels show as beads of light, no smoothing of a sharp highlight on small round edges.
6. **The software device dies** as soon as an environment or a sky is lit (`c5/copies`, `c5/clean-set`: "palladiond ... went away while running job frame"); known to 3d-light. Lamps and a fill alone draw.
7. On `c5/copies` 643851a115 the dust and rivets as `P.Copies` on turning bodies draw the same still as merged meshes (largest difference 2 of 255).

## What a viewer misses against the target, most seen first (my eyes, frames 14, 64, 100)

No lens blur, so everything is equally sharp and the eye has nowhere to go; metal doesn't mirror its neighbours, so shafts and collars are flat grey or brown where the target has bright and black bands; no bounced amber light in the depth of the case; the ruby is a red solid, not a stone; then patina and brushed grain, which could be baked. Geometry, motion, framing, colour and the look are the target's.

## Times (palladion-l4-spot, one L4, card shared with other jobs, so upper bounds)

| | today | planned, automatic fill | planned, final (images) |
|---|---|---|---|
| clip, 168 frames 1080p, default shutter, encoded, whole job | 35.7 s | 42.6 s | 29.8 s |
| = a frame | 212 ms | 254 ms | 177 ms (card 16 % busy) |
| a still, the daemon's "picture" (no blur) | 4 to 17 ms | 9 to 163 ms | 172 to 344 ms, 1.3 s the first |

Script 5 to 12 s (half of it reading and laying out 210 meshes), build 0.6 s, package 38 MB (81 MB with the pictures). These daemons were copied without the compiled Python parts, so the script's time is not the best there is. No timed run alone on the card was made.
The target costs 20 to 29 s a frame on the same card.
