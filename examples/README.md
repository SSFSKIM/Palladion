# examples

Real scenes, each `examples/<name>/scene.py`, run as
`python3 examples/<name>/scene.py --all --out <dir>` (the flags: `--help`). `SUPPORTED` lists
the ones the gate runs, with their flags.

A project's lock directory is one per (project, scene), and every example's script is named
`scene.py`, so two examples under one project file would share a lock directory. An example
that declares a request, references a file or keeps a lock directory therefore brings its own
`palladion.json` beside its `scene.py`, with a project id of its own.
`examples/palladion.json` is `foundation_seams`'s and is not shared; it stays where it is,
since moving it would re-key assets already paid for. An example that locks nothing needs no
project file.

`classroom`, `ripple`, `diorama` and `gearbox` are the four scenes 3D light is judged by: at time 0
they stand where the study's pictures do. Each keeps its lamps in one place, near the top (`ripple`
states none and takes the SDK's default set). They make their shapes and their moving camera with
`solid.py`, which is numpy and the core SDK. `SUPPORTED` does not list them before each has run on a
Mac.

`caught_star` is two solid figures who talk, in seven shots of one scene: it needs their files (`PALLADION_FIGURES`, "A solid
figure that acts" in the authoring guide) and draws on Linux, so `SUPPORTED` leaves it out. So does `behind_the_tag`,
a girl and a pot of earth in nine shots: its author had the guide and nothing else, and 47 minutes.
