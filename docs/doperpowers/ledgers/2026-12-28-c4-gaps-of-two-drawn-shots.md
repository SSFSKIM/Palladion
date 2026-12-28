# What still stands between the engine and a cinematic drawn world

A record of 2026-12-28. The crops it names are in `~/.local/share/c4-market/gaps/` on the MacBook. From two shots written with the public words alone, `examples/market/scene.py` and `examples/clockmaker/scene.py` on
`c4/market-shot`. In the order of what each costs the picture. "Theirs" says who has it already.

## In the picture

1. **Light that falls on drawings.** A lamp in a drawn world lights nothing. Every lit surface of the room is worked out by
   hand: a colour for each thing (`lit`, `shade`, `across`), a sheet that multiplies over each wall (`light_on`), nine
   shadows on the boards drawn as polygons with soft edges (`cast`), the moon's four panes laid out by their slant. So nothing
   answers when the flame flickers, the lamp moves, or somebody walks through the light. Crop: `light-by-hand.jpg`.
   *Where it stands.* No drawing has this light today, on a plane or on a card. A card in a 3D scene can be lit, in full, by each lamp:
   plain fills alone, no shadow falls on it and it throws none. A drawing on a plane or upright in a drawn world is ink. The design
   for both is C12's, `docs/doperpowers/specs/2026-12-26-c12-drawings-in-the-light.md` (on `c12/cards-lines`; only its rule 3 was tried):
   the light on a sheet is a picture of its own in the sheet's coordinates, asked of the 3D lamps at places on the sheet.
   *What a plane lacks beside a card, once that is built:* (a) its place in the lamps' space: the planes' maps go straight from the drawing
   to the pixels, though the camera and the plane's turn, which give the place, are in the frame; (b) its picture is mixed as shown
   colours over what is behind it: the light has to be multiplied in linear light before that, which its cells of 8 bytes, light times cover,
   already allow; (c) a word that it is lit, and lamps in a scene of drawings alone, which draws no 3D view now; (d) its sheets
   among what a ray meets, for the shadows it throws. The upright layers need the same four, and hold most of the room.
   *Which way:* planes should take the light, and their drawings should not become cards. A plane has what a card has not: a disc of its own at each
   place out of focus, covers that meet, an order by place, feet on a ground. The light picture doesn't ask who shows the sheet, so one
   primitive serves cards, planes and upright layers, and only its reading is written twice.
   *Order by what the room gains:* pools of light, the shadows that drawings throw (the panes with them), then drawings round to the light.
   Belongs to: C12-cards (the light picture), C4's planes (its reading), C2/C5 (the words).
2. **Surfaces that share an edge, out of focus.** 24 flat sides make the well's wall. Blurred, the white square shines
   through it, and blocks with hard edges stand in the blur; sharp, a thin light line shows at some joints. Each side's cover
   is laid on the next as if they had nothing to do with each other. Every box, book, house and door is this case.
   Crops: `joints-blurred.jpg`, `joints-sharp.jpg` (approved left), row of 8 frames `../out/m1/well-row.jpg`.
   `shaders/world2d/world_lay.slang`, `cpp/render/world2d/src/planes.cpp`. Theirs: a55b, 53rd.
3. **A bent surface for a drawing.** Round things (well, pillar, jar, tent) are built of flat sides by hand, in about 20
   lines, and an outline that follows the form where it turns away from the eye is worked out by hand from the camera's
   path (`sides` in the market). The general thing: a drawing laid round a cylinder, or on any swept curve, which is cut where it
   turns away, and an ink line on its silhouette. It would remove no. 2 for this scene as well.
   Belongs to: the page of the plane words (`docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md`).
4. **Parts of a layer that move by themselves have no motion blur.** A group that moves as a whole now has it
   (`c4/group-smear`); two parts that go different ways inside one layer stay hard. The room's moth beats its wings so, and
   every walk drawn in paths will. The way out is a layer for each part.
   Crop: `parts-in-a-layer.jpg` (one layer left, a layer each right; same speed). `cpp/eval/src/frame_layers.cpp` (`together`).
5. **Light that moves on a painting.** The sun's net on the well's inner wall is 16 finished drawings, because the pattern
   lives outside the drawing. A paint that adds light through a moving picture or field, inside one drawing on a plane, would be 3
   lines. Crop: `light-in-the-well.jpg`. Shader paints (C3) on planes are the likely answer; not tried on a plane.

## For the author

