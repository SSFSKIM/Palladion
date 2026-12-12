"""A golden runner that plays through the pinned release's own scene loop (C3 V10; contract
Z5). Runs under the pinned release's venv, never in a test.

Each case is a program of `tests/parity/programs.py` run inside a `manim.Scene`'s
`construct`, then one or more plays by `Scene.play`, so the release's own `play`,
`play_internal`, `update_to_time` (each animation's `update_mobjects`, then `interpolate`,
then the scene's updaters), `add_mobjects_from_animations`, suspension, resume and
`clean_up_from_scene` all run, with the real raster (`dry_run`, a small frame). Nothing of
the release is replaced: the scene's `update_to_time` and `begin_animations` are extended
to read after the release's own body, and `Animation.update_mobjects` is wrapped to note,
before it runs, whether a copy it updates carries an updater that is not suspended.

A case holds:

- `steps`: the program; `add`: the names put on the scene before the first play;
- `plays`: a list of plays, each a list of names of animations played together in that
  order (the order is part of the case: the animations of one frame run in it), or
  `{"steps": [...], "remove": [...], "add": [...], "play": [...]}`, whose steps continue the
  program just before that play (an animation built from the state the plays before it left,
  as a script builds it), then `Scene.remove` and `Scene.add` the names given, in that order;
- `watch`: the names recorded, `members`: how many family members with points each has at
  the first read of the first play (`family_members_with_points()`, in order), and per play
  the same at that play's first read (a family a play changes is counted again for the next);
- per play, `frames` (the frames `Scene.play_internal` steps), `run_time`, and per watched
  member at each frame plus one read after `play` returns (the play's finish, clean-up and
  the resume of updaters): `points`, one array of (frames + 1) x n x 3 when n does not
  change, else a list of arrays; `style`, (frames + 1) x members x 9 (fill RGBA, stroke
  RGBA, stroke width, the first of each); `present`, whether each member is in the scene's
  family at each read; `calls`, how many times the program's counting updaters ran since the
  read before (the first counts from the play's start, so it holds the calls at the play's
  entry and its first frame; the last, those of the finish, the resume and the loop's last
  update; zero where a case has none), and `live`: per animation leaf of the play, depth
  first, `[class, where it stands, carries, live]`, where it stands being `top`, or the
  group's class for a member, carries whether its object or a target made before the play
  carries an updater, and live whether a copy it updated in some frame carried an updater that
  was not suspended. `live` is evidence of the line a case stands for, not a quantity the
  engine reproduces.
- with `clock` (opt-in, so a golden without it keeps its bytes), per play `written`, the frames the
  renderer writes (a frame a step; a static wait's frozen frames at once), and `time`, the renderer's
  clock after the play;
- `line`: the sentence of the ruling (`AD7`, `AD13`) the case stands for.

A case also has `expect`, a predicate over its own recorded reads (`Reads`), stated before
it was ever recorded; `generate` refuses to write if the release disagrees with any.
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from manim import config  # noqa: E402
from manim.animation.animation import Animation  # noqa: E402
from _golden import f64, write  # noqa: E402
from _v5 import Namespace, members_of, resolve, style_of  # noqa: E402
from programs import run as run_program  # noqa: E402

FPS = 30
CALLS = {"n": 0}  # bumped by a program's counting updaters; read and reset at each frame's end

_LIVE: dict = {}  # id(animation) -> whether a copy it updated carried a live updater
_update_mobjects = Animation.update_mobjects


def _noting_update_mobjects(self, dt):
    for mob in self.get_all_mobjects_to_update():
        if any(m.updaters and not m.updating_suspended for m in mob.get_family()):
            _LIVE[id(self)] = True
    return _update_mobjects(self, dt)


Animation.update_mobjects = _noting_update_mobjects


def _leaves(anims, where="top") -> list:
    out = []
    for a in anims:
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            out += _leaves(subs, type(a).__name__)
        else:
            out.append((a, where))
    return out


def _carries(a) -> bool:
    """Whether the animation's object, or a target given or written before the play, carries an
    updater (suspended or not) as the play begins."""
    mobs = [getattr(a, "mobject", None), getattr(a, "target_mobject", None)]
    return any(m is not None and any(x.updaters for x in m.get_family()) for m in mobs)


class Reads:
    """A case's reads, for its predicate: per play, per frame (the last row is the read after
    the play), the first watched object's centre, width and fill opacity, and `calls`."""

    def __init__(self, plays: list, watch: list):
        self.plays, self.watch = plays, watch

    def _of(self, p: int, name: str | None):
        i = 0 if name is None else self.watch.index(name)
        return self.plays[p]["rows"][i]

    def x(self, p=0, name=None):
        return np.array([(r[:, 0].min() + r[:, 0].max()) / 2 for r in self._of(p, name)])

    def y(self, p=0, name=None):
        return np.array([(r[:, 1].min() + r[:, 1].max()) / 2 for r in self._of(p, name)])

    def width(self, p=0, name=None):
        return np.array([r[:, 0].max() - r[:, 0].min() for r in self._of(p, name)])

    def opacity(self, p=0, name=None):
        i = 0 if name is None else self.watch.index(name)
        return np.array([s[i] for s in self.plays[p]["opacity"]])

    def members(self, p=0, name=None):
        i = 0 if name is None else self.watch.index(name)
        return [c[i] for c in self.plays[p]["counts"]]

    def box(self, p=0, name=None, k=-1):
        """The bounding box (x0, y0, x1, y1) of a watched object's points at read k."""
        r = self._of(p, name)[k]
        return np.array([r[:, 0].min(), r[:, 1].min(), r[:, 0].max(), r[:, 1].max()])

    def calls(self, p=0):
        return np.array(self.plays[p]["calls"])

    def present(self, p=0, name=None):
        i = 0 if name is None else self.watch.index(name)
        return [s[i] for s in self.plays[p]["present_first"]]

    def live(self, p=0) -> list:
        return self.plays[p]["live"]

    def frames(self, p=0) -> int:
        return self.plays[p]["frames"]

    def written(self, p=0) -> int:
        """The frames the renderer wrote for play p (a case recorded with `clock`)."""
        return self.plays[p]["written"]


