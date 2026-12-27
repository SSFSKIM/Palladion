**What it shows.** Among the burning growth receptors of a breast cancer cell, an antibody drifts out of the light and takes hold of two. Their signal stops. Blue calm spreads over the whole cell as we pull back and hundreds more land. Files: `scene.py`, `kit.py`, `look.slang`. Lint is clean. I judged stills and strips, never the moving film.

**Wanted, and what stopped me**
- Depth of field: "camera.aperture … of a 3D scene it is not built yet".
- My material on the many antibodies: "only surfaces of the engine's own material can be copied yet".
- Tables inside copies: "a formula with a sampled function" is refused, so I fitted polynomials.
- Contact shade (`fill` light): 13 to 67 s a frame at 960x540 on the processors, and full size ended in "watchdog … aborting". I used `environment` light.
- Translucent flesh, light shafts, mist: the guide has nothing for them in 3D.

**Faked or computed myself**
- Focus blur: a shader guessing depth from balls that stand for the proteins.
- Haze, glow through flesh, bloom, grain.
- All meshes, the darkness in their folds, level of detail, culling, flight paths.

**Still poor**
- Thin sharp fringes round the antibody and nearest receptors, where guessed depth misses.
- Skin close up looks leathery.
- Landed antibodies are stiff; their hands go peach in haze.
- Some small proteins near the camera are smoother than their neighbours.
- Shapes are plausible, not from protein data.