6. **Pictures cost the wait.** Mended on `c4/pictures-as-files` (for the 54th). A package names a picture's file, which lies in the blob
   store, and the renderer reads it when a frame first shows it. The market (1,530 pictures), files against pixels: package 67 MB for 1,632,
   and 266 MB once in the store; built again after an edit 9 s for 23 to 27, with 0.6 GB of memory for 7.8; opened in 1.2 s for 2.4, with
   0.25 GB for 1.8. The opening's difference was reading and hashing 1.6 GB; what is left is working out when each value changes.
   48 paintings of 4K: built again in 1.2 s for 12.6. *Stays pixels:* arrays, pictures with their colours turned over, glTF textures. Packing
   the market's three arrays with zstd would save 39 of 55 MB and cost 0.3 s of every build: not worth it. Next would be an `ImagePaint` made from
   an array, as a file of the store.
7. **Paints on planes.** Built, on `c4/planes-paint`, for the 53rd: pictures, gradients, soft edges, blurs, shadows and groups lie and
   lean; against the exact renderer a mean of at most 0.4 of 255, sharp, out of focus and in a travel. Still refused there: a shader's paint, and
   a part brighter than white inside a drawing. *Left:* where two planes go through each other out of focus, each cover keeps to its own side of
   the line, but its colour is the pixel's mean, so a pattern's hidden part mixes in (up to 34 codes on that line, against the exact renderer).
8. **The plane words.** Not in the SDK this branch stands on; `examples/planes.py` stands in. Built on `c4/planes-words`; both
   scenes are being taken over on `c4/market-words`. Theirs: abd6.
9. **A sheet over the finished picture.** Paper is a drawing that multiplies. It is refused fixed to the frame ("blends with
   it by Multiply, which is not built") and lying flat over the world ("a flat drawing blends otherwise than by Normal or Plus with a
   layer in the world"). A shader does it in 15 lines (`examples/market/paper.slang`). Both refusals should end: "a sheet that
   multiplies over the finished picture: `P.ShaderEffect`, see examples/market/paper.slang".
   `cpp/eval/src/frame_layers.cpp:573`, and the finish's refusal.
10. **Curves through data.** A camera path or a flipbook with gaps given frame by frame takes `X.SampledTable`, `X.sampled`,
    `X.clip`, a clock in frames and a rounding guard, by hand (`over_time`, `filled`, `painting` in the market). One word that takes a list
    and a rate would do: for a value, and for which drawing shows and when none does.
11. **`palladion encode` leads astray.** With `PALLADION_FRAME_PATH=loop` it says "unset the variable for this command"; without
    it the same scene fails with "a FrameSnapshot holds no ... ImagePaint". `palladion master` is what works, and neither text names it.
12. **Refusals that print the whole thing.** `lay_flat` on a floor of boards prints about 3,000 characters of `<Rectangle>, <Line>`
    before its advice. Told to abd6.

## In the engine's speed

13. **What a frame of layers in the world costs.** The room, 1080p, alone on an L4: 58.7 ms a frame became 17 (`c4/layers-evaluated-once`,
    `c4/shutter-asked-once`, in the 54th). The card works 11.9 ms of it at 1080p and 38.7 at 4K, where it is the limit. What lies on planes is drawn anew in every
    frame though it stands still: 3.5 and 11.5 ms of those, which kept planes are for (`c4/kept-planes`, a draft).
    The market, 192 frames with the shutter open, whose pictures went to the card with every frame: 83 ms a frame became 20.5 at 1080p and 81 became
    54.6 at 4K, the processor's 495 ms became 150 and 217 (`c4/planes-pictures-kept`, `c4/picture-groups`, for the 55th). At 4K the card is
    the limit: laying the layers in their tiles takes 28 to 30 ms of it, drawing what changes and what lies on planes 10.4.
14. **A formula that sums many terms is walked node by node.** `examples/open_sea`: 21 ms a frame of describing, nearly all in the formula
    interpreter (`cpp/eval`, `Run<ValueD>::node`), for one boat that floats at one place. Each moment of the shutter it runs two loops, over
    951 and 900 waves, of 52 and 40 nodes: 85,000 nodes a moment, 8 moments a frame, 31 ns a node. The terms don't depend on each other but for the sum, so the loop
    could run eight waves at a time in lanes as `eval/lanes` runs other programs, or the sum be a node of its own: a sixth to a tenth of the time.

## Mended on the way (on this branch, own commits)

- Bloom was refused in frames with planes, though no 3D moves in them (a2f0812cf6, `cpp/render/source/src/package.cpp`).
- `pld-source-2d` now draws layers in a world with a shutter's angle, so their cost by node can be read.

## Thought to be a gap, and not one

- "A multiplying sheet leaves a rim of unlit paint where it shares an outline with its surface": two tests on today's head, upright and
  on a turned wall, show no such rim (`../out/g/rim.jpg`, `../out/g/r.jpg`).
