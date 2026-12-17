# ---- M1 for V10 and V13 (C3, 2026-12-17): A's AD14 run, a SKETCH ahead of the final spec (V13's draft predicates;
# M1b r7's class gate and the shas still pending). Record-only facts, so A's updater-only refusals are decided offline
# from what CE actually did, not inferred: each play's leaves (class, timing, fade shift/scale/point target, the
# _MethodAnimation's methods, the animated handle's family), each updater's attachment window (add, remove, clear,
# suspend, resume, by frame and play), each updater step's writes by member and channel (translation, shape, fill,
# stroke, width, z) as frame runs, and each updater's reads of a played family's members, in play or between plays.
# Inserted after admit-census.py's own hooks (mkrider.py), reading its S (frame, play, inplay, ups, by_owner) and its
# per-updater reads_t. Every failure is counted in A5["errors"], never raised. Not yet run or dried.
A5 = {}
_A5_EXACT = {"FadeIn", "FadeOut", "_MethodAnimation", "Create", "Indicate", "Wait"}
_A5_CAP = 4000


def _a5_reset():
    A5.clear()
    A5.update(plays=[], events=[], runs={}, reads={}, reads_capped=0, errors=C.Counter(), alive=[], cur=None,
              phase="between plays", seq=0, last={}, watch={}, body=[])


def _a5_err(where, ex):
    A5["errors"][where + " " + type(ex).__name__] += 1


def _a5_vec(v):
    try:
        return [round(float(x), 6) for x in v]
    except Exception:  # noqa: BLE001
        return repr(v)[:80]


def _a5_leaves(a, out_, path, start=0.0, end=None):
    """Each leaf and group with its real interval in play time (seconds from the play's start): a group's members
    through anims_with_timings, scaled by run_time / max_end_time (CE's AnimationGroup), recursively."""
    if end is None:
        end = start + float(getattr(a, "run_time", 0) or 0)
    if isinstance(a, manim.AnimationGroup):
        out_.append({"group": type(a).__name__, "path": path, "lag_ratio": float(getattr(a, "lag_ratio", 0) or 0),
                     "run_time": float(getattr(a, "run_time", 0) or 0), "n": len(a.animations),
                     "start": start, "end": end, "rate": getattr(getattr(a, "rate_func", None), "__name__", None)})
        awt = getattr(a, "anims_with_timings", None)
        met = float(getattr(a, "max_end_time", 0) or 0)
        scale = (float(a.run_time) / met) if met > 0 else 1.0
        if awt is not None and len(awt):
            for i, row in enumerate(awt):
                _a5_leaves(row["anim"], out_, path + [i], start + float(row["start"]) * scale,
                           start + float(row["end"]) * scale)
        else:
            for i, x in enumerate(a.animations):
                _a5_leaves(x, out_, path + [i], start)
        return
    m = getattr(a, "mobject", None)
    leaf = {"class": type(a).__name__, "form": _a5_form(a), "path": path, "start": start, "end": end,
            "run_time": float(getattr(a, "run_time", 0) or 0),
            "rate": getattr(getattr(a, "rate_func", None), "__name__", None),
            "lag_ratio": float(getattr(a, "lag_ratio", 0) or 0), "remover": bool(getattr(a, "remover", False)),
            "introducer": bool(getattr(a, "introducer", False)), "reverse": getattr(a, "reverse", None)}
    if isinstance(m, manim.Mobject):
        fam = m.get_family()
        A5["alive"].extend(fam)
        A5["watch"].update((id(x), x) for x in fam)
        leaf.update(mob=id(m), mob_class=type(m).__name__, mob_manim=type(m).__module__.startswith("manim."),
                    fam=[id(x) for x in fam][:5000], n_fam=len(fam))
    leaf["class_manim"] = type(a).__module__.startswith("manim.")  # an author's subclass is not the exact class
    leaf["transform_family"] = isinstance(a, manim.Transform)
    if hasattr(a, "shift_vector"):
        leaf.update(shift=_a5_vec(a.shift_vector), scale=float(getattr(a, "scale_factor", 1)),
                    point_target=bool(getattr(a, "point_target", False)))
    if hasattr(a, "methods"):
        leaf["methods"] = [{"name": getattr(x.method, "__name__", repr(x.method)), "n_args": len(x.args),
                            "args_num": [_a5_vec(y) if isinstance(y, (np.ndarray, list, tuple)) else (float(y) if isinstance(y, (int, float, np.floating)) else None) for y in x.args],
                            "kwargs": sorted(x.kwargs), "args": repr(x.args)[:120], "kw": repr(x.kwargs)[:120]}
                           for x in a.methods]
    out_.append(leaf)


