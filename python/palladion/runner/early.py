"""`--at`'s picture while the script still runs: once the plays reach past that moment, what the
script does next happens later in the film, so the frame is the one of the plays so far. The copy of
the process that makes it (`runner/first.py`) starts there, inside `Scene.play`, not at the script's end.

A line further on can still say something of the frame: a base edited late, a part of an equation
that a later play takes out, so that the whole of it is drawn in parts. So it stays a first picture:
the whole build says whether it was the frame (`Runner.frame_again`).

Only for a script of one scene and a command line that says all there is to know before `run`: the
first scene made, no film, no `--scene`, `--rehearse` or `--blob-root`."""

from __future__ import annotations

import functools
import os
from fractions import Fraction

from palladion.core.invocation import building, scene_script
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.narration.narration import Narration
from palladion.timeline.animation import Parallel, Sequential, TimePoint
from palladion.timeline.scene import _made


class Early:
    """Counts the seconds a scene's plays last at the least, and starts the frame's copy once they reach it."""

    def __init__(self, scene, flags, script, out):
        self.scene, self.flags, self.script, self.out = scene, flags, script, out
        self.after = scene.frame_rate * flags.at // 1 + 1  # the frame that ends with this one
        self.end, self.ends, self.plays = Fraction(0), {}, 0

    def played(self, item) -> bool:
        """Takes the scene's next item; whether there is more to wait for."""
        self.plays += 1
        try:
            self.end = self._end(item, self.end)
            if self.end * self.scene.frame_rate < self.after:
                return True
            self._start()
        except Exception:  # noqa: BLE001 - nothing here is the script's to meet: the frame comes at its end
            pass
        return False

    def _end(self, item, start: Fraction) -> Fraction:
        """The earliest `item` can end, where it is reached at `start`."""
        first = start = max(start, self._time(item._at))
        if isinstance(item, Sequential):
            for x in item.items:
                start = self._end(x, start)
        elif isinstance(item, Parallel):
            start = max([self._end(x, first) for x in item.items], default=first)
        elif isinstance(item, Narration):
            if item.entry is None:
                raise _Unknown
            start += self._frames(Fraction(item.entry["media"]["duration_flicks"], FLICKS_PER_SECOND))
        else:
            kind, seconds = self._length(item)
            if kind != "fixed" and item._until is None:
                raise _Unknown  # its length can follow from what is played later
            start += self._frames(Fraction(seconds))
        self.ends[id(item)] = first, start
        return start

    @staticmethod
    def _length(item) -> tuple:
        """What `item` was given as its length. One that would be counted when it is first read (a `Write`'s) is not
        read here, where the script has not asked for it: it is a second at the least."""
        given = vars(item).get("length") or vars(item).get("_length")
        if given is None and not isinstance(getattr(type(item), "length", None), property):
            raise _Unknown
        return given[:2] if given is not None else ("fixed", 1)

    def _frames(self, seconds: Fraction) -> Fraction:
        """The whole frames in `seconds`: a length between two may be given either."""
        return seconds * self.scene.frame_rate // 1 / self.scene.frame_rate

    def _time(self, point) -> Fraction:
        if point is None:
            return Fraction(0)
        if not isinstance(point, TimePoint):  # a time of the scene, or a narration's word: no earlier than its start
            return Fraction(point) if isinstance(point, (int, float, Fraction)) else Fraction(0)
        first, last = self.ends.get(id(point.item), (0, 0))
        return Fraction(first if point.which == "start" else last) + point.later

    def _start(self) -> None:
        from palladion import runner as R

        flags, runner = self.flags, R.runner_of(self.scene, self.flags, self.script, self.out)
        self.out.mkdir(parents=True, exist_ok=True)
        with building(self.scene, self.script):
            runner.first_frame(functools.partial(self.scene.to_wire, for_build=True, last=True),
                               self.out / f"{self.script.stem}.frame.png", flags.preset, R._size(flags.size), flags.at,
                               cache=not flags.no_cache, plays=self.plays)


class _Unknown(Exception):
    """Where the plays are cannot be said before the whole timeline is solved."""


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
