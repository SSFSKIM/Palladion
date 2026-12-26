The shot is 49.4 s, one take. It needs `look.slang`, beside `scene.py`.

- 0–9: a caged lamp burns alone on stage; the camera circles it; a stagehand puts it out.
- 10–17: house lights come on, he wheels it off, the curtain closes.
- 16–29: the audience files in.
- 30–34: the house dims, footlights rise.
- 34–49: the curtain opens, a moon rises, a clown lifts a lantern where the lamp stood.

Lint is clean. I judged stills and strips, never the moving film.

Worked around:
- No depth of field: "camera.aperture… of a 3D scene it is not built yet".
- No shader on copies: "only surfaces of the engine's own material can be copied yet"; seats are plain.
- Copies can't follow "a formula with a sampled function"; crystals glint by time.
- `Copies` takes no list of functions: five tables.

Guide:
- It says a copy's light may differ, not how to give a solid light. I grepped the SDK source, beyond docstrings, and used `thing.node.emission`.
- It doesn't list reserved shader field names (`light`, `edge`).
- `VGroup` refuses meshes; `Group` isn't mentioned for 3D.

I also opened `then.txt`, and did nothing about it.
