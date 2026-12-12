"""Each scene's timeline in order, as the release plays it: every play's leaves (depth first: class, enclosing
group's class and lag_ratio, member index, run_time) and every edit of the scene's lists the body makes between
plays (`add`, `remove`, `bring_to_front`, `bring_to_back`, `clear`, `replace`, `add_foreground_mobjects`,
`remove_foreground_mobjects`), for the scene-list model's first stop (V10's census, 2026-12-12). Under the
release's skipping play. Run by drive.py under the pinned release's venv (`tests/parity/README.md`: Manim CE
0.20.1), on the owner's reference set at ~/.local/share/palladion-manim-ref/ (never copied into the repository),
each unit in the owner-set driver's sandbox (`tests/parity/registration/owner_set.py`).

    python -I playlist.py WORK MEDIA MODULE OUT census [SCENE ...]

One `scene` line per scene holding its `events` in order: `["play", index, line, run_time, [leaf, ...]]` and
`["edit", method, line, nargs]`, an edit made inside a play (a remover's clean-up) not listed."""
import collections as C, hashlib, importlib.util, inspect, json, os, pathlib, pickle, select, signal, socket, subprocess, sys, time

WORK, MEDIA, MODULE, OUT, MODE = sys.argv[1:6]
ONLY = set(sys.argv[6:])
TEX_PROGRAMS = {"latex", "xelatex", "lualatex", "pdflatex", "dvisvgm"}


def _no_network(*a, **k):
    raise OSError("the instrument has no network")


socket.socket = type("socket", (), {"__init__": _no_network})
socket.create_connection = socket.getaddrinfo = socket.gethostbyname = _no_network
_popen = subprocess.Popen


class Popen(_popen):
    def __init__(self, args, *a, **k):
        first = args if isinstance(args, str) else args[0]
        if pathlib.Path(str(first).split()[0]).name not in TEX_PROGRAMS:
            raise OSError("the instrument starts no program but TeX")
        super().__init__(args, *a, **k)


subprocess.Popen = Popen
os.system = os.popen = lambda *a, **k: (_ for _ in ()).throw(OSError("the instrument starts no program"))

import numpy as np  # noqa: E402
import manim  # noqa: E402
from manim import config  # noqa: E402
assert manim.__version__ == "0.20.1"
from manim.animation.animation import Animation  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402


out = open(OUT, "a")
WORKP = os.path.realpath(WORK)
S = {"play": -1, "name": None, "plays": 0, "ids": {}}


def owner_line():
    f, line = sys._getframe(1), None
    while f is not None:
        fn = os.path.realpath(f.f_code.co_filename)
        if fn.startswith(WORKP):
            line = f"{os.path.relpath(fn, WORKP)}:{f.f_lineno}"
        f = f.f_back
    return line


def ordinal(x):
    """A small per-scene ordinal for an object, kept by reference so an id is not reused while counted."""
    if x is None:
        return None
    k = id(x)
    if k not in S["ids"]:
        S["ids"][k] = (len(S["ids"]), x)
    return S["ids"][k][0]


def plain(v):
    """A method argument as JSON: arrays and numbers rounded, a mobject by its ordinal, else its type."""
    if isinstance(v, manim.Mobject):
        return f"mob#{ordinal(v)}"
    if isinstance(v, manim.ManimColor):
        return v.to_hex(with_alpha=True)
    if isinstance(v, np.ndarray):
        return [round(float(x), 9) for x in v.ravel()]
    if isinstance(v, (int, float, np.floating, np.integer)):
        return round(float(v), 9)
    if isinstance(v, str) or v is None or isinstance(v, bool):
        return v
    if isinstance(v, (list, tuple)):
        return [plain(x) for x in v]
    return type(v).__name__


def methods(a):
    """A `_MethodAnimation`'s builder calls: (method, args, kwargs) each."""
    out_ = []
    for m in getattr(a, "methods", None) or []:
        out_.append([getattr(m.method, "__name__", "?"), plain(list(m.args)), {k: plain(v) for k, v in m.kwargs.items()}])
    return out_


def walk(anims, group=None, out_=None):
    out_ = [] if out_ is None else out_
    for i, a in enumerate(anims):
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            walk(subs, (type(a).__name__, float(a.lag_ratio), i if group else None), out_)
        else:
            out_.append({"cls": type(a).__name__, "mob": ordinal(getattr(a, "mobject", None)),
                         "target": ordinal(getattr(a, "target_mobject", None)),
                         "group": group[0] if group else None, "lag": group[1] if group else None, "index": i,
                         "run_time": round(float(getattr(a, "run_time", 0.0)), 6)})
    return out_


_play = manim.Scene.play


