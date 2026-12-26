**Shows:** a big rabbit sniffs a giant dandelion clock. A seed lands on his nose, he sneezes, the seeds catch all over his fur, and wind lifts him over an evening valley. The moment and his design are my invention, not the film's.

**Wanted, not shown**
- Lens blur: "camera.aperture… of a 3D scene… is not built yet".
- Grass lit through by a shader: "only surfaces of the engine's own material can be copied yet".
- Contact shadows: with a shadow-casting sky, or a fill light, the renderer died ("palladiond went away"). Cause unproven: it also died without them.
- A skinned body: the guide has nothing for bending a 3D mesh, so his limbs are rigid pieces.

**Faked or computed myself**
- Meshes, acting curves, ear springs, seed flights.
- Fur: tens of thousands of copied hairs.
- Sky, haze, river, bloom and sun rays are shaders.
- Copies can't read sampled tables; trackers pass those values.

**Risk for the final render:** crashes were intermittent. 5.3 s failed once, then rendered after a change to the mouth only. Strips of 7 and 12 frames often failed; after I thinned the grass, all six 3-frame strips passed. Render in short pieces.

**Not checked:** I saw stills and short strips, never the whole shot moving or the master preset's motion blur. The checker reports nothing.

**Still poor:** smooth arms and ears beside a furry body; scarf ends cut through his fur; toy-like trees; the river looks like a road.
