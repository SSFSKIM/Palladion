# Relaxed math on Metal: how it is measured

This branch never lands. Its three commits before this one let a program take a module's Metal text from a directory
(`PALLADION_GPU_MSL_DIR`), any preset (`PLD_PRESET`) and films of 60 frames a second, so that one build draws a film with safe and
with relaxed math. The change itself is `c12/n2-relaxed-math`; its pull request says what is done and what is open.

- `pool-branch.sh`, `pool-packages.sh`, `deliver.sh`: the pool's builds, tests, packages and texts, and their way to the mini.
- `pool-closedform.sh`, `cf-wait.sh`: the closed forms on an L4, and their frames' way to the mini.
- `mini-turns.sh` (`queue`: `builds`, `timed`): `turns.py` draws Classroom without light by three builds in turns, `rates.py` times
  steady stretches with relaxed math off and on, `films.py` whole films.
- `mini-tests.sh` (`queue`: `build`, `first`, `rest`, `suites`): the branch's own checks; `pictures.py` compares every film's
  frames, `suites.py` runs the failed GPU suites beside the base's build.
- `first-base/`: the records taken on c6a7743ce9, before #1173 changed the solid surfaces' shaders.
