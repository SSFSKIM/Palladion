# walking_skeleton

K9.a's walking skeleton: one equation and one disc, through the daemon, in 2D only.

Building its package needs a built `palladiond`, because the build runs as the daemon's `build` job. The default is `build/release/bin/palladiond` from `tools/env cmake --build --preset release`; `$PALLADION_DAEMON` names another one. With that, run under `tools/env`:

    python3 examples/walking_skeleton/scene.py --out <dir>

This writes `<dir>/scene.pldn` and `<dir>/report.json`. `--sheet` and `--render` add a contact sheet and raw frames. The client starts the daemon if none is running. The scene names no blob, request or lock directory, so it needs no blob store and no project file.

`picks.json` lists the pixels the gate's `replay` job checks with `palladion pick` (`examples/tools/replay_check.py`).
