# Unfolding The Dragon

**The shot.** A dragon curve of light lies on a dark floor, seen from above: one strip, 4,095 creases. It rises and unfolds, leaving a lacquered sheet behind it, red on one side, ochre on the other. The camera comes down and round. At 6.1 s the strip is a straight line, the back of a clawed creature whose feet are the dragon curve; then light runs down into the claws.

**Wanted and not shown**
- Shallow focus. Refused: "camera.aperture acts on drawings that have a distance, and this scene holds solids, which have no lens yet."
- Thin paper with light coming through: nothing in the guide, so it is lacquer.
- The strip as a lamp with moving shadows: the guide has panels and far lamps, none along a curve.

**Faked or computed myself**
- The sheet, its normals and the strip at every frame (`dragon.py`). Creases stop at 85 degrees so that strands don't touch.
- The strip's light on the sheet, the gold lines, the light running down (`look.slang`).
- Bar sizes from a sampled table were refused (`NOT_DRAWN_YET`); I gave samples.

**Still poor**
- The black background swallows the floor's right side.
- Little happens in the last second.
- The glow brightens faintly along the frame's edge at first.
- With motion blur the moving cut brings the warning `BLUR_IN_STEPS`. Four blurred stills looked clean; I haven't seen it as video.

`scene.py` needs `dragon.py` and `look.slang` beside it.
