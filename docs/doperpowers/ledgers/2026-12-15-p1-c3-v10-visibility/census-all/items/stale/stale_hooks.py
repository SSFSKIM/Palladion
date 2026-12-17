# ---- M1 for V10 and V11 (C3, 2026-12-17): the stale-at-play probe. Does a play draw an object in a state its updaters
# would no longer give (OFF-LIST-STALE: never added, or removed and not re-added, while its inputs changed)? CE draws the
# old state through the play and jumps when finish() resumes the updaters; Palladion draws the current state.
# At each Scene.play entry, before compile and begin, the subjects are every animation's mobject family member with an
# updater (suspended or not). One forked child per play measures them and reports through a pipe, then os._exit(0)s,
# so nothing it runs reaches this process: per subject, its family's points, the scene list's other points and every
# ValueTracker's value are taken; `x.resume_updating(recursive=False)` runs its own updaters at dt 0 (on x itself: the
# child is a copy of the whole process, and always_redraw's updater writes the object it closes over, not its argument);
# then the family's points are compared (max over corresponding points, or Hausdorff when the counts differ; stale above
# 1 px at 1080p, config.frame_height / 1080 units), paint apart, and a change outside x's family or to a tracker marks
# the subject unmeasured. Record-only; every failure is counted in ST["errors"], never raised.
import os as _st_os  # noqa: E402
import select as _st_select  # noqa: E402
import signal as _st_signal  # noqa: E402
import gc as _st_gc  # noqa: E402
import posix as _st_posix  # noqa: E402  (the real _exit: P1 turns os._exit into a SystemExit)
import hashlib  # noqa: E402
import time  # noqa: E402

ST = {}
_ST_CAP = 400
_ST_TIMEOUT = 60.0


def _st_reset():
    ST.clear()
    ST.update(ever=set(), rows=[], n_rows=0, plays=0, probed=0, errors=C.Counter(), begin_new=0, alive=[])


def _st_err(where, ex):
    ST["errors"][where + " " + type(ex).__name__] += 1


def _st_site():
    f, first = sys._getframe(2), None
    while f is not None:
        if _scene_code(f):
            here = f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
            if f.f_code.co_name in ("play", "wait") and isinstance(f.f_locals.get("self"), manim.Scene):
                first = first or here
            else:
                return here
        f = f.f_back
    return first or "?"


def _st_anims(items, out_):
    for a in items:
        if isinstance(a, manim.AnimationGroup):
            out_.append(a)
            _st_anims(list(a.animations), out_)
        elif isinstance(a, (manim.Animation, manim.Mobject)) or hasattr(a, "mobject"):
            out_.append(a)


def _st_pts(m):
    arrs = [x.__dict__.get("points") for x in m.get_family()]
    arrs = [p for p in arrs if isinstance(p, np.ndarray) and len(p)]
    return np.concatenate(arrs) if arrs else np.zeros((0, 3))


_ST_STYLE = ("fill_rgbas", "stroke_rgbas", "stroke_width", "background_stroke_rgbas", "background_stroke_width",
             "sheen_factor", "sheen_direction")


def _st_paint(m):
    """Each family member's paint, copied (compared by `_st_paint_differs`)."""
    return [{k: (np.array(x.__dict__.get(k)) if isinstance(x.__dict__.get(k), np.ndarray) else x.__dict__.get(k))
             for k in _ST_STYLE} for x in m.get_family()]


def _st_paint_differs(a, b):
    """Alpha first: every rgba array's alpha always compared, its colour only where either side's alpha is above 0;
    widths, sheen and background stroke as values; 1/255 for colour and alpha, 1e-3 for the rest."""
    if len(a) != len(b):
        return True
    for x, y in zip(a, b):
        for k in _ST_STYLE:
            u, v = x.get(k), y.get(k)
            if isinstance(u, np.ndarray) or isinstance(v, np.ndarray):
                try:
                    ua, va = np.atleast_1d(np.asarray(u, float)), np.atleast_1d(np.asarray(v, float))
                    n = max(len(ua), len(va))
                    if not n:
                        continue
                    ua, va = np.resize(ua, (n,) + ua.shape[1:]), np.resize(va, (n,) + va.shape[1:])
                    if "rgba" in k and ua.ndim == 2 and ua.shape[1] == 4 and ua.shape == va.shape:
                        if np.abs(ua[:, 3] - va[:, 3]).max() > 1 / 255:
                            return True
                        shown = np.maximum(ua[:, 3], va[:, 3]) > 0
                        if shown.any() and np.abs(ua[shown, :3] - va[shown, :3]).max() > 1 / 255:
                            return True
                    elif np.abs(ua - va).max() > (1 / 255 if "rgba" in k else 1e-3):
                        return True
                except Exception:  # noqa: BLE001
                    return True
            elif u != v and not (isinstance(u, float) and isinstance(v, float) and abs(u - v) <= 1e-3):
                return True
    return False


