**Shot (42 s, 60 fps, 16:9, silent)**
- **0–10 s:** Low glide along flooded middle terraces under cool overcast post-rain light: mossy fieldstone walls, bamboo spouts pouring synchronized droplets into concentric water ripples, wet stone steps, and a slate shelter with a warm amber lantern.
- **10–21 s:** Climbing arc past the stairway, shelter, and leaning pine as low golden sunlight breaks through (7–23 s), casting diagonal shadows and glinting off wet stone and pools.
- **21–33 s:** Crane pull-back unveiling nine curved flooded terraces, swaying crop shoots, woodland crest, drifting valley mist, layered misty mountains, and a clearing sky.
- **33–42 s:** Smooth settle into a poised high panorama.

**Limits & workarounds**
- Instancing custom shaders failed: `error NOT_DRAWN_YET: Mesh (node 35) wears a package's shader below Copies[crest_canopies] (node 34), and only surfaces of the engine's own material can be copied yet`. Merged static canopies into one `P.Mesh`.
- Surface reflections omit scene geometry; synthesized wall silhouettes and sky Fresnel in `TerraceWater`.
- Intermittent daemon drops (`palladiond pid ... went away while running job frame`) interrupted some full-frame renders; removing a local rectangle light reduced occurrences.

**Guide gaps**
- `docs/authoring.md` does not state that `Light` must be wrapped in `P.Mobject(light)` before `scene.add(...)`, or that `Light(kind="sky")` lights surfaces without drawing a visible sky backdrop (worked around with an emissive sky dome).
