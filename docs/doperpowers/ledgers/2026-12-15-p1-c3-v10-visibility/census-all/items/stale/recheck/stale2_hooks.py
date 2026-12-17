# ---- M1 for V10 and V11 (C3, 2026-12-17): the stale re-check, inserted after stale_hooks.py (whose entry probe and
# rows are unchanged). V11's finding: Animation.begin suspends only self.mobject, while Animation.update_mobjects keeps
# updating the play's copies (starting_mobject, target_copy), which Mobject.copy gives the subject's updaters. An
# updater that writes its argument (`lambda m: m.move_to(...)`) refreshes each copy, so CE draws the subject fresh
# through the play; one that writes a captured object (always_redraw's `mob.become(func())`) leaves the copies stale.
# For each subject of each probed play (the entry probe's selection: every animation's mobject family member with an
# updater), in forked children as the entry probe (nothing they run reaches this process or admit's record):
#   writer kind, per updater: the updater is called on a deepcopy of the subject; "argument" where the copy's points or
#     paint change, "captured" where the subject itself or another object changes instead, "both", or "none";
#   drawn against fresh, after the play's first update_to_time, at its last frame (before the first finish) and at the
#     frame after (Scene.play returned): the family as CE holds it then (what it renders), against the same family
#     after `x.resume_updating(recursive=False)` runs its own updaters at dt 0 on x itself (always_redraw's updater writes
#     the object it closes over, so a deepcopy would not show it). Points NaN-equal (max over corresponding points, or
#     the symmetric nearest-point distance when counts differ), in units and px at 1080p; paint alpha-first, NaN-equal.
# Corrected predicate: OFF-LIST-STALE only where an off-list subject's drawn state differs from fresh by more than 1 px
# at the last in-play frame (the first is reported). Record-only; failures counted in S2["errors"].
import copy as _s2_copy  # noqa: E402
import inspect as _s2_inspect  # noqa: E402

S2 = {}


def _s2_reset():
    S2.clear()
    S2.update(rows=[], cur=None, errors=C.Counter())


def _s2_absmax(u, v):
    u, v = np.asarray(u, float), np.asarray(v, float)
    with np.errstate(invalid="ignore"):
        d = np.abs(u - v)
    d[(u == v) | (np.isnan(u) & np.isnan(v))] = 0.0
    d[np.isnan(d)] = np.inf
    return float(d.max()) if d.size else 0.0


