"""The wire of one frame (`compile.wire`'s `at`), for a picture while a scene is being changed.

The compile decides everything over the whole timeline, as always: the order of events, who is
on the scene, what is held. Then, instead of every node and clip, it writes those that the frame
at `at` reaches. The rest of the compile, the wire, the build and the frame then handle only
those, and a clip's functions are traced only where one is read (`core.nodes.deferring`).

What a frame reaches is `core/reach.py`'s to say.

**What is left to the whole compile.** The passes that only refuse or warn (`CHECKS`), and any
error in what the frame does not reach. So the whole scene is compiled as well, and its answer
stands: the runner has a copy of its process ask for the frame (`runner/first.py`), and compares
the render key, a hash of the values drawn, with the whole scene's."""

from __future__ import annotations

from palladion.core import lighting
from palladion.core.reach import ALL, Reached, interval_frames
from palladion.mobject import inset
from palladion.mobject.animate import RoleBox

from . import moments
from .trails import TraceNode, _tree

CHECKS = ("_check_clocked", "_check_conditioning",
          "_refuse_following_functions", "never_on_screen", "check_solve", "_comes_back", "_say_what_comes_back")


def _left(*_args) -> None:
    """A check left to the whole compile."""


class OneFrame:
    """The compile's one frame, at `at` seconds."""

    def __init__(self, compiler, at):
        self.compiler, self.at = compiler, at  # a Fraction
        for name in CHECKS:
            setattr(compiler, name, _left)

    def reads(self, changed: list) -> list:
        """The read targets of what the frame reaches (`PresenceMixin.trackers`). `changed`: the trackers of the scene's theme
        that an animation changes, all needed whole: what names a token is put to them when all is decided (`theme.tokens.settle`),
        and goes on with them after the animations that the frame is past (`themed.py`)."""
        core = self.compiler.core
        frames, end = interval_frames(core, self.compiler.table_frames, self.compiler.known_frames)
        at = max(min(int(self.at * core.frame_rate), end - 1), 0)  # one of no length has its first frame
        self.reached = Reached(core, frames, at, traced=(TraceNode,), drawings=self._drawings)
        self.reached.shown()
        view = self.compiler.s.__dict__.get("_view")  # the camera's group: whether it moves is read from its clips
        if view is not None:
            self.reached.need(view, ALL)
        if core.background_of is not None:
            self.reached.need(core.background_of, ALL)
        if inset.views(core.root):  # what a view sees, at whatever moment
            for n in _tree(core.root):
                self.reached.need(n, ALL)
        for n in changed:
            self.reached.need(n, ALL)
        self.reached.run()
        return self.reached.targets

    def _drawings(self, read) -> list:
        """Where a live box follows a Transform's result, the lens chooses the drawing after this."""
        lens = self.compiler.__dict__.get("lens")
        if lens is None or not isinstance(read, RoleBox):
            return []
        return [n for v in lens.versions() for n in (*(d.node for d in v.drawings), *(h.node for h in v.displayed))
                if n is not None]

    def leave_the_rest(self) -> None:
        """Takes out of the scene's tree what the frame does not reach."""
        view = self.compiler.s.__dict__.get("_view")
        token = lighting.WRITTEN.set(moments.written(self.compiler))  # as in the film, whose light is decided with every moment written out
        try:
            self.reached.leave_the_rest(self.compiler.core.root, *([] if view is None else [view]))
        finally:
            lighting.WRITTEN.reset(token)