def play(self, *a, **k):
    S["play"] += 1
    S["line"] = owner_line()
    S["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        S["plays"] += 1
        S["inplay"] = False


manim.Scene.play = play
_begin = manim.Scene.begin_animations


def begin_animations(self):
    leaves = [[l["cls"], l["group"], l["lag"], l["index"]] for l in walk(self.animations or [])]
    S["events"].append(["play", S["play"], S["line"], round(float(self.duration), 6), leaves])
    try:
        succ_record(self)
    except Exception as e:  # noqa: BLE001  a record-only line: it never stops the pass
        out.write(json.dumps({"t": "succ_error", "scene": S["name"], "play": S["play"], "why": f"{type(e).__name__}: {str(e)[:120]}"}) + "\n")
    wpre = None
    if SHAPES:
        try:
            shapes_record(self)
        except Exception as e:  # noqa: BLE001  a record-only line: it never stops the pass
            out.write(json.dumps({"t": "shapes_error", "scene": S["name"], "play": S["play"], "why": f"{type(e).__name__}: {str(e)[:120]}"}) + "\n")
    elif WX:
        try:
            wx_record(self)
        except Exception as e:  # noqa: BLE001  a record-only line: it never stops the pass
            out.write(json.dumps({"t": "wx_error", "scene": S["name"], "play": S["play"], "why": f"{type(e).__name__}: {str(e)[:120]}"}) + "\n")
    elif WRITERS:
        try:
            wpre = writers_before(self)
        except Exception as e:  # noqa: BLE001  a record-only line: it never stops the pass
            out.write(json.dumps({"t": "writers_error", "scene": S["name"], "play": S["play"], "why": f"{type(e).__name__}: {str(e)[:120]}"}) + "\n")
    if not DT0:
        r = _begin(self)
        if wpre is not None:
            try:
                writers_after(self, wpre)
            except Exception as e:  # noqa: BLE001
                out.write(json.dumps({"t": "writers_error", "scene": S["name"], "play": S["play"], "why": f"{type(e).__name__}: {str(e)[:120]}"}) + "\n")
        if SUCC_EXACT:  # after begin: the follow-up's children play the loop from the begun state
            try:
                succ_exact(self)
            except Exception as e:  # noqa: BLE001
                out.write(json.dumps({"t": "succx_error", "scene": S["name"], "play": S["play"], "why": f"{type(e).__name__}: {str(e)[:120]}"}) + "\n")
        return r
    try:
        pre = dt0_before(self)
    except Exception as e:  # noqa: BLE001  the rider never stops the pass
        pre, S["dt0"]["errors"] = None, S["dt0"]["errors"] + [f"before {S['play']}: {type(e).__name__}: {str(e)[:120]}"]
    r = _begin(self)
    if pre is not None:
        t0 = time.monotonic()
        try:
            dt0_after(self, pre)
        except Exception as e:  # noqa: BLE001
            S["dt0"]["errors"].append(f"after {S['play']}: {type(e).__name__}: {str(e)[:120]}")
        S["dt0"]["seconds"] += time.monotonic() - t0
    return r


# ---- Writers census (C3's ask, 2026-12-12, for part 1's several writers of one object), a record-only line per play
# in which two or more leaves share a family member. A leaf is taken to write its own mobject's family (the static
# reading: what it is handed, not what it changes). Each leaf's [start, end] is placed on the play's clock through its
# enclosing groups' `anims_with_timings`, mapped linearly from group time; a group's rate function is monotone in
# the corpus's use, so order, gaps and "ends before the play" survive the map (its name is kept). A Transform-family
# leaf also gets the properties its start and its target differ in (after the release's begin aligns them).
WRITERS = os.environ.get("WRITERS") in ("1", "2")
WX = os.environ.get("WRITERS") == "2"
SHAPES = os.environ.get("WRITERS") in ("4", "5")
LEAFX = os.environ.get("WRITERS") == "5"
WRATE_ARGS = (1.0, 1.001, 1.25, 1.5, 2.0)


def _wrate(rf):
    try:
        v = [float(rf(x)) for x in WRATE_ARGS]
    except Exception as e:  # noqa: BLE001
        return {"name": getattr(rf, "__name__", None), "raises": type(e).__name__}
    return {"name": getattr(rf, "__name__", None), "moves": any(x != v[0] for x in v[1:])}


def _wplace(anims, t0, scale, chain, out_):
    for a in anims:
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            awt = a.anims_with_timings
            k = float(a.run_time) / float(a.max_end_time) if a.max_end_time else 0.0
            c = chain + [[type(a).__name__, float(a.lag_ratio), getattr(a.rate_func, "__name__", None)]]
            for row in awt:
                st, en = float(row["start"]), float(row["end"])
                _wplace([row["anim"]], t0 + st * k * scale, scale * k, c, out_)
        else:
            m = getattr(a, "mobject", None)
            out_.append({"a": a, "cls": type(a).__name__, "chain": chain, "start": t0,
                         "end": t0 + float(a.run_time) * scale, "rate": _wrate(a.rate_func),
                         "fam": frozenset(id(x) for x in m.get_family()) if isinstance(m, manim.Mobject) else frozenset(),
                         "transform": isinstance(a, manim.Transform)})
    return out_


def writers_before(self):
    leaves = _wplace(self.animations or [], 0.0, 1.0, [], [])
    pairs = [[i, j, len(leaves[i]["fam"] & leaves[j]["fam"])] for i in range(len(leaves)) for j in range(i + 1, len(leaves))
             if leaves[i]["fam"] & leaves[j]["fam"]]
    return (leaves, pairs) if pairs else None


def _wprops(a):
    """Properties a Transform's start and target differ in, over their aligned families."""
    props = set()
    for x, y in zip(a.starting_mobject.get_family(), a.target_copy.get_family()):
        for p in ("points", "fill_rgbas", "stroke_rgbas", "stroke_width", "background_stroke_rgbas"):
            u, v = x.__dict__.get(p), y.__dict__.get(p)
            if isinstance(u, np.ndarray) and isinstance(v, np.ndarray):
                if p.endswith("rgbas") and u.shape == v.shape and u.size:
                    if not np.array_equal(u[:, :3], v[:, :3]):
                        props.add(p[:-1] + "_rgb")
                    if not np.array_equal(u[:, 3], v[:, 3]):
                        props.add(p[:-1] + "_alpha")
                elif u.shape != v.shape or not np.array_equal(u, v):
                    props.add(p)
            elif u is not v and not (np.isscalar(u) and np.isscalar(v) and u == v):
                props.add(p)
    return sorted(props)


def writers_after(self, pre):
    leaves, pairs = pre
    rows = []
    for l in leaves:
        r = {k: l[k] for k in ("cls", "chain", "start", "end", "rate", "transform")}
        r["fam_n"] = len(l["fam"])
        if l["transform"]:
            try:
                r["props"] = _wprops(l["a"])
            except Exception as e:  # noqa: BLE001
                r["props"] = f"{type(e).__name__}"
        rows.append(r)
    out.write(json.dumps({"t": "writers", "scene": S["name"], "play": S["play"], "line": S["line"],
                          "duration": float(self.duration), "leaves": rows, "pairs": pairs}) + "\n")


# ---- Succession census (C3's ask, 2026-12-12), a record-only line per play holding a Succession at any depth: its
# members (class, base classes, run time, rate function), its own rate function, run time, lag ratio and Manim's
# timings, and whether each hand-off (a member's end in the group's time) is reached exactly by a frame of the play
# in Manim's own arithmetic (full loop: t in arange(0, duration, 1/fps); alpha = t / run_time down the chain of
# enclosing groups; the Succession's time = rate(alpha) * max_end_time), at 15, 30 and 60 fps.
def _bases(a):
    return [c.__name__ for c in type(a).__mro__ if c.__module__.startswith("manim.")][:8]


def _rname(r):
    return getattr(r, "__qualname__", None) or type(r).__name__


def succ_record(scene):
    found = []

    def visit(a, chain):
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.Succession):
            found.append((a, chain))
        if isinstance(a, manim.AnimationGroup) and subs:
            for i, b in enumerate(subs):
                visit(b, chain + [(a, i)])

    for a in scene.animations or []:
        visit(a, [])
    if not found:
        return
    rows = []
    for a, chain in found:
        awt = a.anims_with_timings
        ends = [float(x) for x in awt["end"]]
        starts = [float(x) for x in awt["start"]]
        hand = ends[:-1]
        on = {}
        for fps in (15, 30, 60):
            times = np.arange(0, scene.duration, 1 / fps)
            hit = [False] * len(hand)
            for t in times:
                top = chain[0][0] if chain else a
                alpha = t / top.run_time if top.run_time else 1.0
                for g, i in chain:
                    gt = g.rate_func(alpha) * g.max_end_time
                    st, en = float(g.anims_with_timings["start"][i]), float(g.anims_with_timings["end"][i])
                    alpha = min(1.0, max(0.0, (gt - st) / (en - st))) if en > st else 1.0
                cur = a.rate_func(alpha) * a.max_end_time
                for j, b in enumerate(hand):
                    if abs(cur - b) <= 1e-9 * max(1.0, abs(b)):
                        hit[j] = True
            on[str(fps)] = hit
        rows.append({"depth": len(chain), "chain": [type(g).__name__ for g, _ in chain], "rate": _rname(a.rate_func),
                     "linear": a.rate_func is manim.rate_functions.linear, "run_time": round(float(a.run_time), 9),
                     "max_end": round(float(a.max_end_time), 9), "lag": float(a.lag_ratio),
                     "chain_rates": [_rname(g.rate_func) for g, _ in chain],
                     "members": [[type(m).__name__, _bases(m), round(float(m.run_time), 9), _rname(getattr(m, "rate_func", None)),
                                  isinstance(m, manim.AnimationGroup)] for m in a.animations],
                     "starts": [round(x, 9) for x in starts], "ends": [round(x, 9) for x in ends], "on_frame": on})
    S["events_succ"].append({"t": "succ", "scene": S["name"], "play": S["play"], "line": S["line"],
                             "duration": round(float(scene.duration), 9), "successions": rows})


