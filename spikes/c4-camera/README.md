# The study of C4's camera and finish

A prototype outside the engine: Python with numba, on CPU cores. It drew the comparison the owner judges (`docs/doperpowers/specs/2026-12-23-c4-one-camera-design.md`, "What the shot showed"). Nothing in the engine uses it.

- `lens.py`: the camera, a layer over the shutter and through the lens, leaning floors, the finish, light above white on a screen.
- `stones.py`: shot 3's well, a real ring with drawn stones. `syene.py`: shot 3 from `cinematic-2d`'s layers, whole or with a part left out. `lamp.py`: shot 2's light and finish.
- `all.sh ART OUT` draws every version (about 25 minutes on 24 cores); `compare.py` makes clips, `crops.py` the sheet, `work.py` counts the pixels a frame asks for.
- `shot.py`, `well.py`: the first trial with stand-in drawings. `selftest.py`: flat colours pass the screen step unchanged; a layer's own blur against 1,500 samples over the lens.
- `film.py`: the engine's look for 3D light and its finish as one function over linear light (EXR) from any renderer, so that a target rendered elsewhere is finished as the engine would. Run in Blender's Python or with numpy and OpenImageIO. Within 0.65 of an 8-bit code of `lens.py`'s finish, and equal to `c4/pq-looks`' looks. Lens and shutter are the renderer's own: blades 0 (an even round disc), aperture ratio 1, f-stop = focal length in metres / the engine's `aperture` (the lens's diameter in units), shutter 0.5 that opens at the frame's start.