def _a5_form(a):
    for c in type(a).__mro__:
        if c.__module__.startswith("manim."):
            return c.__name__
    return type(a).__name__


# ---- plays: entry and end frames, the leaves as compiled (begin_animations)
_a5_play = manim.Scene.play


def _a5_mark():
    """Each watched object's state at a play's end (watched: a played family's members and every object an updater
    read)."""
    try:
        for i, x in A5["watch"].items():
            A5["last"][i] = _a5_state(x)
    except Exception as ex:  # noqa: BLE001
        _a5_err("mark", ex)


def _a5_body(rec):
    """Writes by the author's script between plays (the "body" category): a watched object whose state at this play's
    entry differs from the last play's end, by channel."""
    try:
        for i, x in A5["watch"].items():
            prev = A5["last"].get(i)
            if prev is None:
                continue
            now = _a5_state(x)
            chans = [ch for j, ch in enumerate(_A5_CH) if now[j] != prev[j]]
            if chans and len(A5["body"]) < _A5_CAP:
                A5["body"].append({"seq": _a5_seq(), "before_play": rec["play"], "frame": S["frame"], "obj": i,
                                   "channels": chans})
    except Exception as ex:  # noqa: BLE001
        _a5_err("body", ex)


def _a5_play_w(self, *a, **k):
    rec = {"play": S["play"], "f0": S["frame"], "f1": None, "leaves": None, "seq_entry": _a5_seq()}
    A5["cur"] = rec
    A5["phase"] = "entry"
    _a5_attach("play entry")
    _a5_body(rec)
    try:
        return _a5_play(self, *a, **k)
    finally:
        _a5_attach("play end")
        _a5_mark()
        rec["f1"] = S["frame"]
        try:
            if rec["leaves"] is not None:
                rec["exact_only"] = all(x.get("form") in _A5_EXACT for x in rec["leaves"] if "class" in x)
            if len(A5["plays"]) < _A5_CAP:
                A5["plays"].append(rec)
        except Exception as ex:  # noqa: BLE001
            _a5_err("play", ex)
        A5["cur"] = None
        A5["phase"] = "between plays"


manim.Scene.play = _a5_play_w
_a5_begin = manim.Scene.begin_animations


def _a5_begin_w(self):
    A5["phase"] = "begin"
    r = _a5_begin(self)
    _a5_attach("begin")
    try:
        cur = A5["cur"]
        if cur is not None:
            out_ = []
            for i, x in enumerate(self.animations or []):
                _a5_leaves(x, out_, [i])
            cur["leaves"] = out_
            cur["line"] = _st_site_a5()
    except Exception as ex:  # noqa: BLE001
        _a5_err("leaves", ex)
    return r


def _st_site_a5():
    f = sys._getframe(2)
    while f is not None:
        if _scene_code(f) and f.f_code.co_name not in ("play", "wait"):
            return f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


manim.Scene.begin_animations = _a5_begin_w
# the call phase of a write in a play: entry (compile, a Wait's update at dt 0), begin, interpolate (each frame's
# update_to_time), finish (the animations' finish and clean-up and the closing update)
_a5_utt, _a5_finish = manim.Scene.update_to_time, manim.Animation.finish