SUCC_EXACT = os.environ.get("SUCC_EXACT") == "1"


def succ_exact(scene):
    """C3's rule for part 1's Succession refusals, read from the release (a follow-up to the `succ` line, whose rounded
    timings cannot decide a hand-off at a frame boundary). After begin, for each fps in 15, 30, 60, a forked child
    plays the release's loop on this play (t over np.arange(0, duration, 1/fps), `Scene.update_to_time`, then each
    animation's `finish`), with every Succession's `interpolate` logging tau = rate(alpha) * max_end_time (the
    release's own expression) and each member's `begin` and `finish` logging the frame. A member's window runs from
    its begin (member 0: frame 0) to the next member's begin (the last member: the end of the frames, C3's rule); it
    is its own when it starts exactly (tau at its begin frame equals the previous member's end) and its length is
    len(arange(0, r_i, T)). The release's own finish frame of each member is kept beside it."""
    found = []

    def visit(a, chain):
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.Succession):
            found.append((a, chain))
        if isinstance(a, manim.AnimationGroup) and subs:
            for i, b in enumerate(subs):
                visit(b, chain + [(a, i)])

    for a in scene.animations or []:
        visit(a, [])
    if not found:
        return
    recs = []
    for a, chain in found:
        recs.append({"t": "succx", "scene": S["name"], "play": S["play"], "depth": len(chain),
                     "chain": [type(g).__name__ for g, _ in chain], "chain_rates": [_rname(g.rate_func) for g, _ in chain],
                     "rate": _rname(a.rate_func), "linear": a.rate_func is manim.rate_functions.linear,
                     "run_time": float(a.run_time), "duration": float(scene.duration), "max_end": float(a.max_end_time),
                     "lag": float(a.lag_ratio), "ends": [float(x) for x in a.anims_with_timings["end"]],
                     "run_times": [float(m.run_time) for m in a.animations],
                     "members": [[type(m).__name__, _bases(m), isinstance(m, manim.AnimationGroup) and bool(getattr(m, "animations", None))]
                                 for m in a.animations], "windows": {}, "release": {}})
    for fps in (15, 30, 60):
        got = _succ_child(scene, found, fps)
        for r, g in zip(recs, got if isinstance(got, list) else [None] * len(recs)):
            if g is None:
                r["windows"][str(fps)] = {"error": str(got)[:160]}
                continue
            n, taus, begins, finishes, sbegin, sfinish = g
            T = 1 / fps
            win = []
            for i, rt in enumerate(r["run_times"]):
                # a top-level Succession runs from frame 0 to the end of the frames (C3's rule); a nested one from the
                # frame its parent begins it to the frame its parent finishes it
                first = 0 if not r["depth"] else max(0, sbegin if sbegin is not None else 0)
                close = n if not r["depth"] else (sfinish if sfinish is not None else n)
                start = first if i == 0 else begins[i]
                end = close if i == len(r["run_times"]) - 1 else begins[i + 1]
                exact = i == 0 or (start is not None and start in taus and taus[start] == r["ends"][i - 1])
                own = len(np.arange(0, rt, T))
                win.append([start, end, bool(exact), own,
                            bool(exact and start is not None and end is not None and end - start == own)])
            r["windows"][str(fps)] = win
            r["release"][str(fps)] = {"frames": n, "begin": begins, "finish": finishes, "own_begin": sbegin, "own_finish": sfinish}
    S["events_succ"].extend(recs)


