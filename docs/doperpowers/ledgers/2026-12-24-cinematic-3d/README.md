# Cinematic 3D study: scripts and authoring records

The report is `../2026-12-24-c5-cinematic-3d-study.md`. Pictures, clips, models and generated textures are on the MacBook in `~/.local/share/palladion-cinematic-3d/`.

- `src/kit.py`: scenes, motion, lens, lamps, materials and the engine's own light rules emulated, inside Blender 5.2 (Cycles). `run.py` draws a shot; `look.sh` and `stills.sh` draw a few frames or one frame of each variant on another machine; `farm.py` draws whole clips there.
- `finish.py` puts linear pictures through `spikes/c4-camera/film.py` (copy it beside).
- `shot3.py`: inside the clock. `diff.py`: the distance between two pictures (OKLab after a small blur, as in the 3D light study).
- `notes/`: how each model, motion and light was come by, and what it cost.
