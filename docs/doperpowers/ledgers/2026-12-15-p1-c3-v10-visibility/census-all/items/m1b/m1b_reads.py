# ---- M1 for V10 and V5 (C3, 2026-12-17): the reads behind M1b's §4 CE-term split, inserted after a5_hooks.py and
# m1b_hooks.py (mkrider.py). CE facts only. Each updater read (admit's getters and `.points`, plus the structure reads
# admit does not hook: len(), iteration, indexing, get_family() and `.submobjects`) of a member of a subject that
# m1b_hooks registered at a morph's or an unlisted remover's begin, from that begin on: per (updater, member, getter,
# the hit play, the play counter, in play or not, a5's call phase, admit's incidental class, of the updater's own
# family) its calls, the calls where what it read differs from the member as authored (before the hit's begin:
# submobject count and family size for a structure read, points beyond 1e-6 NaN-equal for a points read; paint and a tracker's
# value are not compared, and a member the begin added has no authored state, so differs), and its first and last
# frame. Presence (scene membership) reads are not hooked.
_M1B_PAINT = frozenset({"get_fill_opacity", "get_stroke_opacity", "get_fill_color", "get_stroke_color",
                        "get_fill_rgbas", "get_stroke_rgbas", "get_color", "get_stroke_width"})
_M1B_STRUCT = frozenset({"__len__", "__iter__", "__getitem__", "get_family", "submobjects"})
M1B_R = {"reads": {}, "in": False, "capped": 0}


def _m1b_rnote(c, o, fam, f, name):
    if M1B_R["in"] or not M1B.get("subj"):
        return
    M1B_R["in"] = True
    try:
        rec = c.get("rec")
        inc = bool(_incidental(c, o, f))
        name = name or "points"
        for x in (o.get_family() if fam else [o]):
            s = M1B["subj"].get(id(x))
            if s is None:
                continue
            hp, hpath, kind, auth = s
            if name in _M1B_PAINT or name == "get_value":
                differs = None
            elif name in _M1B_STRUCT:
                differs = auth is None or len(x.submobjects) != auth[1] or len(x.get_family()) != auth[3]
            else:
                differs = auth is None or _m1b_pts_differ(x.__dict__.get("points"), auth[2])
            a5 = globals().get("A5") or {}
            key = (rec["uid"] if rec is not None else None, id(x), type(x).__name__, name, hp, tuple(hpath), kind,
                   M1B["play"], bool(S.get("inplay")), a5.get("phase") if S.get("inplay") else "between plays", inc,
                   id(x) in c["fam"])
            v = M1B_R["reads"].get(key)
            if v is None:
                if len(M1B_R["reads"]) >= 20000:
                    M1B_R["capped"] += 1
                    continue
                v = M1B_R["reads"][key] = [0, 0, S.get("frame"), S.get("frame")]
            v[0] += 1
            v[1] += bool(differs)
            v[3] = S.get("frame")
    except Exception as ex:  # noqa: BLE001
        _m1b_err("rnote", ex)
    finally:
        M1B_R["in"] = False


_m1b_note_inner = _note


def _note(c, o, fam, f, name=None):  # noqa: F811
    _m1b_rnote(c, o, fam, f, name)
    return _m1b_note_inner(c, o, fam, f, name)


def _m1b_shook(orig, name):
    def w(self, *a, **k):
        c = S.get("call")
        if c is not None and not S.get("depth") and not M1B_R["in"]:
            _m1b_rnote(c, self, False, sys._getframe(1), name)
        return orig(self, *a, **k)
    w.__name__ = getattr(orig, "__name__", name)
    return w


for _n in ("__len__", "__iter__", "__getitem__", "get_family"):
    setattr(manim.Mobject, _n, _m1b_shook(getattr(manim.Mobject, _n), _n))


def _m1b_sub_get(self):
    v = self.__dict__["submobjects"]
    c = S.get("call")
    if c is not None and not S.get("depth") and not M1B_R["in"]:
        _m1b_rnote(c, self, False, sys._getframe(1), "submobjects")
    return v


def _m1b_sub_set(self, v):
    self.__dict__["submobjects"] = v


manim.Mobject.submobjects = property(_m1b_sub_get, _m1b_sub_set)
_m1b_r_reset_inner = reset


def reset(name):  # noqa: F811
    _m1b_r_reset_inner(name)
    M1B_R["reads"].clear()
    M1B_R["capped"] = 0


_m1b_r_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    try:
        M1B["sreads_out"] = [
            {"uid": k[0], "obj": k[1], "obj_cls": k[2], "getter": k[3], "hit_play": k[4], "hit_path": list(k[5]),
             "kind": k[6], "play": k[7], "inplay": k[8], "phase": k[9], "incidental": k[10], "own_family": k[11],
             "calls": v[0], "differs": v[1], "first_frame": v[2], "last_frame": v[3]}
            for k, v in M1B_R["reads"].items()] + ([{"capped": M1B_R["capped"]}] if M1B_R["capped"] else [])
    except Exception as ex:  # noqa: BLE001
        _m1b_err("sreads", ex)
    _m1b_r_emit_inner(err, cls)