def _succ_child(scene, found, fps):
    """In a forked child: the release's loop on this play at `fps`; per Succession (frames, {frame: tau}, member begin
    frames, member finish frames). The parent never runs it."""
    r, w = os.pipe()
    pid = os.fork()
    if pid == 0:
        try:
            os.close(r)
            try:
                F = {"k": -1}
                watch = {id(m): (si, i) for si, (a, _) in enumerate(found) for i, m in enumerate(a.animations)}
                succ = {id(a): si for si, (a, _) in enumerate(found)}
                taus = [dict() for _ in found]
                begins = [[None] * len(a.animations) for a, _ in found]
                finishes = [[None] * len(a.animations) for a, _ in found]
                for si, (a, _) in enumerate(found):
                    begins[si][0] = -1
                _b, _f, _si = Animation.begin, Animation.finish, manim.Succession.interpolate
                _gb, _gf = manim.AnimationGroup.begin, manim.AnimationGroup.finish
                _sb, _sf = manim.Succession.begin, manim.Succession.finish

                own = {"begin": [None] * len(found), "finish": [None] * len(found)}
                for si, (a, ch) in enumerate(found):
                    own["begin"][si] = -1 if not ch else None

                def mark(orig, table, kind):
                    def wrapped(self, *x, **y):
                        loc = watch.get(id(self))
                        if loc is not None and table[loc[0]][loc[1]] is None:
                            table[loc[0]][loc[1]] = F["k"]
                        si = succ.get(id(self))
                        if si is not None and own[kind][si] is None:
                            own[kind][si] = F["k"]
                        return orig(self, *x, **y)
                    return wrapped

                def interp(self, alpha):
                    si = succ.get(id(self))
                    if si is not None and F["k"] >= 0:
                        taus[si][F["k"]] = float(self.rate_func(alpha) * self.max_end_time)
                    return _si(self, alpha)

                Animation.begin, Animation.finish = mark(_b, begins, "begin"), mark(_f, finishes, "finish")
                manim.AnimationGroup.begin = mark(_gb, begins, "begin")
                manim.AnimationGroup.finish = mark(_gf, finishes, "finish")
                manim.Succession.begin, manim.Succession.finish = mark(_sb, begins, "begin"), mark(_sf, finishes, "finish")
                manim.Succession.interpolate = interp
                scene.last_t = 0
                times = np.arange(0, scene.duration, 1 / fps)
                for k, t in enumerate(times):
                    F["k"] = k
                    scene.update_to_time(t)
                F["k"] = len(times)
                for a in scene.animations:
                    a.finish()
                data = pickle.dumps([(len(times), taus[si], begins[si], finishes[si], own["begin"][si], own["finish"][si])
                                     for si in range(len(found))])
            except BaseException as e:  # noqa: BLE001
                data = pickle.dumps(f"raise: {type(e).__name__}: {str(e)[:120]}")
            v = memoryview(data)
            while v:
                v = v[os.write(w, v):]
        finally:
            os._exit(0)
    os.close(w)
    buf, awake, last = [], 0.0, time.monotonic()
    while True:
        ready, _, _ = select.select([r], [], [], 0.5)
        now = time.monotonic()
        awake, last = awake + min(now - last, 1.0), now
        if ready:
            chunk = os.read(r, 1 << 20)
            if not chunk:
                break
            buf.append(chunk)
        elif awake > 120:
            os.kill(pid, signal.SIGKILL)
            os.waitpid(pid, 0)
            os.close(r)
            return "timeout"
    os.waitpid(pid, 0)
    os.close(r)
    return pickle.loads(b"".join(buf)) if buf else "died"


# ---- Extended writers (C3's ask, 2026-12-12 17:0xZ, for the footprint by receiver and presence): the WRITERS=1
# leaves and their mobject-family pairs ("old", the 227's reading), and beside them each leaf's footprint widened by
# the second object the frame-clock plan's _RECEIVERS table says it writes: a ReplacementTransform's, Clockwise- or
# CounterclockwiseTransform's target; a FadeTransform(Pieces)'s `to_add_on_completion` (the release's mobject holds a
# copy of it); and, for a leaf under a TransformMatching group, the group's source (`to_remove[0]`) and `to_add`
# families. A TransformMatching group is one unit: its own pieces never pair with each other in "x". A line per play
# with an old or an extended pair.
from manim.animation.transform_matching_parts import TransformMatchingAbstractBase as _TMB


def _famof(m):
    return frozenset(id(x) for x in m.get_family()) if isinstance(m, manim.Mobject) else frozenset()


def _wxplace(anims, tm, out_):
    for a in anims:
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            _wxplace(subs, a if (tm is None and isinstance(a, _TMB)) else tm, out_)
            continue
        fam = _famof(getattr(a, "mobject", None))
        x, why = fam, []
        if isinstance(a, manim.FadeTransform):
            x, why = x | _famof(getattr(a, "to_add_on_completion", None)), ["to_add_on_completion"]
        elif isinstance(a, (manim.ReplacementTransform, manim.ClockwiseTransform, manim.CounterclockwiseTransform)):
            x, why = x | _famof(getattr(a, "target_mobject", None)), ["target_mobject"]
        if tm is not None:
            x = x | _famof(tm.to_remove[0]) | _famof(tm.to_add)
            why = why + ["tm:" + type(tm).__name__]
        out_.append({"cls": type(a).__name__, "fam": fam, "x": x, "why": why,
                     "unit": ("tm", id(tm)) if tm is not None else ("leaf", len(out_))})
    return out_


def wx_record(self):
    L = _wxplace(self.animations or [], None, [])
    n = len(L)
    old = [[i, j, len(L[i]["fam"] & L[j]["fam"])] for i in range(n) for j in range(i + 1, n) if L[i]["fam"] & L[j]["fam"]]
    xp = [[i, j, len(L[i]["x"] & L[j]["x"])] for i in range(n) for j in range(i + 1, n)
          if L[i]["unit"] != L[j]["unit"] and L[i]["x"] & L[j]["x"]]
    if old or xp:
        out.write(json.dumps({"t": "wx", "scene": S["name"], "play": S["play"], "line": S["line"],
                              "leaves": [{"cls": l["cls"], "why": l["why"], "unit": l["unit"][0] if l["unit"][0] == "leaf" else "tm",
                                          "fam_n": len(l["fam"]), "x_n": len(l["x"])} for l in L],
                              "old": old, "x": xp}) + "\n")


