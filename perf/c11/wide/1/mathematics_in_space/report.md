# Unfolding The Dragon

**The shot.** A strip of printed paper, folded in half twelve times, opens crease by crease, each to a right angle, while the camera pulls away. Its 4,096 walls become the dragon curve; then fire runs along it.

**Wanted, not shown**
- Shallow focus. Refused: "camera.focus acts on what stands in the world, and of a 3D scene it is not built yet".
- Fire lighting the table and nearby walls: the guide has nothing on surfaces that give light.
- Paper glowing through like a lantern; the dragon mirrored in the table: nothing in the guide.
- Paper that bends: `Copies` only places, turns and sizes a rigid thing.

**Faked or computed**
- Folding, camera path, framing and the paper's print, in numpy.
- Fire: `node.emission`, found in the library's source, not the guide. Glowing floor tiles stand in for its light; a shader adds the halo.
- Lamps that grow with the strip.
- Gilded edges thicken with distance.
- Folds six to twelve appear only as each opens.

**Still poor**
- Walls pass through each other in most folds from the third on, clearest at 2–3.5 s.
- New layers show through old ones briefly as a fold starts.
- Fast parts show separate steps in the motion blur (4.4 s).
- From about 4 s the print is too small to read.
- I judged movement from strips of frames, never as video.

`scene.py` needs `paper.py` and `look.slang` beside it.