def _st_dist(p, q):
    if len(p) == len(q):
        return float(np.max(np.linalg.norm(p - q, axis=1))) if len(p) else 0.0
    if not len(p) or not len(q):
        return float("inf")
    a, b = p[:: max(1, len(p) // 2000)], q[:: max(1, len(q) // 2000)]
    d = np.linalg.norm(a[:, None, :] - b[None, :, :], axis=2)
    return float(max(d.min(1).max(), d.min(0).max()))


def _st_world(scene, skip):
    """A digest of what an updater could write outside its subject: the scene list's other members' points and paint,
    and every ValueTracker's value (trackers are often off the list)."""
    out_ = {}
    objs = list(scene.get_mobject_family_members())
    objs += [o for o in _st_gc.get_objects() if isinstance(o, manim.ValueTracker)]
    for x in objs:
        if id(x) in skip or id(x) in out_:
            continue
        p = x.__dict__.get("points")
        if isinstance(p, np.ndarray):
            out_[id(x)] = (x, hashlib.blake2b(np.ascontiguousarray(p).tobytes(), digest_size=8).digest())
    return out_


def _st_moved(w0, w1):
    """Whether an object present in both digests changed (objects made or dropped by the update do not count)."""
    return any(i in w1 and w1[i][1] != v[1] for i, v in w0.items())


def _st_child(scene, subjects, wfd):
    """In the forked child: measure each subject, write one JSON list to the pipe, and leave without cleanup."""
    global _note
    res = []
    unit = float(manim.config.frame_height) / 1080
    dirty = False
    read = {}
    _note_orig = _note

    def _note_w(c, o, *a, **k):  # P1's read hooks report every object an updater step reads here
        read[id(o)] = o
        return _note_orig(c, o, *a, **k)
    _note = _note_w
    try:
        on = {id(y) for y in scene.get_mobject_family_members()}
        for x in subjects:
            fam = {id(y) for y in x.get_family()}
            try:
                if dirty:
                    res.append({"status": "unmeasured: after another subject's outside write"})
                    continue
                pre, paint0, w0 = _st_pts(x), _st_paint(x), _st_world(scene, fam)
                read.clear()
                x.resume_updating(recursive=False)
                post, paint1 = _st_pts(x), _st_paint(x)
                outside = _st_moved(w0, _st_world(scene, fam))
                # a follower chain: x's updater read another off-list object that has updaters of its own, whose
                # state one update(0) here may resolve in another order than CE's
                chain = sorted({type(o).__name__ for i, o in read.items() if i not in fam and i not in on
                                and isinstance(o, manim.Mobject) and any(y.updaters for y in o.get_family())})
                d = _st_dist(pre, post)
                if outside:
                    dirty = True
                res.append({"status": "unmeasured: writes outside its object" if outside else
                            "chain: reads another off-list follower" if chain else
                            "stale" if d > unit else "fresh", "dist": d, "dist_px": d / unit if d != float("inf")
                            else None, "paint_differs": _st_paint_differs(paint0, paint1), "n_pre": len(pre), "n_post": len(post),
                            "chain": chain or None})
            except Exception as ex:  # noqa: BLE001
                res.append({"status": "unmeasured: " + type(ex).__name__})
    except BaseException:  # noqa: BLE001
        pass
    try:
        data = json.dumps(res, default=str).encode()
        while data:
            n = _st_os.write(wfd, data)
            data = data[n:]
    finally:
        _st_posix._exit(0)


def _st_probe(scene, subjects):
    rfd, wfd = _st_os.pipe()
    pid = _st_os.fork()
    if pid == 0:
        _st_os.close(rfd)
        _st_child(scene, subjects, wfd)
    _st_os.close(wfd)
    buf, deadline = b"", time.monotonic() + _ST_TIMEOUT
    try:
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                _st_os.kill(pid, _st_signal.SIGKILL)  # this probe's own child, by its pid
                ST["errors"]["probe timeout"] += 1
                break
            r, _, _ = _st_select.select([rfd], [], [], left)
            if not r:
                continue
            chunk = _st_os.read(rfd, 65536)
            if not chunk:
                break
            buf += chunk
    finally:
        _st_os.close(rfd)
        _st_os.waitpid(pid, 0)
    try:
        return json.loads(buf.decode()) if buf else None
    except Exception as ex:  # noqa: BLE001
        _st_err("probe json", ex)
        return None


_st_add = manim.Scene.add


def _st_add_w(self, *mobjects):
    r = _st_add(self, *mobjects)
    try:
        for m in mobjects:
            if isinstance(m, manim.Mobject):
                ST["ever"].update(id(x) for x in m.get_family())
                ST["alive"].append(m)
    except Exception as ex:  # noqa: BLE001
        _st_err("add", ex)
    return r


manim.Scene.add = _st_add_w
_st_play_inner = manim.Scene.play


def _st_play_w(self, *args, **kwargs):
    ST["plays"] += 1
    seen = set()
    try:
        line = _st_site()
        on = {id(x) for x in self.get_mobject_family_members()}
        ST["ever"] |= on
        anims = []
        _st_anims(list(args), anims)
        subjects, meta = [], []
        for a in anims:
            mob = a if isinstance(a, manim.Mobject) else getattr(a, "mobject", None)
            if not isinstance(mob, manim.Mobject):
                continue
            for x in mob.get_family():
                if id(x) in seen or not x.updaters:
                    continue
                seen.add(id(x))
                subjects.append(x)
                meta.append({"anim": type(a).__name__, "subject": type(x).__name__,
                             "on_list": "on" if id(x) in on else "removed" if id(x) in ST["ever"] else "never added"})
        if subjects:
            ST["probed"] += 1
            res = _st_probe(self, subjects)
            for i, md in enumerate(meta):
                r = (res[i] if res is not None and i < len(res) else {"status": "unmeasured: no answer"})
                ST["n_rows"] += 1
                if len(ST["rows"]) < _ST_CAP:
                    ST["rows"].append({"play": S["play"], "frame": S["frame"], "line": line, **md, **r})
                ST["alive"].append(subjects[i])
    except Exception as ex:  # noqa: BLE001
        _st_err("play", ex)
    ST["entry_seen"] = seen
    try:
        return _st_play_inner(self, *args, **kwargs)
    finally:
        try:
            ST["ever"].update(id(x) for x in self.get_mobject_family_members())
        except Exception as ex:  # noqa: BLE001
            _st_err("play post", ex)


manim.Scene.play = _st_play_w
_st_begin_inner = manim.Scene.begin_animations


def _st_begin_w(self):
    r = _st_begin_inner(self)
    try:  # subjects made inside begin(), which the entry probe cannot have compared
        seen = ST.get("entry_seen") or set()
        for a in self.animations or []:
            mob = getattr(a, "mobject", None)
            if isinstance(mob, manim.Mobject):
                ST["begin_new"] += sum(1 for x in mob.get_family() if x.updaters and id(x) not in seen)
    except Exception as ex:  # noqa: BLE001
        _st_err("begin", ex)
    return r


manim.Scene.begin_animations = _st_begin_w
_st_reset_inner = reset


def reset(name):  # noqa: F811
    _st_reset_inner(name)
    _st_reset()


_st_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    _st_emit_inner(err, cls)
    out.write(json.dumps({"t": "stale", "scene": S["name"], "error": err, "plays": ST["plays"], "probed": ST["probed"],
                          "n_rows": ST["n_rows"], "rows": ST["rows"], "begin_new": ST["begin_new"],
                          "errors": dict(ST["errors"])}, default=str) + "\n")
    out.flush()


_st_reset()