# ---- Play shapes (WRITERS=4; C3's ask, 2026-12-12 ~18:5xZ, part 1's admitted shapes): a line per play with a group
# or two or more leaves: its tree (each group's kind by the release's class hierarchy, Succession, LaggedStart or
# AnimationGroup, its class, lag ratio, and every node's start and end on the play's clock, placed through
# anims_with_timings and mapped linearly from group time as the writers rider does), the leaves in _wxplace's order,
# and the mobject-family ("old") and extended-footprint ("x") pairs of the extended-writers rider.
def _kind(a):
    return "Succession" if isinstance(a, manim.Succession) else "LaggedStart" if isinstance(a, manim.LaggedStart) else "AnimationGroup"


def _tree(a, t0, scale, leaves):
    subs = getattr(a, "animations", None)
    if isinstance(a, manim.AnimationGroup) and subs:
        k = float(a.run_time) / float(a.max_end_time) if a.max_end_time else 0.0
        kids = [_tree(row["anim"], t0 + float(row["start"]) * k * scale, scale * k, leaves) for row in a.anims_with_timings]
        return {"k": _kind(a), "c": type(a).__name__, "lag": float(a.lag_ratio), "s": t0, "e": t0 + float(a.run_time) * scale, "m": kids}
    leaves.append(1)
    node = {"c": type(a).__name__, "s": t0, "e": t0 + float(a.run_time) * scale, "i": len(leaves) - 1}
    if LEAFX:
        node.update(_leafx(a))
    return node


# WRITERS=5 (C3's ask, 2026-12-12 ~19:35Z, the short-item guards G1-G4): per leaf, its own lag ratio; how many members of
# its receiver's family have points; its rate function's name, whether that name is one of part 1's proved rates
# (Compiler._PROVED_RATES at babd4a6df, matched by name), and its values at progress 1, 1.001, 1.25, 1.5 and 2; and
# whether any member of the receiver's family carries a dt (time-based) updater, or a non-dt one, before the play's begin.
_PROVED = {"linear", "smooth", "smoothstep", "smootherstep", "smoothererstep", "rush_into", "rush_from", "slow_into",
           "double_smooth", *(f"ease_{w}_{k}" for w in ("in", "out", "in_out")
                              for k in ("sine", "quad", "cubic", "quart", "quint", "expo", "circ"))}


def _leafx(a):
    m = getattr(a, "mobject", None)
    fam = m.get_family() if isinstance(m, manim.Mobject) else []
    rf = getattr(a, "rate_func", None)
    name = getattr(rf, "__name__", None)
    try:
        vals = [float(rf(x)) for x in (1.0, 1.001, 1.25, 1.5, 2.0)]
    except Exception as e:  # noqa: BLE001
        vals = f"{type(e).__name__}"
    dtu = ndu = False
    for f in fam:
        for u in getattr(f, "updaters", ()) or ():
            try:
                timed = "dt" in inspect.signature(u).parameters
            except (TypeError, ValueError):
                timed = False
            dtu, ndu = dtu or timed, ndu or not timed
    return {"lag": float(getattr(a, "lag_ratio", 0.0) or 0.0), "pm": sum(1 for f in fam if f.has_points()),
            "rf": name, "proved": name in _PROVED, "r1": vals, "dtu": dtu, "ndu": ndu}


def shapes_record(self):
    leaves = []
    top = [_tree(a, 0.0, 1.0, leaves) for a in (self.animations or [])]
    if len(leaves) < 2 and not any("m" in t for t in top):
        return
    L = _wxplace(self.animations or [], None, [])
    n = len(L)
    old = [[i, j] for i in range(n) for j in range(i + 1, n) if L[i]["fam"] & L[j]["fam"]]
    xp = [[i, j] for i in range(n) for j in range(i + 1, n) if L[i]["unit"] != L[j]["unit"] and L[i]["x"] & L[j]["x"]]
    out.write(json.dumps({"t": "shape", "scene": S["name"], "play": S["play"], "line": S["line"], "duration": float(self.duration),
                          "top": top, "n_leaves": n, "old": old, "x": xp}) + "\n")


# ---- the dt-0 rider (C3's ask, 2026-12-12): at a play's first frame Manim interpolates to 0 and then calls the
# updaters with dt 0, so an updater reads the play's animations at progress 0; the engine's zero step reads the
# value in force before the play. Twin children forked after begin(): R runs that call as the full loop does, S runs
# it with the animated families put back to their pre-begin values; both then step frame 1 and the play's end, and
# their state digests are compared. The parent never runs an extra call: the pass's own records are untouched.
DT0 = os.environ.get("DT0") == "1"
DT0_LIMIT = float(os.environ.get("DT0_LIMIT", "60"))
import functools, types, weakref  # noqa: E402,E401


def _leaves(anims):
    for a in anims:
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            yield from _leaves(subs)
        else:
            yield a


def _state(m):
    """The values a play's begin can write on a member: its float arrays and its numbers (no bools, so a swap never
    touches `updating_suspended`)."""
    st = {}
    for k, v in m.__dict__.items():
        if isinstance(v, np.ndarray) and v.dtype.kind == "f":
            st[k] = v.copy()
        elif isinstance(v, (int, float, np.integer, np.floating)) and not isinstance(v, bool):
            st[k] = v  # ints too: begin can rewrite an int width as a float, and the swap must put back either
    return st


def _apply(pairs):
    for m, st in pairs:
        for k, v in st.items():
            m.__dict__[k] = v.copy() if isinstance(v, np.ndarray) else v


