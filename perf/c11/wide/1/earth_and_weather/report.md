**Shows:** two black holes circle over a mirror-dark sheet of space-time, bend each other's light and merge at 4.3 s. The ripple runs out; the camera falls back and finds the Earth riding it.

**Wanted, not done**
- The library's own 3D (solids, lamps, camera). The guide has nothing for light bent by gravity, and I didn't try mixing the two. Everything is one ray tracer in `look.slang`.
- A real Earth: no map ships, so I typed coastlines by eye.
- Volumetric gas: nothing in the guide; the discs are flat.

**Faked or computed myself**
- Lensing (two single-hole pulls added, not relativity's solution), orbit, waves, reflections, stars, galaxy, clouds, glow, tone curve, motion blur (1/120 s).
- Invented for drama: the flash, the gas ring, wave height, the Earth's 24% stretch, every scale.

**Still poor**
- Magnified grid lines kink and smear above the holes.
- Fine moiré where one hole passes behind the other (1.5 s); the thinnest light ring is dotted.
- The Earth is soft, its Sahara blotchy.
- The holes' insides glow faintly brown.

**For whoever renders it**
- Lint: 0 errors, 2 `SHADER_ADVICE` warnings: very heavy, "a Mac may refuse a wide one". Not tried there.
- Frames took 6–80 s on processors. The daemon aborted once ("starved", loaded host); the rerun passed.
- I saw stills and strips, never the film playing. After the last edit (fainter reflections from 4.8 s) I checked only 5.4, 7.0 and 7.9 s.
