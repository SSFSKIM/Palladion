**The shot.** A bare tree of twisted copper wire stands in clear silver nitrate. Silver ferns sprout on one twig and blue sinks below. The camera draws back: the whole tree comes into silver leaf and the water turns blue. `scene.py` needs `water.slang`.

**Wanted, not shown**
- Real depth of field: the guide says "Solids have no lens yet". My shader blurs by place in the frame, so it ignores depth.
- Softboxes mirrored in the silver: by the guide, shiny things mirror a sky picture by height only. I used bands and lamps.
- Blue leaving each wire: the guide has nothing ready-made. My streams are noise in a box; I didn't try giving the shader the wires' places.
- Refraction, glass, a water surface: not tried.

**Computed myself.** Tree, wires, ferns, frost, and when each crystal is born (by distance, not chemistry). The first six ferns are placed by hand.

**Still poor**
- The far crown shimmers between frames. Rougher, broader crystals calmed it, but look more like frost than metal.
- The dye reads as streaks; a dark band lies at the horizon.
- The first ferns look too regular.

**For whoever renders it.** I saw stills and strips, never the moving film. At 1080p with motion blur, one end frame of an earlier, heavier version failed: "an admission of 4469030912 bytes … cannot fit". The same command then worked, as did the final version at 4.4 and 7.5 s. The queue refused 4K: untested.