def _same(a, b, m):
    """Pre-begin state `a` against the member's state now `b`; a key on one side only is compared with the raw
    attribute (a stroke width set as the int 4 that begin rewrites as 4.0 is unchanged)."""
    for k in a.keys() | b.keys():
        v, w = a.get(k, m.__dict__.get(k)), b.get(k, m.__dict__.get(k))
        if isinstance(v, (int, float, np.number)) and isinstance(w, (int, float, np.number)) and not isinstance(v, bool):
            if float(v) != float(w) and not (v != v and w != w):
                return False
            continue
        if isinstance(v, np.ndarray) and isinstance(w, np.ndarray):
            if v.shape != w.shape or not np.array_equal(v, w, equal_nan=True):
                return False
        elif type(v) is not type(w):
            return False
    return True


def _live(scene):
    """Live updaters after begin: (holder, function, takes dt); a scene updater has holder None."""
    out_ = []
    for top in scene.mobjects:
        for m in top.get_family():
            if m.updaters and not m.updating_suspended:
                for f in m.updaters:
                    try:
                        has = "dt" in inspect.signature(f).parameters
                    except (TypeError, ValueError):
                        has = False
                    out_.append((m, f, has))
    for f in getattr(scene, "updaters", []) or []:
        out_.append((None, f, True))
    return out_


def _reached(f):
    """What an updater can reach as C3 drew it: bound self, closure cells, defaults, partial arguments, and the
    globals its code names (one level into containers). Not a strict bound: helpers it calls are not followed."""
    objs, fn = [], f
    if isinstance(f, functools.partial):
        objs += list(f.args) + list(f.keywords.values())
        fn = f.func
    if hasattr(fn, "__self__"):
        objs.append(fn.__self__)
    fn = getattr(fn, "__func__", fn)
    for c in getattr(fn, "__closure__", None) or ():
        try:
            objs.append(c.cell_contents)
        except ValueError:
            pass
    objs += list(getattr(fn, "__defaults__", None) or ())
    g, code = getattr(fn, "__globals__", {}), getattr(fn, "__code__", None)
    for n in (code.co_names if code else ()):
        if n in g:
            objs.append(g[n])
    flat = []
    for o in objs:
        if isinstance(o, (list, tuple, set)):
            flat += list(o)
        elif isinstance(o, dict):
            flat += list(o.values())
        else:
            flat.append(o)
    return flat


def _reach_ids(holder, f, scene):
    ids = {id(m) for m in holder.get_family()} if holder is not None else set()
    for o in _reached(f):
        if o is scene:
            return None  # reaches everything the scene holds
        if isinstance(o, manim.Mobject):
            ids |= {id(m) for m in o.get_family()}
    return ids


def dt0_before(scene):
    anims = scene.animations or []
    D = S["dt0"]
    for a in _leaves(anims):  # sources of this scene's ReplacementTransforms, held weakly (id bookkeeping only)
        if isinstance(a, manim.ReplacementTransform) and isinstance(getattr(a, "mobject", None), manim.Mobject):
            S["replaced"][id(a.mobject)] = a.mobject
    if all(isinstance(a, manim.Wait) for a in anims):
        return None
    if not (getattr(scene, "updaters", None) or any(m.updaters for t in scene.mobjects for m in t.get_family())):
        return None
    D["with_updaters"] += 1
    leaves = []
    for a in _leaves(anims):
        mob = getattr(a, "mobject", None)
        if isinstance(a, manim.Wait) or mob is None:
            continue
        fam = mob.get_family()
        leaves.append((type(a).__name__, mob, [(m, _state(m)) for m in fam], len(fam), {id(m) for m in fam}))
    return leaves


def _digest(scene, live):
    def num(v):
        if isinstance(v, np.ndarray):
            if v.dtype.kind == "f":
                return np.round(v.astype(np.float64), 6).tobytes() + repr(v.shape).encode()
            if v.dtype.kind in "iub":
                return v.tobytes() + repr(v.shape).encode()
            return None
        if isinstance(v, bool):
            return repr(v).encode()
        if isinstance(v, (int, np.integer)):
            return repr(int(v)).encode()
        if isinstance(v, (float, np.floating)):
            return repr(round(float(v), 6)).encode()
        if isinstance(v, (list, tuple)) and len(v) <= 64 and all(isinstance(x, (int, float, np.number)) and not isinstance(x, bool) for x in v):
            return repr([round(float(x), 6) for x in v]).encode()
        return None

    def of(d):
        h = hashlib.blake2b(digest_size=12)
        for k in sorted(d, key=str):
            b = num(d[k])
            if b is not None:
                h.update(str(k).encode() + b"=" + b + b";")
        return h.hexdigest()

    out_ = {}  # members keyed by their place (top index, family index): an id differs between twins that allocate differently
    for ti, top in enumerate(scene.mobjects):
        for fi, m in enumerate(top.get_family()):
            out_[("m", ti, fi)] = of(m.__dict__) + ":" + str(len(m.submobjects)) + ":" + type(m).__name__
            if os.environ.get("DT0_DUMP"):
                for k, v in m.__dict__.items():
                    b = num(v)
                    if b is not None:
                        out_[("a", ti, fi, k)] = hashlib.blake2b(b, digest_size=8).hexdigest()
    for i, (holder, f, _) in enumerate(live):
        cells = {}
        for j, o in enumerate(_reached(f)):
            if isinstance(o, (manim.Mobject, manim.Scene, types.ModuleType)) or callable(o):
                continue
            b = num(o)
            if b is not None:
                cells[j] = o
            elif hasattr(o, "__dict__") and not isinstance(o, type):
                for k, v in vars(o).items():
                    cells[f"{j}.{k}"] = v
        out_[("u", i)] = of(cells)
    for k, v in scene.__dict__.items():
        if k not in ("last_t", "duration") and num(v) is not None:
            out_[("s", k)] = of({k: v})
    return out_


def _send(fd, obj):
    data = pickle.dumps(obj)
    v = memoryview(len(data).to_bytes(8, "big") + data)
    while v:
        v = v[os.write(fd, v):]


