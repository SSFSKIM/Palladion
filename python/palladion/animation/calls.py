"""The producer of Manim's calls under `Scene(frame_clock="manim")` (V5's emitter head 2, cut
C0b's binding bullet): the release's order executed on concrete numbers, which
`schedule.Schedule.frame_calls` reads under that clock. A stub until head 2 builds it."""

from __future__ import annotations


def root_children(compiler) -> list:
    """The scene's root children as the compile flattens the root (the frame-clock plan's
    B2; `Compiler.root_child`'s rule): the root `Sequential`'s children, with a `Sequential`
    reached only through `Sequential`s from the root flattened into its children, each as
    played; a root that is not a `Sequential` is one child."""
    return _flattened(compiler)[0]


def _flattened(compiler) -> tuple[list, dict]:
    """`(kids, spans)`: `root_children`, and for each child of the root `Sequential` (as
    played, by id) the indices `[first, last + 1)` of the root children it flattens into."""
    from palladion.timeline.animation import Sequential, played

    kids: list = []
    spans: dict = {}

    def walk(seq) -> None:
        for c in seq.items:
            c = played(c)
            if isinstance(c, Sequential):
                walk(c)
            else:
                kids.append(c)

    root = getattr(compiler, "root_item", None)
    if root is not None:
        root = played(root)
        if isinstance(root, Sequential):
            for c in root.items:
                c = played(c)
                first = len(kids)
                if isinstance(c, Sequential):
                    walk(c)
                else:
                    kids.append(c)
                spans[id(c)] = (first, len(kids))
        else:
            kids.append(root)
    return kids, spans


def produce_frame(schedule, frame: int) -> list:
    """Every `(run, call)` Manim makes at `frame` under its frame clock (`schedule.Call`), in
    `seq` order."""
    raise NotImplementedError("the calls under Manim's frame clock are its producer's, not built yet")
