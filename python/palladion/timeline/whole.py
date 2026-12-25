"""What can be made only once a scene is whole, since it depends on all that the scene holds: a sheet of water lies before
the camera, wherever the script has put that in the end.

A kit that makes such things adds an object to `MAKERS` as it is imported. As a scene is handed over, for its film and for
every still of it, `begin(scene)` is called first, when handles and lamps may still be missing from its tree, and `place(scene)`
once the tree stands and before the timeline is compiled into it. `settle(scene)` comes last, when every clip is written: it
may put nodes of its own into the tree, which leave it again with all that the compile wrote. All are called again at the
next hand-over and give the same then. `done(scene)` follows when the wire is written or was refused."""

from __future__ import annotations

MAKERS: list = []


def begin(scene) -> None:
    for maker in MAKERS:
        maker.begin(scene)


def place(scene) -> None:
    for maker in MAKERS:
        maker.place(scene)


def settle(scene) -> None:
    for maker in MAKERS:
        maker.settle(scene)


def done(scene) -> None:
    for maker in MAKERS:
        maker.done(scene)