def _s2_dist(p, q):
    if len(p) == len(q):
        if not len(p):
            return 0.0
        with np.errstate(invalid="ignore"):
            n = np.linalg.norm(p - q, axis=1)
        same = np.all((p == q) | (np.isnan(p) & np.isnan(q)), axis=1)
        return float(np.where(same, 0.0, np.where(np.isnan(n), np.inf, n)).max())
    if not len(p) or not len(q):
        return float("inf")
    a, b = p[:: max(1, len(p) // 2000)], q[:: max(1, len(q) // 2000)]
    with np.errstate(invalid="ignore"):
        n = np.linalg.norm(a[:, None, :] - b[None, :, :], axis=2)
    same = np.all((a[:, None] == b[None]) | (np.isnan(a[:, None]) & np.isnan(b[None])), axis=2)
    n = np.where(same, 0.0, np.where(np.isnan(n), np.inf, n))
    return float(max(n.min(1).max(), n.min(0).max()))


def _s2_paint_differs(a, b):
    """stale_hooks' alpha-first comparator, NaN-equal."""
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
                        if _s2_absmax(ua[:, 3], va[:, 3]) > 1 / 255:
                            return True
                        shown = np.fmax(ua[:, 3], va[:, 3]) > 0
                        if shown.any() and _s2_absmax(ua[shown, :3], va[shown, :3]) > 1 / 255:
                            return True
                    elif _s2_absmax(ua, va) > (1 / 255 if "rgba" in k else 1e-3):
                        return True
                except Exception:  # noqa: BLE001
                    return True
            elif u != v and not (isinstance(u, float) and isinstance(v, float) and abs(u - v) <= 1e-3):
                return True
    return False


def _s2_state(m):
    return _st_pts(m), _st_paint(m)


def _s2_changed(s0, s1):
    return _s2_dist(s0[0], s1[0]) > 1e-9 or _s2_paint_differs(s0[1], s1[1])


def _s2_fork(fn):
    """fn() in a forked child, its JSON result through a pipe (stale_hooks' pattern; the child's own pid killed on a
    timeout)."""
    rfd, wfd = _st_os.pipe()
    pid = _st_os.fork()
    if pid == 0:
        _st_os.close(rfd)
        try:
            data = json.dumps(fn(), default=str).encode()
        except BaseException as ex:  # noqa: BLE001
            data = json.dumps({"error": type(ex).__name__}).encode()
        try:
            while data:
                data = data[_st_os.write(wfd, data):]
        finally:
            _st_posix._exit(0)
    _st_os.close(wfd)
    buf, deadline = b"", time.monotonic() + _ST_TIMEOUT
    try:
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                _st_os.kill(pid, _st_signal.SIGKILL)  # this probe's own child, by its pid
                S2["errors"]["probe timeout"] += 1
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
    except Exception:  # noqa: BLE001
        S2["errors"]["probe json"] += 1
        return None


def _s2_writer_kinds(scene, subjects):
    def run():
        out_ = []
        for x in subjects:
            kinds = []
            for f in list(x.updaters):
                try:
                    xc = _s2_copy.deepcopy(x)
                    others = [y for y in scene.get_mobject_family_members() if id(y) not in {id(z) for z in x.get_family()}]
                    s_x, s_c = _s2_state(x), _s2_state(xc)
                    s_o = [_s2_state(y) for y in others]
                    try:
                        dt = "dt" in _s2_inspect.signature(f).parameters
                    except (TypeError, ValueError):
                        dt = False
                    f(xc, 0) if dt else f(xc)
                    arg = _s2_changed(s_c, _s2_state(xc))
                    cap = _s2_changed(s_x, _s2_state(x)) or any(_s2_changed(s, _s2_state(y)) for s, y in zip(s_o, others))
                    code = getattr(getattr(f, "__wrapped__", f), "__code__", None)
                    kinds.append({"kind": "both" if arg and cap else "argument" if arg else "captured" if cap else "none",
                                  "first_param": code.co_varnames[0] if code and code.co_argcount else None,
                                  "free": list(code.co_freevars) if code else None})
                except Exception as ex:  # noqa: BLE001
                    kinds.append({"kind": "unmeasured: " + type(ex).__name__})
            out_.append(kinds)
        return out_
    return _s2_fork(run)


def _s2_drawn(subjects):
    unit = float(manim.config.frame_height) / 1080

    def run():
        out_ = []
        for x in subjects:
            try:
                d0 = _s2_state(x)
                x.resume_updating(recursive=False)
                d1 = _s2_state(x)
                d = _s2_dist(d0[0], d1[0])
                out_.append({"dist": d, "px": d / unit if d != float("inf") else None,
                             "paint_differs": _s2_paint_differs(d0[1], d1[1])})
            except Exception as ex:  # noqa: BLE001
                out_.append({"error": type(ex).__name__})
        return out_
    return _s2_fork(run)


_s2_play_inner = manim.Scene.play


def _s2_play_w(self, *args, **kwargs):
    cur = None
    try:
        on = {id(x) for x in self.get_mobject_family_members()}
        ever = set(ST["ever"]) | on
        anims, seen, subjects, meta = [], set(), [], []
        _st_anims(list(args), anims)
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
                             "on_list": "on" if id(x) in on else "removed" if id(x) in ever else "never added"})
        if subjects:
            cur = {"play": S["play"], "frame": S["frame"], "line": _st_site(), "subjects": subjects, "meta": meta,
                   "kinds": _s2_writer_kinds(self, subjects), "first": None, "last": None}
            ST["alive"].extend(subjects)
    except Exception as ex:  # noqa: BLE001
        S2["errors"]["play " + type(ex).__name__] += 1
    S2["cur"] = cur
    try:
        return _s2_play_inner(self, *args, **kwargs)
    finally:
        try:
            if cur is not None:
                after = _s2_drawn(cur["subjects"])
                for i, md in enumerate(cur["meta"]):
                    pick = (lambda r: r[i] if r is not None and i < len(r) else None)
                    first, last, aft = pick(cur["first"]), pick(cur["last"]), pick(after)
                    # the verdict reads the last in-play frame, where the play's own transform is complete (alpha 1);
                    # the first frame also carries the animation's own in-flight change (a FadeIn's scale), which a
                    # fresh state built by become() does not, so it is reported, not judged; without a last frame
                    # (a finish CE's class overrides) the first stands in, marked
                    judge = last if last and last.get("dist") is not None else first
                    off = md["on_list"] != "on"
                    over = bool(judge and judge.get("dist") is not None and (
                        judge["dist"] == float("inf") or (judge.get("px") or 0) > 1.0))
                    S2["rows"].append({"play": cur["play"], "frame": cur["frame"], "line": cur["line"], **md,
                                       "writers": cur["kinds"][i] if cur["kinds"] and i < len(cur["kinds"]) else None,
                                       "drawn_first": first, "drawn_last": last, "drawn_after": aft,
                                       "judged_at": "last" if judge is last else "first",
                                       "stale_corrected": bool(off and over)})
        except Exception as ex:  # noqa: BLE001
            S2["errors"]["play post " + type(ex).__name__] += 1
        S2["cur"] = None


manim.Scene.play = _s2_play_w
_s2_utt = manim.Scene.update_to_time


def _s2_utt_w(self, t):
    r = _s2_utt(self, t)
    cur = S2.get("cur")
    if cur is not None and cur["first"] is None:
        try:
            cur["first"] = _s2_drawn(cur["subjects"])
        except Exception as ex:  # noqa: BLE001
            S2["errors"]["first " + type(ex).__name__] += 1
    return r


manim.Scene.update_to_time = _s2_utt_w
_s2_finish = manim.Animation.finish


def _s2_finish_w(self):
    cur = S2.get("cur")
    if cur is not None and cur["last"] is None and cur["first"] is not None:
        try:
            cur["last"] = _s2_drawn(cur["subjects"])
        except Exception as ex:  # noqa: BLE001
            S2["errors"]["last " + type(ex).__name__] += 1
    return _s2_finish(self)


manim.Animation.finish = _s2_finish_w
_s2_reset_inner = reset


def reset(name):  # noqa: F811
    _s2_reset_inner(name)
    _s2_reset()


_s2_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    _s2_emit_inner(err, cls)
    out.write(json.dumps({"t": "stale2", "scene": S["name"], "error": err, "rows": S2["rows"],
                          "errors": dict(S2["errors"])}, default=str) + "\n")
    out.flush()


_s2_reset()
