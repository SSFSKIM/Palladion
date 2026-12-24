# Study 11: light by paths on one L4 (spike)

Asked by `docs/doperpowers/specs/2026-12-24-c12-3d-picture-design.md`'s holder. Outside the engine; nothing here is landed. The page: `docs/doperpowers/ledgers/2026-12-25-film-light-study.md`.

- `stage.cpp` (`pld-film-stage`, built with `tests/reference/scene`): a package's frames as plain arrays (`stage.md`), through C9's exact reader. `scenes.sh`: the example scenes. `from_blender.py`: a Blender file. `variants.py`: another light, a body that slides, a closed lens.
- `gpu.h`, `light.cpp` (`pld-film-light`): the program; each command is described above its function. `scene.slang` rays, materials, clear things, lamps; `light.slang` a path, converged pictures, rays a second; `film.slang` frames that share light by place; `kept.slang` the light kept in cells, views from them, what goes unevenly between two views, the mirrored part, the picture put together. `kernels.txt`: what is compiled.
- `go.sh ALIAS [--now|--timed] '$FL stage/NAME WxH out/NAME COMMAND...'` sends, builds and runs in line for the card (env `NAME`, `LIMIT`); `films.sh` runs films of one stage and `judge.py` (codes); `seen.py` ColorVideoVDP; `show.sh` one frame of several films side by side with their error; `truths.py` converged pictures as .png and .npy.
- `denoise.py`: Intel's denoiser over films written with `aux=1`; `gather.py`: the noisy light of the frames about it laid on a frame before that.
- Env of the program: `PLACES` (parts of a pixel to a side that are developed each by itself, 4), `BOUNCES` (64), `LINEAR=1` (truth: writes the light too), `REFS`.
