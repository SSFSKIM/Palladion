"""A film: a list of scenes that the engine joins with cuts (the spec is
docs/doperpowers/specs/2026-12-22-film-of-shots-design.md).

    film = P.Film(
        P.Shot("shots/01_question.py"),
        P.Shot("shots/02_area.py", until=41.5),
        P.Shot("shots/03_formula.py", picture_from=0.8),
    )

    if __name__ == "__main__":
        P.run(film)

A scene is a script, or a function of the film's own file that returns one (or a class of Manim's
form). `run` (run.py) builds each in a process of its own. A `Film` holds only what the list says:
no scene is made while it is.
"""

from __future__ import annotations

import os
import re
from pathlib import Path

from palladion.core.timing import to_flicks
from palladion.expr import call_site

__all__ = ["Film", "Shot"]

NAME = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_-]*")


class Shot:
    """One scene's place in a film, and where it is cut.

    `source` is a scene script's path, from the film's own directory, or a callable that returns the
    scene. `scene` picks one of a script that holds several (its `--scene`). `until` and `picture_from`
    are seconds of the scene: its picture shows from the one up to the other, and its speech runs on
    under the next shot, or starts under the one before. `name` is the scene's name, which the file's
    stem or the function's name gives otherwise."""

    def __init__(self, source, /, *, scene: str | None = None, name: str | None = None, until=None, picture_from=None):
        self.site = call_site()
        self.path = self.call = None
        if isinstance(source, (str, os.PathLike)):
            self.path = os.path.normpath(os.fspath(source))
        elif isinstance(source, (Film, Shot)):
            raise TypeError(f"a shot is a scene, not a {type(source).__name__}: a film can't hold a film")
        elif hasattr(source, "to_wire") and not isinstance(source, type):
            raise TypeError("a shot is not a Scene already made: give the function that returns it (or the class), "
                            "which is called in that shot's own process")
        elif callable(source):
            self.call = source
        else:
            raise TypeError(f"a shot is a scene script's path or a function that returns a scene, not {source!r}")
        if scene is not None and self.path is None:
            raise TypeError("Shot(scene=...) names a scene of a script: give the script's path")
        if scene is not None and not (isinstance(scene, str) and NAME.fullmatch(scene)):
            raise ValueError(f"Shot(scene={scene!r}): a scene's name is made of letters, digits, _ and -")
        self.scene = scene
        given = name is not None
        if not given:
            name = scene or (Path(self.path).stem if self.path is not None else getattr(source, "__name__", None))
        if not (isinstance(name, str) and NAME.fullmatch(name)):
            what = f"Shot(name={name!r})" if given else f"{source!r} gives a shot no name"
            raise ValueError(f"{what}: a name is made of letters, digits, _ and -, as in Shot(..., name=\"area\")")
        self.name = name
        for at in (until, picture_from):
            if at is not None and to_flicks(at) < 0:  # TypeError for what is no time
                raise ValueError(f"shot {name}: a cut is at a time of its scene, from 0, not {at!r}")
        self.until, self.picture_from = until, picture_from

    def _is(self, other: Shot) -> bool:
        """Whether both show one scene."""
        return self.call is other.call and self.path == other.path and self.scene == other.scene


class Film:
    """`Film(shot, ...)`: the shots in order. Each is a `Shot`, or what `Shot` takes first."""

    def __init__(self, *shots):
        if not shots:
            raise ValueError("Film(): a film has at least one shot")
        self.shots = tuple(s if isinstance(s, Shot) else Shot(s) for s in shots)
        self.scenes: dict[str, Shot] = {}  # by name, each once, in order
        self.places: list[str] = []  # a name for each shot: the scene's, and `-2`, `-3` after it when it comes again
        times: dict[str, int] = {}
        folded: dict[str, str] = {}
        for s in self.shots:
            first = self.scenes.setdefault(s.name, s)
            if not first._is(s):
                raise ValueError(f"two scenes of this film are named {s.name!r}: give one another name, "
                                 "Shot(..., name=...)")
            other = folded.setdefault(s.name.casefold(), s.name)
            if other != s.name:  # one directory, where the file system doesn't tell them apart
                raise ValueError(f"scenes {other!r} and {s.name!r} of this film differ only in case: give one another "
                                 "name, Shot(..., name=...)")
            times[s.name] = times.get(s.name, 0) + 1
            self.places.append(s.name if times[s.name] == 1 else f"{s.name}-{times[s.name]}")
        twice = {p for p in self.places if self.places.count(p) > 1}
        if twice:
            raise ValueError(f"two shots of this film would be called {min(twice)!r}: name that scene otherwise, "
                             "Shot(..., name=...)")
