"""A film: a list of scenes that the engine joins with cuts, or with the passages that stand between them (the
spec is docs/doperpowers/specs/2026-12-22-film-of-shots-design.md).

    film = P.Film(
        P.Shot("shots/01_question.py"),
        P.Shot("shots/02_area.py", until=41.5),
        P.Dissolve(.5),
        P.Shot("shots/03_formula.py", picture_from=0.8),
        music=P.Music("theme.mp3", gain_db=-18, fade_out=2),
    )

    if __name__ == "__main__":
        P.run(film)

A scene is a script, or a function of the film's own file that returns one (or a class of Manim's
form). `run` (run.py) builds each in a process of its own. A `Film` holds only what the list says:
no scene is made while it is.
"""

from __future__ import annotations

import math
import os
import re
from pathlib import Path

from palladion.core.finish import film_text
from palladion.core.lighting import light as named_light
from palladion.core.lighting import look as named_look
from palladion.core.timing import to_flicks
from palladion.expr import call_site
from palladion.sound import loop_of, sound_path, under_speech_of
from palladion.timeline.animation import _Anchor

__all__ = ["Dissolve", "FadeThrough", "Film", "Music", "Shot"]

NAME = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_-]*")


class Shot:
    """One scene's place in a film, and where it is cut.

    `source` is a scene script's path, from the film's own directory, or a callable that returns the
    scene. `scene` picks one of a script that holds several (its `--scene`). `until` and `picture_from`
    are seconds of the scene: its picture shows from the one up to the other, and its speech runs on
    under the next shot, or starts under the one before. `name` is the scene's name, which the file's
    stem or the function's name gives otherwise.

    `shot.start` and `shot.end` are the times in the film where its picture starts and ends, its part of a
    passage included, and `shot.start + .5` is half a second later: where a `Music` may start or end."""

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

    @property
    def start(self) -> ShotPoint:
        return ShotPoint(self, "start")

    @property
    def end(self) -> ShotPoint:
        return ShotPoint(self, "end")

    def _is(self, other: Shot) -> bool:
        """Whether both show one scene."""
        return self.call is other.call and self.path == other.path and self.scene == other.scene


class ShotPoint(_Anchor):
    """The start or the end of a shot's picture, a time of the film it is in."""

    def __init__(self, shot: Shot, which: str):
        self.shot, self.which = shot, which

    def __repr__(self) -> str:
        return self._said(f"{self.shot.name}.{self.which}")


class Passage:
    """What stands between two shots in a film's list where the one is to pass into the other."""

    def __init__(self, run_time):
        self.site = call_site()
        if to_flicks(run_time) <= 0:  # TypeError for what is no time
            raise ValueError(f"{type(self).__name__}(run_time={run_time!r}): a passage lasts longer than 0 seconds")
        self.run_time = run_time


class Dissolve(Passage):
    """Between two shots of a film: for `run_time` seconds the end of the one and the start of the other are
    both seen, the second ever more. The two overlap, so the film is shorter by that time. Speech and music
    aren't faded."""

    in_a_scene = ("Dissolve is a passage between two shots, for P.Film's list. In a scene, P.FadeTransform(a, b) makes one "
                  "thing of another, and P.FadeOut(a), P.FadeIn(b) in one play lets the one go as the other comes")

    def __repr__(self) -> str:
        return f"Dissolve({self.run_time!r})"


class FadeThrough(Passage):
    """Between two shots of a film: the end of the one fades to `color` and the start of the other comes up from
    it, half of `run_time` seconds each. First in the list the film comes up from the colour, and last it goes
    down to it, for all of `run_time`. The film's length stays. Speech and music aren't faded."""

    in_a_scene = ("FadeThrough is a passage between two shots, for P.Film's list. In a scene, P.FadeOut(a), P.FadeIn(b) in one "
                  "play lets one thing go as another comes, and P.FadeOut(...) of all there is leaves the background")

    def __init__(self, color, run_time):
        from palladion.theme.colors import Color, LiveColor
        from palladion.theme.colors import color as colour_of

        try:
            read = colour_of(color)
        except (TypeError, ValueError) as e:
            raise type(e)(f"FadeThrough(color={color!r}): {e}") from None
        if isinstance(read, LiveColor):
            raise TypeError("FadeThrough(color=...) is one colour, and this one follows a value")
        self.color = Color([min(max(c, 0.), 1.) for c in read]).hex.lower()  # as the film file has it
        super().__init__(run_time)

    def __repr__(self) -> str:
        return f"FadeThrough({self.color!r}, {self.run_time!r})"


