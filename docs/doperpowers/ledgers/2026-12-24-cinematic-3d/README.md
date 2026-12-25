# Cinematic 3D study: scripts and authoring records

The report is `../2026-12-24-c5-cinematic-3d-study.md`. Pictures, clips, models and generated textures are on the MacBook in `~/.local/share/palladion-cinematic-3d/`.

- `src/kit.py`: scenes, motion, lens, lamps, materials and the engine's own light rules emulated, inside Blender 5.2 (Cycles). `run.py` draws a shot; `look.sh` and `stills.sh` draw a few frames or one frame of each variant on another machine; `farm.py` draws whole clips there.
- `rows.py`: the same frames of several clips one below another, the sheet by which variants were judged; `share.py`: how much of the picture differs between two clips.
- `finish.py` puts linear pictures through `spikes/c4-camera/film.py` (copy it beside).
- `shot1*.py`: the storm (sea, ship, spray, sky; `shot1_calm.py` is the calm sea with the same ship). `shot2*.py`: the apprentice by candlelight (rig, acting, hair, cloth, room). `shot1_engine*`, `shot2_engine*`: both in Palladion. `shot3.py`: inside the clock. `shot4*.py`: the Earth that becomes a clock face, `shot4_engine.py` the same in Palladion. `shot5*`: the painted landfall, `shot5_paint.cpp` its painter, `shot5_engine*` the same in Palladion (`shot5_engine.slang` holds the painter's formulas as surface materials). `diff.py`: the distance between two pictures (OKLab after a small blur, as in the 3D light study).
- `notes/`: how each model, motion and light was come by, and what it cost.
