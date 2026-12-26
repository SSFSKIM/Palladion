**The shot.** An ox's head is cut into sandstone, chips flying. It turns into the Phoenician aleph, the Greek alpha and a Roman A, its older forms left worn in the stone, which becomes marble. Night falls, light runs through the A, the camera rises, and the world's scripts light up to the horizon.

`scene.py` needs `ox.py`, `signs.py`, `city.py` and `stone.slang` beside it.

**Wanted, not shown**
- Real depth of field. `camera.focus`: "of a 3D scene it is not built yet". I blur the picture's edges instead.
- Signs that light their neighbours. The guide has nothing for it; halos and street light are shader formulas.
- Sparks in my own material: "only surfaces of the engine's own material can be copied yet". They use its emission.
- Dust with volume. Nothing in the guide; it is painted on the stone.

**Faked or computed myself**
- The cuts have no geometry: a shader traces their depth and shadow on a flat slab.
- All 64 signs, drawn as strokes from memory; I didn't try the library's text.
- Haze, sky, stars, chip flight, sun path.

**Still poor**
- Cuts lit along their length look like feathers (about 2 s and 3 s); chips look like small polyhedra.
- Some signs are simplified; readers of Tamil or Tibetan would notice.
- Wide frames are heavy: the renderer's 20 s watchdog stopped two on the busy host before I cheapened the shader.
- I judged stills and strips, never playback.