def _child_main(scene, live, swaps, w, cmd):
    """In the child: the frame-0 call (with the swap for S), its digest; then, only if the parent asks, frame 1 and
    the play's end with their digests."""
    try:
        scene.last_t = 0
        for a in scene.animations:
            a.update_mobjects(0)
            a.interpolate(0)
        if swaps:
            _apply(swaps)
        scene.update_mobjects(0)
        scene.update_meshes(0)
        scene.update_self(0)
        # no restore: the swapped members themselves are left out of the frame-0 comparison (an updater's write that
        # equals the swapped value cannot be told from no write), and the next frame's interpolate rewrites them
        _send(w, ("ok", _digest(scene, live)))
        if os.read(cmd, 1) != b"c":
            return
        t1 = 1.0 / config.frame_rate
        if t1 < scene.duration:
            scene.update_to_time(t1)
        d1 = _digest(scene, live)
        scene.update_to_time(scene.duration)
        for a in scene.animations:
            a.finish()
            a.clean_up_from_scene(scene)
        scene.update_mobjects(0)
        _send(w, ("ok", [d1, _digest(scene, live)]))
    except BaseException as e:  # noqa: BLE001
        _send(w, ("raise", type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:160]))


class _Child:
    """A forked twin. The deadline counts only time this process was awake (each poll adds at most 1 s), so a
    freeze of the whole process group is never read as a child's hang."""

    def __init__(self, scene, live, swaps):
        r, w = os.pipe()
        cr, cw = os.pipe()
        self.pid = os.fork()
        if self.pid == 0:
            try:
                os.close(r)
                os.close(cw)
                _child_main(scene, live, swaps, w, cr)
            finally:
                os._exit(0)
        os.close(w)
        os.close(cr)
        self.r, self.cmd, self.buf, self.done = r, cw, b"", False

    def get(self):
        awake, last = 0.0, time.monotonic()
        while True:
            if len(self.buf) >= 8:
                n = int.from_bytes(self.buf[:8], "big")
                if len(self.buf) >= 8 + n:
                    obj = pickle.loads(self.buf[8:8 + n])
                    self.buf = self.buf[8 + n:]
                    return obj
            ready, _, _ = select.select([self.r], [], [], 0.5)
            now = time.monotonic()
            awake, last = awake + min(now - last, 1.0), now
            if ready:
                chunk = os.read(self.r, 1 << 20)
                if not chunk:
                    self.close()
                    return ("died", "no result")
                self.buf += chunk
            elif awake > DT0_LIMIT:
                self.close(kill=True)
                return ("timeout", round(awake, 1))

    def go(self, more):
        try:
            os.write(self.cmd, b"c" if more else b"q")
        except OSError:
            pass

    def close(self, kill=False):
        if self.done:
            return
        self.done = True
        if kill:
            try:
                os.kill(self.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        for fd in (self.r, self.cmd):
            try:
                os.close(fd)
            except OSError:
                pass
        os.waitpid(self.pid, 0)


def dt0_after(scene, leaves):
    D = S["dt0"]
    authored, structural = [], False
    for i, (cls, mob, pairs, n, ids) in enumerate(leaves):
        fam = mob.get_family()
        if len(fam) != n or {id(m) for m in fam} != ids:
            structural = True
        if any(not _same(st, _state(m), m) for m, st in pairs):
            authored.append(i)
    if structural:
        D["structural_any"] += 1
    live = _live(scene)
    if live:  # C3's reach bound by animation class and side: can a live updater reach the leaf's mobject or target?
        reach_sets = [(_reach_ids(h, f, scene), has) for h, f, has in live]
        by = {}
        for cls, mob, pairs, n, ids in leaves:
            leaf = next((a for a in _leaves(scene.animations) if getattr(a, "mobject", None) is mob), None)
            tgt = getattr(leaf, "target_mobject", None) if leaf is not None else None
            sides = [ids | {id(m) for m in mob.get_family()},
                     {id(m) for m in tgt.get_family()} if isinstance(tgt, manim.Mobject) else set()]
            row = by.setdefault(cls, [0, 0, 0, 0])
            for si, side in enumerate(sides):
                if side:
                    row[2 * si] = max(row[2 * si], sum(1 for r, h in reach_sets if h and (r is None or r & side)))
                    row[2 * si + 1] = max(row[2 * si + 1], sum(1 for r, h in reach_sets if not h and (r is None or r & side)))
        on_scene = {id(m) for t in scene.mobjects for m in t.get_family()}
        gone = set()
        for k, src in list(S["replaced"].items()):
            if not any(a.mobject is src for a in _leaves(scene.animations) if isinstance(a, manim.ReplacementTransform)):
                if id(src) not in on_scene:
                    gone |= {id(m) for m in src.get_family()}
        if gone:  # an earlier ReplacementTransform's source, off the scene now
            by["replaced_source"] = [sum(1 for r, h in reach_sets if h and (r is None or r & gone)),
                                     sum(1 for r, h in reach_sets if not h and (r is None or r & gone)), 0, 0]
        by = {c: r for c, r in by.items() if any(r)}
        if by:
            D["records"].append({"t": "dt0reach", "scene": S["name"], "play": S["play"], "by": by})
    if not authored:
        return
    D["authored"] += 1
    if not live:
        return
    D["candidates"] += 1
    a_ids = set().union(*(leaves[i][4] for i in authored)) | {id(m) for i in authored for m in leaves[i][1].get_family()}
    reach = []
    for holder, f, has in live:
        ids = _reach_ids(holder, f, scene)
        reach.append(ids is None or bool(ids & a_ids))
    rec = {"t": "dt0", "scene": S["name"], "play": S["play"], "line": S["line"], "structural": structural,
           "authored": [leaves[i][0] for i in authored], "live_dt": sum(1 for _, _, h in live if h),
           "live_nodt": sum(1 for _, _, h in live if not h),
           "reach_dt": sum(1 for (_, _, h), x in zip(live, reach) if h and x),
           "reach_nodt": sum(1 for (_, _, h), x in zip(live, reach) if not h and x)}
    swaps = [p for i in authored for p in leaves[i][2]]
    t0 = time.monotonic()
    if os.environ.get("DT0_DEBUG") and not S.get("dbg"):
        import threading
        S["dbg"] = 1
        sys.stderr.write(f"threads py={[t.name for t in threading.enumerate()]} os={len(os.listdir(f'/proc/{os.getpid()}/task')) if os.path.isdir('/proc') else '?'}\n")
    # the twins run one at a time (each waits after frame 0), so they never race on Manim's file caches
    cR = _Child(scene, live, None)
    R = cR.get()
    cS = _Child(scene, live, swaps)
    Sx = cS.get()
    rec["children"] = 2
    if R[0] != "ok" or Sx[0] != "ok":
        bad = R if R[0] != "ok" else Sx
        rec.update(outcome=bad[0], why=bad[1])
        for c in (cR, cS):
            c.go(False)
            c.close()
    else:
        R0, S0 = R[1], Sx[1]
        place0 = {id(m): (ti, fi) for ti, top in enumerate(scene.mobjects) for fi, m in enumerate(top.get_family())}
        swapped = {place0[id(m)] for m, _ in swaps if id(m) in place0}
        diff0 = {k for k in (R0.keys() | S0.keys()) if R0.get(k) != S0.get(k)
                 and not (k[0] in ("m", "a") and (k[1], k[2]) in swapped)}
        rec["outcome"] = "differs" if diff0 else "same"
        cR.go(bool(diff0))
        R1 = cR.get() if diff0 else None
        cS.go(bool(diff0))
        S1 = cS.get() if diff0 else None
        if diff0:
            if R1[0] == "ok" and S1[0] == "ok":
                later = [(R1[1][j], S1[1][j]) for j in (0, 1)]
                rec["persists"] = any(x.get(k) != y.get(k) for x, y in later for k in x.keys() | y.keys())
            else:
                rec["persists"], rec["later"] = None, (R1 if R1[0] != "ok" else S1)[:2]
                later = []
        for c in (cR, cS):
            c.close()
        if diff0:
            by = []
            for i in authored:
                ci = _Child(scene, live, leaves[i][2])
                Si = ci.get()
                ci.go(False)
                ci.close()
                rec["children"] += 1
                if Si[0] == "ok" and any(R0.get(k) != Si[1].get(k) for k in R0.keys() | Si[1].keys()
                                         if not (k[0] in ("m", "a") and (k[1], k[2]) in swapped)):
                    by.append(leaves[i][0])
            rec["by"] = by or ["joint"]
            place = {id(m): ("m", ti, fi) for ti, top in enumerate(scene.mobjects) for fi, m in enumerate(top.get_family())}
            ups = []
            for j, (holder, f, has) in enumerate(live):
                keys = ({place.get(id(m)) for m in holder.get_family()} if holder is not None else {k for k in diff0 if k[0] == "s"}) | {("u", j)}
                if keys & diff0:
                    ups.append({"dt": has, "holder": type(holder).__name__ if holder is not None else "Scene",
                                "persists": None if not later else any(x.get(k) != y.get(k) for x, y in later for k in keys)})
            rec["updaters"] = ups
            rec["scene_attrs"] = sorted(k[1] for k in diff0 if k[0] == "s")[:12]
            cls_of = {place[id(m)]: type(m).__name__ for top in scene.mobjects for m in top.get_family()}
            rec["members"] = sorted({cls_of.get(k, "new") for k in diff0 if k[0] == "m"})[:12]
            if os.environ.get("DT0_DUMP"):
                rec["attrs"] = sorted({str(k) for k in diff0 if k[0] == "a"})[:20]
    rec["ms"] = round((time.monotonic() - t0) * 1000, 1)
    D["records"].append(rec)


EDITS = ("add", "remove", "bring_to_front", "bring_to_back", "clear", "replace", "add_foreground_mobjects",
         "remove_foreground_mobjects")


def edit(name, orig):
    def wrapped(self, *a, **k):
        if not S.get("inplay") and S.get("depth", 0) == 0:
            S["events"].append(["edit", name, owner_line(), len(a)])
        S["depth"] = S.get("depth", 0) + 1
        try:
            return orig(self, *a, **k)
        finally:
            S["depth"] -= 1
    return wrapped


for _n in EDITS:
    setattr(manim.Scene, _n, edit(_n, getattr(manim.Scene, _n)))


manim.Scene.begin_animations = begin_animations
_skip = CairoRenderer.update_skipping_status


def update_skipping_status(self):
    _skip(self)
    self.skip_animations = True


CairoRenderer.update_skipping_status = update_skipping_status
manim.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


os.chdir(WORK)
module_path = pathlib.Path(WORK, MODULE)
sys.path[:0] = [str(module_path.parent), WORK]
settle()
np.random.seed(0)
spec = importlib.util.spec_from_file_location(module_path.stem, module_path)
module = importlib.util.module_from_spec(spec)
sys.modules[module_path.stem] = module
try:
    spec.loader.exec_module(module)
except BaseException as e:
    out.write(json.dumps({"t": "module", "error": type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]}) + "\n")
    sys.exit(0)
