# Study 11: light by paths on one L4 (spike)

Asked by `docs/doperpowers/specs/2026-12-24-c12-3d-picture-design.md`'s holder. Outside the engine; nothing here is landed. The page is written to `docs/doperpowers/ledgers/`.

- `stage.cpp` (`pld-film-stage`, built with `tests/reference/scene`): a package's frames as plain arrays, through C9's exact reader. `scenes.sh`: the example scenes. `variants.py`: another light on a stage (`dusk`, `sky`).
- `gpu.h`, `light.cpp` (`pld-film-light`): the program. `scene.slang` rays, material, lamps; `light.slang` a path, converged pictures, rays a second; `film.slang` frames that share light.
- `go.sh ALIAS [--timed] '$FL stage/NAME WxH out/NAME COMMAND...'` sends, builds and runs in line for the card; `films.sh` runs films of one stage and `judge.py`; `show.sh` fetches pictures of one frame side by side with their error.
- Commands: `truth:`, `rays:`, `film:`, each described above its function in `light.cpp`.
- Stages: `palladion-eng4:~/c1/film-light-data/stage`, `palladion-l4:~/film-light/stage`, `l40s:~/film-light/stage`.