def _a5_utt_w(self, t):
    A5["phase"] = "interpolate"
    return _a5_utt(self, t)


def _a5_finish_w(self):
    """A call inside an animation's finish() (an updater resumed there, as a FadeOut's suspended subject) is
    "finish resume"; its clean-up is "cleanup"; after the last clean-up comes the play's closing scene update,
    "after loop"."""
    if S["inplay"]:
        A5["phase"] = "finish resume"
    try:
        return _a5_finish(self)
    finally:
        if S["inplay"]:
            A5["phase"] = "after loop"


_a5_cleanup = manim.Animation.clean_up_from_scene


def _a5_cleanup_w(self, scene):
    if S["inplay"]:
        A5["phase"] = "cleanup"
    try:
        return _a5_cleanup(self, scene)
    finally:
        if S["inplay"]:
            A5["phase"] = "after loop"


manim.Animation.clean_up_from_scene = _a5_cleanup_w


def _a5_seq():
    A5["seq"] += 1
    return A5["seq"]




manim.Scene.update_to_time, manim.Animation.finish = _a5_utt_w, _a5_finish_w


# ---- attachment windows, sampled (admit's own add/remove/suspend/resume hooks read their caller at a fixed frame
# depth, so they are not wrapped): each owner's attached updaters (by a scene-local index of the function object) and
# its suspension, at every frame and at each play's entry, begin and end; a change is an event.
def _a5_attach(tag):
    try:
        st, fidx = A5.setdefault("att", {}), A5.setdefault("fidx", {})
        for uid, u in S["ups"].items():
            o = u.get("owner_obj")
            if o is None:
                continue
            fs = tuple(fidx.setdefault(id(f), len(fidx)) for f in o.updaters)
            now = (fs, bool(o.updating_suspended))
            if st.get(id(o)) != now:
                st[id(o)] = now
                A5["alive"].extend((o, *o.updaters))
                if len(A5["events"]) < _A5_CAP:
                    A5["events"].append({"seq": _a5_seq(), "phase": A5["phase"] if S["inplay"] else "between plays",
                                         "frame": S["frame"], "play": S["play"], "inplay": S["inplay"], "at": tag,
                                         "obj": id(o), "cls": type(o).__name__, "uids": S["by_owner"].get(id(o), []),
                                         "attached": list(fs), "suspended": now[1]})
    except Exception as ex:  # noqa: BLE001
        _a5_err("attach " + tag, ex)


_a5_render, _a5_freeze = CairoRenderer.render, CairoRenderer.freeze_current_frame


def _a5_render_w(self, scene, time, moving_mobjects=None):
    r = _a5_render(self, scene, time, moving_mobjects)
    _a5_attach("frame")
    return r


def _a5_freeze_w(self, duration):
    r = _a5_freeze(self, duration)
    _a5_attach("frozen")
    return r


CairoRenderer.render, CairoRenderer.freeze_current_frame = _a5_render_w, _a5_freeze_w


# ---- step writes: each Mobject.update of an owner with updaters, its family diffed by channel; frame runs per
# (owner, member, channel), the owner's uids named at emit
def _a5_state(x):
    d = x.__dict__
    p = d.get("points")
    if isinstance(p, np.ndarray) and len(p):
        lo, hi = p.min(axis=0), p.max(axis=0)
        c = (lo + hi) / 2
        shape = (p - c).tobytes()
        c = c.tobytes()
    else:
        c = shape = b""
    f, s = d.get("fill_rgbas"), d.get("stroke_rgbas")
    return (c, shape, f.tobytes() if isinstance(f, np.ndarray) else None,
            s.tobytes() if isinstance(s, np.ndarray) else None, d.get("stroke_width"), d.get("z_index"))


_A5_CH = ("translation", "shape", "fill", "stroke", "width", "z")
_a5_update = manim.Mobject.update