def _settle(media: str) -> None:
    config.dry_run, config.disable_caching, config.media_dir = True, True, media
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 64, 36, FPS


def record(name: str, line: str, steps: list, plays: list, watch: list, expect, add=(), extra=None,
           fps: int = FPS, clock: bool = False) -> dict:
    """Plays one case through a real Scene (the module's docstring) and returns its golden. With `clock`,
    each play also records `written`, the frames the renderer writes for it (`add_frame`'s `num_frames`
    summed: a frame a step, or a static wait's frozen frames at once), and `time`, the renderer's clock
    after it."""
    _LIVE.clear()
    CALLS["n"] = 0
    result: dict = {}

    class Loop(manim.Scene):
        def construct(self):
            ns = Namespace(**(extra or {}))
            objs = run_program(steps, ns, manim.ManimColor, lambda step, v: None)
            self.add(*[objs[n] for n in add])
            watched = [resolve(objs, n) for n in watch]
            self._watched = watched
            self._units = None
            result["plays"] = []
            if clock:
                renderer, add_frame = self.renderer, self.renderer.add_frame

                def counted(frame, num_frames=1):
                    if not renderer.skip_animations:
                        self._cur["written"] += num_frames
                    return add_frame(frame, num_frames=num_frames)
                renderer.add_frame = counted
            for spec in plays:
                names = spec["play"] if isinstance(spec, dict) else spec
                if isinstance(spec, dict) and spec.get("steps"):
                    run_program(spec["steps"], ns, manim.ManimColor, lambda step, v: None, objs)
                if isinstance(spec, dict) and spec.get("remove"):
                    self.remove(*[objs[n] for n in spec["remove"]])
                if isinstance(spec, dict) and spec.get("add"):
                    self.add(*[objs[n] for n in spec["add"]])
                self._cur = {"points": [], "style": [], "present": [], "calls": [], "leaves": None, "written": 0}
                CALLS["n"] = 0
                self.play(*[objs[n] for n in names])
                self._read()  # after `play` returns: finish, clean-up and the resume of updaters
                cur = self._cur
                cur["live"] = [[type(a).__name__, where, carries, bool(_LIVE.get(id(a)))]
                               for (a, where), carries in zip(cur["leaves"], cur["carries"], strict=True)]
                cur["frames"] = len(cur["points"]) - 1
                cur["run_time"] = float(self.duration)
                cur["members"] = cur["counts"][0]  # at the play's first read
                cur["time"] = float(self.renderer.time)
                result["plays"].append(cur)

        def begin_animations(self):
            self._cur["leaves"] = _leaves(self.animations)
            self._cur["carries"] = [_carries(a) for a, _ in self._cur["leaves"]]
            super().begin_animations()

        def update_to_time(self, t):
            super().update_to_time(t)
            self._read()

        def _read(self):
            cur = self._cur
            units = [u for m in self._watched for u in members_of(m)]
            family = {id(x) for x in self.get_mobject_family_members()}
            cur["points"].append([np.array(u.points, dtype=float).reshape(-1, 3) for u in units])
            cur["style"].append([style_of(u) for u in units])
            cur["present"].append([id(u) in family for u in units])
            cur["calls"].append(CALLS["n"])
            CALLS["n"] = 0
            # the predicate's reads: per watched object, its whole family's points and first fill alpha
            cur.setdefault("rows", [[] for _ in self._watched])
            cur.setdefault("opacity", [])
            cur.setdefault("present_first", [])
            for i, m in enumerate(self._watched):
                ms = members_of(m)
                cur["rows"][i].append(np.concatenate([np.asarray(u.points, dtype=float).reshape(-1, 3) for u in ms])
                                      if ms else np.zeros((1, 3)))
            cur["opacity"].append([float(style_of(members_of(m)[0])[3]) if members_of(m) else 0.0
                                   for m in self._watched])
            cur.setdefault("counts", []).append([len(members_of(m)) for m in self._watched])
            cur["present_first"].append([any(id(u) in family for u in members_of(m)) for m in self._watched])

    with tempfile.TemporaryDirectory() as media:
        _settle(media)
        config.frame_rate = fps
        Loop().render()

    reads = Reads(result["plays"], list(watch))
    ok = expect(reads)
    if ok is not True:
        sys.exit(f"{name}: the release disagrees with the case's predicate ({ok})")

    def stored(per_frame: list):
        """Per member, one array over the reads where the members and their shapes hold still;
        else, where a read's family differs from another's, per read a list of its members."""
        if len({len(f) for f in per_frame}) != 1:
            return {"per_read": [[f64(p) for p in f] for f in per_frame]}
        out = []
        for u in range(len(per_frame[0])):
            frames = [f[u] for f in per_frame]
            out.append(f64(np.array(frames)) if len({p.shape for p in frames}) == 1 else [f64(p) for p in frames])
        return out

    def styled(per_frame: list):
        if len({len(f) for f in per_frame}) != 1:
            return {"per_read": [f64(np.array(f).reshape(-1, 9)) for f in per_frame]}
        return f64(np.array(per_frame))

    return {"name": name, "line": line, "steps": steps, "add": list(add), "plays": plays, "watch": list(watch),
            "fps": fps, "members": result["plays"][0]["members"],
            "runs": [{"frames": p["frames"], "run_time": p["run_time"], "members": p["members"],
                      "points": stored(p["points"]),
                      "style": styled(p["style"]), "present": p["present"], "calls": p["calls"],
                      "live": p["live"], **({"written": p["written"], "time": p["time"]} if clock else {})}
                     for p in result["plays"]]}


def generate(stem: str, cases: list, generator: str) -> None:
    """Writes `goldens/<stem>.json` from `cases`, each the keywords of `record`."""
    out = write(stem, [record(**c) for c in cases], generator)
    print(f"{out.name}: {len(cases)} cases, {out.stat().st_size} bytes")


__all__ = ["CALLS", "FPS", "Reads", "generate", "record"]