scenes = [c for c in vars(module).values() if isinstance(c, type) and issubclass(c, manim.Scene)
          and c.__module__ == module_path.stem and "construct" in vars(c)]
if ONLY:
    scenes = [c for c in scenes if c.__name__ in ONLY]
out.write(json.dumps({"t": "module", "scenes": len(scenes)}) + "\n"); out.flush()
for cls in scenes:
    settle()
    np.random.seed(0)
    S.update(play=-1, name=cls.__name__, plays=0, ids={}, events=[], inplay=False, depth=0)
    S["events_succ"] = []
    S["replaced"] = weakref.WeakValueDictionary()
    S["dt0"] = {"with_updaters": 0, "authored": 0, "candidates": 0, "structural_any": 0, "errors": [], "records": [],
                "seconds": 0.0}
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    out.write(json.dumps({"t": "scene", "scene": cls.__name__, "error": err, "plays": S["plays"], "events": S["events"]}) + "\n")
    out.flush()
    for rec in S["events_succ"]:
        out.write(json.dumps(rec) + "\n")
    out.flush()
    if DT0:
        D = S["dt0"]
        for rec in D.pop("records"):
            out.write(json.dumps(rec) + "\n")
        out.write(json.dumps({"t": "dt0scene", "scene": cls.__name__, **{k: (round(v, 3) if isinstance(v, float) else v)
                                                                       for k, v in D.items()}}) + "\n")
        out.flush()

