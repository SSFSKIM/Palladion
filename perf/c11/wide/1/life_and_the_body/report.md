# The giant

**Shows:** a phage and other ordinary viruses drift over a hairy plain. The camera pulls back: the plain is one side of a virus the size of a bacterium. Its star-shaped gate lights, opens, and DNA streams out past the tiny phage, now a silhouette.

`scene.py` needs `build.py` and `look.slang` beside it.

**Wanted, couldn't:**
- Depth of field: "camera.aperture… of a 3D scene it is not built yet".
- My own material on `Copies`: "only surfaces of the engine's own material can be copied yet". So the fibres are merged meshes swaying in patches.
- Volumetric light, fog, translucency: nothing in the guide.
- Shadows from the sky, and more fibres: dropped after renders died at the host's 20 s limit. I never isolated the cause.

**Faked or computed:** all geometry; water haze, gate glow and translucency inside materials; shafts, bloom and floating motes as picture effects; camera path and projection; DNA motion.

**Still poor:** shafts are screen-space, so they cross things in front. Fibre tips are flat pink. Some viruses overlap awkwardly. The fastest passer-by shows slight stepping in its blur.

**Checked:** lint clean; stills, strips, two frames with 180° blur. I never saw it play as video. First renders after shader changes often crashed on the busy host; retrying worked.

**Beyond the brief:** I read SDK source under `python/palladion/`, not only docstrings; one search also printed lines from its shader tests. `emission` on copies came from there and `examples/solid.py`, not the guide.
