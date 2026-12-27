**The shot.** A week on a kitchen counter in one camera move. Sunlight, window and leaf shadows and blue nights sweep over green bananas, tomatoes on the vine and an avocado, which ripen in turn. The camera lands on the strawberry, still pale.

`scene.py` needs `look.slang` and `lens.slang` beside it; its first run computes the lens map for 40–80 s. Lint is clean. I judged stills and strips, never the playing film.

**Wanted, not shown**
- The library's own depth of field: `SOLID_INVALID: camera.aperture acts on what stands in the world, and of a 3D scene it is not built yet`.
- Light through the strawberry's flesh and sepals: the guide says a material cannot "let light through".
- The strawberry wrinkling: a shader cannot "move the surface", and I found nothing for a mesh whose points change. Only its sepals turn and brown.
- Sunbeams in hazy air: nothing in the guide.

**Faked or computed myself**
- The lens: numpy works out blur widths for 30 moments a second, packed into one image; a filter spreads the picture by it.
- Dust, bloom and vignette, in shaders.
- Light under the strawberry's skin: emission that ignores shadows.
- All fruit shapes, surface patterns, and the paths of sun and moon.

**Still poor**
- The strawberry looks slightly like porcelain.
- Some of its sepals look cut off where they curl towards us.
- Tomato speckles are too even.
- At the end the bananas are a soft mass.