class Music:
    """A sound file that plays under the film, mixed with what the shots say.

    `file` is its path, from the film's own directory, or music made from words that the film's assets script declares,
    `P.Music(P.project["theme"])` (`P.project.music`), which is silence until one is picked. It plays from `start` to `end`: seconds of the
    film, or a place of a shot in it (`formula.start`, `formula.end - 1`); the whole film when neither
    is given. A file that is shorter than that is over earlier, with a warning at `--encode`. `offset`
    is where in the file it begins, in seconds. `gain_db` is its level beside the speech; the film's
    loudness is set after it, over everything. It may be a list of places and levels, `[(0, -18), (talk.start, -18),
    (talk.start + 1, -30)]`, straight from each to the next, and -100 is silence. `fade_in` and `fade_out` are seconds.
    With `loop=True` the file goes round until `end`, its last sample followed by its first; `loop=2` lets each round
    and the next cross for two seconds.

    While someone speaks the music stays at least 12 dB quieter than the speech, by itself: it goes down by what is missing
    a moment before the first word, stays down through short pauses, and comes back slowly after the last. Music that is quiet
    enough already is left as it is. `under_speech=18` says how much quieter, `under_speech=False` leaves it at `gain_db`
    throughout. The run says by how much it went down, and its report.json where (`lowered`)."""

    def __init__(self, file, /, *, start=None, end=None, offset=0, gain_db=0., fade_in=0, fade_out=0, loop=False,
                 under_speech=True):
        self.site = call_site()
        self.path = sound_path(file, "music")
        self.name = Path(self.path).stem if isinstance(self.path, str) else self.path.name
        self.levels = list(gain_db) if isinstance(gain_db, (list, tuple)) else []
        if isinstance(gain_db, (list, tuple)) and not (gain_db and all(isinstance(x, (list, tuple)) and len(x) == 2 for x in gain_db)):
            raise TypeError(f"music {self.name}: gain_db as a list has pairs of a place of the film and decibels, [(0, -18), (12.5, -30)]")
        places = [("gain_db", at) for at, _ in self.levels]
        for what, at in (("start", start), ("end", end), ("offset", offset), ("fade_in", fade_in), ("fade_out", fade_out), *places):
            if at is None and what in ("start", "end") or isinstance(at, ShotPoint) and what in ("start", "end", "gain_db"):
                continue
            if isinstance(at, _Anchor):
                raise TypeError(f"music {self.name}: {what}={at!r}: "
                                + ("a point of a scene's own timeline; a film knows where its shots start and end, "
                                   "P.Shot(...).start and .end" if what in ("start", "end", "gain_db") else "seconds"))
            if to_flicks(at) < 0:  # TypeError for what is no time
                raise ValueError(f"music {self.name}: {what} is seconds from 0, not {at!r}")
        for db in [db for _, db in self.levels] or [gain_db]:
            if isinstance(db, bool) or not isinstance(db, (int, float)) or not math.isfinite(db):
                raise TypeError(f"music {self.name}: gain_db is a number of decibels, not {db!r}")
            if db > 40:
                raise ValueError(f"music {self.name}: gain_db is at most 40, not {db!r}")
        self.start, self.end, self.offset = start, end, offset
        self.gain_db, self.fade_in, self.fade_out = 0. if self.levels else float(gain_db), fade_in, fade_out
        self.loop = loop_of(loop, f"music {self.name}")
        self.under_speech = under_speech_of(under_speech, f"music {self.name}")


class Film:
    """`Film(shot, ...)`: the shots in order. Each is a `Shot`, or what `Shot` takes first. Between two there is a cut, or
    the `Dissolve` or `FadeThrough` that stands there; a `FadeThrough` may be the list's first and last too. `music` is a
    `Music`, or what `Music` takes first, or a list of them. `look` is that of every scene that states none of its own
    (`Scene(look=)`), `light` that of every scene that names none and has no lamp of its own (`Scene(light=)`), and
    `scene.camera`'s words for what is done to the whole picture are each for a scene that doesn't say it:
    `Film(..., bloom=1, grain=1, tint_darks=P.TEAL)`."""

    def __init__(self, *shots, music=None, look: str | None = None, light: str | None = None, **of_the_picture):
        self.look = named_look(look)
        self.light = named_light(light)
        self.finish = film_text(of_the_picture)
        listed: list[Shot] = []
        self.passages: list[tuple[int, Passage]] = []  # each with the index of the shot before it, -1 at the start
        for s in shots:
            if isinstance(s, type) and issubclass(s, Passage):
                raise TypeError(f"Film(... {s.__name__} ...): a passage has a length, as in P.Dissolve(.5) and "
                                'P.FadeThrough("#000", 1)')
            if not isinstance(s, Passage):
                listed.append(s if isinstance(s, Shot) else Shot(s))
                continue
            if self.passages and self.passages[-1][0] == len(listed) - 1:
                raise ValueError(f"Film(): {self.passages[-1][1]!r} and {s!r} stand side by side: between two shots there "
                                 "is one passage")
            self.passages.append((len(listed) - 1, s))
        if not listed:
            raise ValueError("Film(): a film has at least one shot")
        for after, p in self.passages:
            if isinstance(p, Dissolve) and after in (-1, len(listed) - 1):
                raise ValueError(f"Film(): {p!r} stands at the film's {'start' if after < 0 else 'end'}, and a dissolve is of "
                                 f"two shots: P.FadeThrough(\"#000\", {p.run_time!r}) there comes up from black or goes down to it")
        self.shots = tuple(listed)
        given = music if isinstance(music, (list, tuple)) else () if music is None else (music,)
        self.music = tuple(m if isinstance(m, Music) else Music(m) for m in given)
        for m in self.music:
            for point in (m.start, m.end, *(at for at, _ in m.levels)):
                if isinstance(point, ShotPoint) and (n := sum(s is point.shot for s in self.shots)) != 1:
                    raise ValueError(f"music {m.name}: {point!r} is a place of " + (
                        "a shot that stands more than once in this film: give each place a P.Shot of its own" if n else
                        "a shot this film doesn't list: list the same P.Shot"))
            if not isinstance(m.path, str):
                m.path.used()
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
