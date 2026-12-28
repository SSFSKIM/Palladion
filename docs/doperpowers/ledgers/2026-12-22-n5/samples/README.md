# Sample films of the kept layers

What `2026-12-23-n5-kept-layers-design.md` times. Each is built as any scene (`python3 NAME_scene.py --build --out DIR`), and `pld-source-2d DIR/*.pldn OUT.json FRAMES WIDTH HEIGHT passes hardware 13 16 8 0 coverage2d frames` times it, with `PLD_LAYERS=0` for no kept layers. `pld-scene layers` says what each frame keeps.

| the page's name | made by |
|---|---|
| `painted` | `painted_scene.py` |
| `pan24`, `push8`, `push20` | `many_scene.py` with `LAYERS=24 FORMS=10`, `LAYERS=8 FORMS=6 PUSH=1`, `LAYERS=20 FORMS=10 PUSH=1` |
| `fade8`, `fade12`, `iris8` | `shots_scene.py` with `LAYERS=8`, `LAYERS=12 FORMS=8`, `LAYERS=8 IRIS=1` |
| `shade12`, its shades in layers | `shade_scene.py`, `shadeL_scene.py` |
| shapes of one kind over kept layers | `over_scene.py` with `NUM`, `KIND`, `BLEND`, `WIDE` |
| twelve layers of one kind of paint | `kinds_scene.py` with `KIND` |
| figures between painted planes | `actors_scene.py` with `PLANES`, `ACTORS`, `SOFT` |
