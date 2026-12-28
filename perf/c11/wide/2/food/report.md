# Five days on the counter

**Shows:** green tomatoes, bananas, an avocado and pears on a kitchen counter, a pale strawberry in front. One window's light sweeps over them day after day; everything ripens. The fifth day slows, its sun reaches the strawberry last: still pale. Its stalk sinks.

**Would have shown, and didn't**
- Ethylene drifting through the sunlight: the guide says nothing in a light shaft throws a shadow into it, so I didn't try.
- Light really passing through leaves and flesh: nothing in the guide.

**Faked or computed myself**
- Depth of field ("Solids have no lens yet"): a frame shader that works out depths from planes and balls and the strawberry's outline, computed beforehand.
- Light inside strawberry and leaves, as emission; for it I computed the window's shadow a second time.
- All fruit: numpy meshes, own shaders and noise.
- Hairline gaps of sun appear in the window wall's shadow. On strawberry and avocado I bend normals to hide them.

**Still poor**
- Blur edges are slightly wrong round the pears' necks.
- Leaf edges show stairs at 1080p; a leaf's shadow leaves a grey patch on the strawberry.
- Wood grain looks stretched near the camera; bananas are waxy.
- A few hairline gaps may remain.

Judged from stills and strips, never as playing video. Checked with `--shutter-angle 180` in single frames, not with a master preset. Lint is clean. `scene.py` needs `fruit.slang` beside it.
