# Between paintings: how a figure goes on from one whole painting to the next (a trial, under way)

Goal: a figure that exists as a row of whole paintings moves continuously between them at any frame rate, every frame painted, with nothing doubled, swimming or half clear, and little work by hand.
The trial: the wiped forearm (0:10 to 0:14.6) and the girl's run to the bucket (0:24) of the film "Light comes in lumps", with its painted in-betweens and from its keys alone.

What the first pictures say (27 December):

- **A learned interpolator** (RIFE 4.26, pair by pair) is good where neighbours are near each other: the strokes of the cloth, most of the girl's run with the painted in-betweens. Where an arm crosses the body in one step (`s_w3` to `i_w3_w4`, `s_w4` to `i_w4_w5`, and every such step from the keys alone) hands and forearms go half clear or vanish for two or three frames.
- **The paint carried along a dense match** (RoMa v2, 0.9 s a pair on the card; `carry2.py`) keeps the painting's own strokes at full sharpness, and has the two in register only if every place knows where it lies in both; drawn from each side separately it doubles by 5 to 10 pixels. It fails at the same steps, as doubled limbs: there the match has nothing to hold on to. How sure the match is says beforehand which steps these are.
- **A video model held to the paintings** (LTX-2.3, open weights, 26 GB of the card, 3.5 minutes for two seconds) holds each painting and jumps to the next where they are closer together than 8 of its frames. It needs time of its own between two paintings (16 to 24 frames), of which the film takes what it needs: runs waiting.
- The figure is cut out without a hand by an open matting model (BiRefNet), on all 13 paintings of the smith.

Next: the video model with its own time between paintings; then its frames only as the guide of where everything is, and the paint from the paintings.

`tools/` is the trial's code as it stands (not part of the package).
