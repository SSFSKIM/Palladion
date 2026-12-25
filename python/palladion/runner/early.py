"""`--at`'s picture without what the script plays after that moment, in the copy of the process that makes it
(`runner/first.py`): the frame is the one of the plays up to it.

- The copy leaves out of the timeline what starts after the frame (`wire`), so that less is compiled.
- It starts inside `Scene.play` once the plays reach past that moment, not at the script's end (`Early`). Only
  for a script of one scene and a command line that says all there is to know before `run`: the first scene
  made, no film, no `--scene`, `--rehearse` or `--blob-root`.

What comes later can still say something of the frame: a base edited late, a part of an equation that a later
play takes out, so that the whole of it is drawn in parts, a label placed clear of all that moves (`avoid`). So
it stays a first picture: the whole build says whether it was the frame (`Runner.frame_again`), and where it was
not, the script's next runs ask for that moment of the whole script (`Runner.first_frame`)."""

from __future__ import annotations

import os
from fractions import Fraction

from palladion.core.invocation import building, scene_script
from palladion.timeline.later import Ends, Unknown, leave_out_later
from palladion.timeline.scene import _made


class Early(Ends):
    """Counts the seconds a scene's plays last at the least, and starts the frame's copy once they reach past it."""

    def __init__(self, scene, flags, script, out):
        super().__init__(scene, flags.at)
        self.flags, self.script, self.out, self.last, self.plays = flags, script, out, Fraction(0), 0

    def played(self, item) -> bool:
        """Takes the scene's next item; whether there is more to wait for."""
        self.plays += 1
        try:
            self.last = self.end(item, self.last)
            if self.stretch:
                raise Unknown  # what is played later may say how long it takes
            if self.last < self.after:
                return True
            self._start()
        except Exception:  # noqa: BLE001 - nothing here is the script's to meet: the frame comes at its end
            pass
        return False

    def _start(self) -> None:
        from palladion import runner as R

        flags, runner = self.flags, R.runner_of(self.scene, self.flags, self.script, self.out)
        self.out.mkdir(parents=True, exist_ok=True)
        with building(self.scene, self.script):
            runner.first_frame(self.scene, self.script, self.out / f"{self.script.stem}.frame.png", flags.preset,
                               R._size(flags.size), flags.at, cache=not flags.no_cache, plays=self.plays)


def wire(scene, runner, at: Fraction, *, whole: bool = False) -> bytes:
    """The wire of `scene`'s frame at `at`, in a copy of the process that makes nothing else: of a timeline without
    what comes after it, unless `whole`. `runner`'s report says how many items were left out."""
    if getattr(scene, "core", scene) is scene:  # the core's own, whose timeline is solved already
        return scene.to_wire(at=at)
    report = runner.report
    scene.__dict__["_left_out"] = scene._timeline_handles()  # they are in the film all the same
    if not whole and (left := leave_out_later(scene, at)):
        report["left_out"] = left
    try:
        return scene.to_wire(for_build=True, at=at, last=True)
    except Exception:
        if "left_out" in report or "plays" in report:
            report["needs_later"] = True  # if the whole scene builds
        raise


def of(scene) -> Early | None:
    """What watches `scene`'s plays, where this process's command line asks for one frame of it."""
    from palladion import runner as R

    script = scene_script()
    if script is None or len(_made) != 1 or os.environ.get(R.FILM_SHOT) or b"Film" in script.read_bytes():
        return None
    try:
        flags, path, out = R._invocation(None, None, strict=False)
    except R.FlagError:  # `run` says it
        return None
    if flags.at is None or flags.scene or flags.rehearse or flags.blob_root is not None:
        return None
    if R.in_control and not R.runs(scene, flags, path, out):  # `run` was given another command line
        return None
    return Early(scene, flags, path, out)
