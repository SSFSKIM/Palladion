# Hair's surface and its mass: notes handed on

From the work on lamps and on what lies over surfaces (branch `c5/surface-layers`). Nothing of hair is written yet: these are the choices made on paper and the places in the code that a hair surface would use.

**The function.** pbrt-v4's hair: a dielectric cylinder with tilted scales and a colour inside, the sum of what goes round it (R), through it (TT), through it with one bounce (TRT) and all the rest, each a product of one lobe along the strand (by its roughness and the scales' tilt) and one round it. Author's words: a colour (turned into absorption for the given roundness), a roughness along and one across, the tilt. State it first on the 3D light page for all the light, then the engine's faster form and what that leaves out.

**The faster form.** Under a ball or a sun R is close to a gloss drawn out by far across the strand, `drawnOverDisc` in `shaders/light/lamps.slang`. Under a panel `drawnOverRectangle` walks the outline of the half vectors. Neither knows TT or TRT, which hair lit from behind lives on. A strand is much narrower than a pixel, so the product round it may be averaged over the strand's width before any lamp is asked.

**Where it fits.**
- A kind of surface with kernels of its own costs other frames nothing: `Draw3::layers`, `Brought::layers`, `source::add_layers` and `cpp/render/view3d/src/layers_step.cpp` show the whole way from a word to a replaced module.
- All the light by paths is the judge. `shaders/light/ways_layers.slang` is what such a surface needs there: what it sends along a way, a way taken at random and how thickly ways lie. `cpp/render/light/tests/layers_gpu_test.cpp` has sums over panels and balls to hold a closed form to.
- A strand's direction comes as a mesh's tangents do (`cornerFrame` in `shaders/view3d/images.slang`).
- Mirrored rays (`shaders/view3d/mirror.slang`) share between pixels along a drawn-out lobe; hair is better without rays of its own there.

**The mass.** Light passed on from strand to strand is most of the colour of fair hair. A strand-by-strand answer won't do: what is wanted is how many strands lie in the way and in which direction, per cell of the thing's own space.