def _a5_update_w(self, dt=0, recursive=True):
    if not self.updaters or self.updating_suspended:
        return _a5_update(self, dt, recursive)
    try:
        fam = self.get_family()
        before = [_a5_state(x) for x in fam]
    except Exception as ex:  # noqa: BLE001
        _a5_err("upd pre", ex)
        before = None
    r = _a5_update(self, dt, recursive)
    if before is not None:
        try:
            fr = S["frame"]
            for x, b in zip(fam, before):
                a_ = _a5_state(x)
                for i, ch in enumerate(_A5_CH):
                    if a_[i] != b[i]:
                        key = (id(self), id(x), ch, A5["phase"] if S["inplay"] else "between plays")
                        runs = A5["runs"].get(key)
                        if runs is None:
                            runs = A5["runs"][key] = []
                            A5["alive"].extend((self, x))
                        if runs and runs[-1][1] >= fr - 1:
                            runs[-1][1] = fr
                        elif len(runs) < 400:
                            runs.append([fr, fr, _a5_seq()])
        except Exception as ex:  # noqa: BLE001
            _a5_err("upd post", ex)
    return r


manim.Mobject.update = _a5_update_w
# ---- every read an updater step makes (admit's read hooks call the module's `_note` by name): per (updater, object
# read, getter, admit's play counter, in play, incidental, of the updater's own family) its count and first and last
# frame; `incidental` is admit's own classification (a library method on the carrier's own family), taken before admit
# drops the read, so reads admit does not keep are kept here too, flagged
_a5_note = _note


def _note(c, o, fam, f, name=None):  # noqa: F811
    try:
        rec = c.get("rec")
        inc = bool(_incidental(c, o, f))
        for x in (o.get_family() if fam else [o]):
            key = (rec["uid"] if rec is not None else None, id(x), name or "points", S["play"], bool(S["inplay"]),
                   A5["phase"] if S["inplay"] else "between plays",
                   inc, id(x) in c["fam"])
            v = A5["reads"].get(key)
            if v is None:
                if len(A5["reads"]) >= 20000:
                    A5["reads_capped"] += 1
                    continue
                v = A5["reads"][key] = [0, S["frame"], S["frame"], _a5_seq()]
                A5["alive"].append(x)
                A5["watch"][id(x)] = x
            v[0] += 1
            v[2] = S["frame"]
    except Exception as ex:  # noqa: BLE001
        _a5_err("note", ex)
    return _a5_note(c, o, fam, f, name)


_a5_reset_inner = reset


def reset(name):  # noqa: F811
    _a5_reset_inner(name)
    _a5_reset()


_a5_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    reads = []
    try:
        # admit's play counter steps at the end of a play's begin: a read in play k (A5's numbering) carries k + 1,
        # a read after play k and before the next carries k + 1 too, outside a play
        for (uid, oid, name, sp, inplay, cph, inc, own), (n, f0, f1, sq) in A5["reads"].items():
            reads.append({"uid": uid, "obj": oid, "getter": name, "phase": "in play" if inplay else "between plays",
                          "call_phase": cph,
                          "play": sp - 1, "incidental": inc, "own_family": own, "calls": n, "first_frame": f0,
                          "last_frame": f1, "seq": sq})
    except Exception as ex:  # noqa: BLE001
        _a5_err("reads", ex)
    _a5_emit_inner(err, cls)
    owners = {o: S["by_owner"].get(o, []) for o, _, _, _ in A5["runs"]}
    out.write(json.dumps({"t": "a5", "scene": S["name"], "error": err, "fps": float(manim.config.frame_rate),
                          "plays": A5["plays"], "events": A5["events"],
                          "writes": [{"owner": o, "uids": owners[o], "member": m, "channel": ch, "phase": ph, "runs": r}
                                     for (o, m, ch, ph), r in A5["runs"].items()],
                          "reads": reads, "reads_capped": A5["reads_capped"], "body_writes": A5["body"],
                          "errors": dict(A5["errors"])},
                         default=str) + "\n")
    out.flush()


_a5_reset()
