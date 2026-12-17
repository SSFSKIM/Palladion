# ---- M1 for V10 (C3, 2026-12-17): the redraw fingerprint run. Record-only, every failure counted in F["errors"].
# At every become() made inside an updater step, at an always_redraw site (Manim's own updater, keyed by the author's
# function) or at an author's become-in-updater site (keyed by the become call's line), the redrawn object as CE then
# holds it (its family after become, which is what the floor would bake) is fingerprinted per member: verbs (cubic
# runs and subpath breaks derived from CE's points), points (anchors and handles as CE holds them) and seven style
# attributes. Four keys per member: raw (float64), float32, a translation frame (the member's bounding-box centre
# subtracted, then float32) and a similarity frame (centred, turned to its principal axis, scaled to unit RMS radius,
# rounded to 1e-5, float32). The whole family's key is the tuple of its members' keys plus its structure.
# Structure: the family's tree in DFS order, each node's class, child count and curve count.
# Also: reads of a tracker as a number made inside always_redraw's own first func() call (its creation), so the
# redraw floor's mirror can treat that creation as an ordered call.
import time  # noqa: E402
F = {}
_FP_STYLE = ("fill_rgbas", "stroke_rgbas", "stroke_width", "background_stroke_rgbas", "background_stroke_width",
             "sheen_factor", "sheen_direction")
_FP_MUU = os.path.abspath(MUU.__file__)


def _fp_reset():
    F.clear()
    F.update(sites={}, frames=C.Counter(), errors=C.Counter(), creating=[], creads=[], n_creads=0, other_become=0,
             t_hash=0.0, n_hash=0, t_sim=0.0, t_check=0.0)


def _fp_h(*parts):
    h = hashlib.blake2b(digest_size=8)
    for p in parts:
        h.update(p)
    return int.from_bytes(h.digest(), "little")


def _fp_style(d):
    out_ = []
    for a in _FP_STYLE:
        v = d.get(a)
        out_.append(np.ascontiguousarray(v).tobytes() if isinstance(v, np.ndarray) else repr(v).encode())
    return b"|".join(out_)


def _fp_member(x, sim):
    """(raw, f32, translation, similarity or None, points, verbs) of one member."""
    d = x.__dict__
    p = d.get("points")
    if not isinstance(p, np.ndarray):
        p = np.zeros((0, 3))
    n = len(p) // 4
    if n:
        a, e = p[0:n * 4:4], p[3:n * 4:4]
        brk = np.nonzero(np.any(np.abs(e[:-1] - a[1:]) > 1e-6, axis=1))[0] + 1
        starts = np.concatenate(([0], brk))
        ends = np.concatenate((brk, [n])) - 1
        closed = np.all(np.abs(a[starts] - e[ends]) <= 1e-6, axis=1)
        verbs = np.concatenate((brk, closed)).astype(np.int32).tobytes() + n.to_bytes(4, "little")
        nverbs = n + len(starts) + int(closed.sum())
    else:
        verbs, nverbs = b"", 0
    st = _fp_style(d)
    raw = _fp_h(np.ascontiguousarray(p).tobytes(), verbs, st)
    f32 = _fp_h(p.astype(np.float32).tobytes(), verbs, st)
    q = p - (p.min(0) + p.max(0)) / 2 if len(p) else p
    tr = _fp_h(q.astype(np.float32).tobytes(), verbs, st)
    sm = None
    if sim:
        t0 = time.perf_counter()
        if len(q):
            xy = q[:, :2]
            cv = xy.T @ xy
            th = 0.5 * np.arctan2(2 * cv[0, 1], cv[0, 0] - cv[1, 1])
            cs, sn = np.cos(-th), np.sin(-th)
            r = xy @ np.array([[cs, sn], [-sn, cs]])
            s = float(np.sqrt(np.mean(np.sum(r * r, axis=1)))) or 1.0
            r = r / s
            for k in (0, 1):  # the principal axis's sign: the third moment non-negative
                if np.sum(r[:, k] ** 3) < 0:
                    r[:, k] = -r[:, k]
            sm = _fp_h(np.round(np.hstack((r, q[:, 2:] / s)), 5).astype(np.float32).tobytes(), verbs, st)
        else:
            sm = tr
        F["t_sim"] += time.perf_counter() - t0
    return raw, f32, tr, sm, len(p), nverbs


def _fp_struct(m):
    return _fp_h(repr([(type(x).__name__, len(x.submobjects), len(x.__dict__.get("points", ())) // 4)
                       for x in m.get_family()]).encode())


def _fp_site():
    """The site of the become being made: 'ar FILE:LINE' (the author's function) when Manim's always_redraw updater
    makes it, 'become FILE:LINE' (the call) when the author's code does, else None."""
    f = sys._getframe(2)
    while f is not None and os.path.abspath(f.f_code.co_filename) == _SELF_FILE:
        f = f.f_back
    if f is None:
        return None
    if os.path.abspath(f.f_code.co_filename) == _FP_MUU:
        code = getattr(f.f_locals.get("func"), "__code__", None)
        if code is not None and code.co_filename.startswith(WORK_DIRS):
            return f"ar {os.path.relpath(code.co_filename, WORK)}:{code.co_firstlineno}"
        return None
    if _scene_code(f):
        return f"become {os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
    return None


def _fp_record(m, site):
    t0 = time.perf_counter()
    s = F["sites"].get(site)
    if s is None:
        s = F["sites"][site] = {"calls": 0, "frames": set(), "members": [], "keys": [set(), set(), set(), set()],
                                "fam": [set(), set(), set(), set()], "pts": [0, 0, 0, 0], "verbs": [0, 0, 0, 0],
                                "wire": [0, 0, 0, 0], "new_raw_at": [], "new_tr_at": [], "struct": None,
                                "struct_changes": 0, "struct_first_change": None, "size": None, "grow": False,
                                "shrink": False, "upd_member_calls": 0, "first_frame": S["frame"],
                                "kinds": C.Counter(), "first_div": None, "samples": [], "unchecked": 0,
                                "b_fails": C.Counter(),
                                "checked": C.Counter(), "failed": C.Counter(), "diff_attrs": C.Counter(),
                                "fail_samples": []}
    fr = S["frame"]
    s["calls"] += 1
    s["frames"].add(fr)
    mem = m.family_members_with_points()
    s["members"].append(len(mem))
    F["frames"][fr] += len(mem)
    fam_keys = [[], [], [], []]
    for x in mem:
        k = _fp_member(x, True)
        F["n_hash"] += 1
        for v in range(4):
            key = k[v]
            fam_keys[v].append(key)
            if key not in s["keys"][v]:
                s["keys"][v].add(key)
                s["pts"][v] += k[4]
                s["verbs"][v] += k[5]
                s["wire"][v] += 228 + 16 * max(0, k[4] - 4) + max(0, k[5] - 2)
    st = _fp_struct(m)
    for v in range(4):
        fk = _fp_h(repr(fam_keys[v]).encode(), st.to_bytes(8, "little"))
        if fk not in s["fam"][v]:
            s["fam"][v].add(fk)
            if v == 0:
                s["new_raw_at"].append(fr)
            elif v == 2:
                s["new_tr_at"].append(fr)
    size = (len(m.get_family()), sum(len(x.__dict__.get("points", ())) // 4 for x in mem))
    if s["struct"] is None:
        s["struct"], s["size"] = st, size
    elif st != s["struct"]:
        s["struct_changes"] += 1
        if s["struct_first_change"] is None:
            s["struct_first_change"] = fr
        if size > s["size"]:
            s["grow"] = True
        elif size < s["size"]:
            s["shrink"] = True
        s["struct"], s["size"] = st, size
    if any(x.updaters for x in m.get_family()[1:]):
        s["upd_member_calls"] += 1
    F["t_hash"] += time.perf_counter() - t0


_fp_become = manim.Mobject.become


_FP_MATCH = ("match_height", "match_width", "match_depth", "match_center", "stretch")
_fp_spec = importlib.util.spec_from_file_location("become_diff", os.path.join(os.path.dirname(_SELF_FILE),
                                                                               "become_diff.py"))
BD = importlib.util.module_from_spec(_fp_spec)
_fp_spec.loader.exec_module(BD)


def _fp_become_w(self, *a, **k):
    """CE's own become runs exactly as the scene runs it. Around it: the site, the receiver's and the output's
    families snapshotted just before (arrays copied, `__dict__` read, no Mobject touched); then the call classed:
    (a) a childless pointed vector root on both sides, alias (an output member is a receiver member the loop writes
    before reading it), (b) the page's revised (b) (become_diff.revised_b), else divergent; every (a), alias and (b)
    call checked against become_diff's model (written members from the output's current values, everything else the
    receiver's own); per site the revised (b)'s failing conditions counted; up to 3 samples kept per site of
    divergent calls (float64, the growth lift's corpus) and of failing checks (float32)."""
    if S.get("call") is None:
        return _fp_become(self, *a, **k)
    site = rcv = arg = None
    plain = False
    # P1's rider records nothing the fingerprint does: no current call while it runs (its reads, its clock reads)
    call, S["call"] = S["call"], None
    try:
        site = _fp_site()
        if site is not None:
            t0 = time.perf_counter()
            other = a[0] if a else k.get("mobject")
            plain = len(a) <= 1 and not any(k.get(x) for x in _FP_MATCH) and isinstance(other, manim.Mobject)
            if plain:
                rcv = BD.snapshot(self.get_family(), manim.VMobject)
                arg = BD.snapshot(other.get_family(), manim.VMobject)
            F["t_check"] += time.perf_counter() - t0
    except Exception as ex:  # noqa: BLE001
        F["errors"]["fp pre " + type(ex).__name__] += 1
    finally:
        S["call"] = call
    r = _fp_become(self, *a, **k)
    S["call"] = None
    try:
        if site is None:
            F["other_become"] += 1
        else:
            _fp_record(self, site)
            t0 = time.perf_counter()
            s = F["sites"][site]
            if rcv is None:
                s["unchecked"] += 1  # match_*/stretch: refused by the floor's first cut
            else:
                inp = BD.inputs(rcv, arg)
                ok_b, why = BD.revised_b(inp)
                for w in why:
                    s["b_fails"][w] += 1
                if (len(rcv) == 1 and len(arg) == 1 and rcv[0]["vm"] and arg[0]["vm"] and not rcv[0]["kids"]
                        and not arg[0]["kids"] and inp["root_pointed"] == [True, True]):
                    kind = "a"
                elif ok_b and BD.aliased(rcv, arg):
                    kind = "alias"
                elif ok_b:
                    kind = "b"
                else:
                    kind = "div"
                s["kinds"][kind] += 1
                after = BD.view(self.get_family(), manim.VMobject)
                if kind == "div":
                    if s["first_div"] is None:
                        s["first_div"] = S["frame"]
                    if len(s["samples"]) < 3:
                        tags = {}
                        s["samples"].append({"frame": S["frame"], "call": s["calls"], "inputs": inp, "why": why,
                                             "pre": BD.to_dump(rcv, tags, np.float64),
                                             "arg": BD.to_dump(arg, tags, np.float64),
                                             "out": BD.to_dump(after, tags, np.float64)})
                else:
                    diffs = BD.compare(after, BD.expected(rcv, arg))
                    s["checked"][kind] += 1
                    if diffs:
                        s["failed"][kind] += 1
                        for _, attr, _ in diffs:
                            s["diff_attrs"][attr] += 1
                        if len(s["fail_samples"]) < 3:
                            tags = {}
                            s["fail_samples"].append({"frame": S["frame"], "call": s["calls"], "kind": kind,
                                                      "inputs": inp, "diffs": [list(d_) for d_ in diffs[:20]],
                                                      "n_diffs": len(diffs), "pre": BD.to_dump(rcv, tags),
                                                      "arg": BD.to_dump(arg, tags), "out": BD.to_dump(after, tags)})
            F["t_check"] += time.perf_counter() - t0
    except Exception as ex:  # noqa: BLE001
        F["errors"]["fp " + type(ex).__name__] += 1
    finally:
        S["call"] = call
    return r


manim.Mobject.become = _fp_become_w

# always_redraw's creation: its first func() call, made inside always_redraw itself. P1's idiom wrapper
# (`_function_idiom`) holds the release's function as `orig`; this wrapper does what P1's does, then marks the call.
_fp_ar_w = manim.always_redraw
_fp_cells = dict(zip(_fp_ar_w.__code__.co_freevars, (c.cell_contents for c in (_fp_ar_w.__closure__ or ()))))
_fp_ar_orig, _fp_ar_label = _fp_cells.get("orig"), _fp_cells.get("label")
assert _fp_ar_orig is not None and _fp_ar_label is not None, "always_redraw: P1's idiom wrapper not found"


def _fp_always_redraw(*a, **k):
    f = sys._getframe(1)
    site = None
    if _scene_code(f):
        _idiom(_fp_ar_label)
        site = f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
    F["creating"].append(site)
    try:
        return _fp_ar_orig(*a, **k)
    finally:
        F["creating"].pop()


_fp_always_redraw.__name__ = "always_redraw"
manim.always_redraw = _fp_always_redraw


def _fp_use(self, what):  # P1's _Watched._use, unchanged in what it records, plus the creation tag
    f = sys._getframe(2)
    if _scene_code(f):
        rec = _in_step()
        site = (os.path.relpath(f.f_code.co_filename, WORK), f.f_lineno)
        if rec is not None:
            if rec["tvr"] is None:
                rec["tvr"] = (S["frame"], what, self.tid, site)
        else:
            if len(S["tvr_construct"]) < 20:
                S["tvr_construct"].append((S["frame"], what, self.tid, site))
            F["n_creads"] += 1
            if len(F["creads"]) < 2000:
                cr = next((c for c in reversed(F["creating"]) if c), None)
                F["creads"].append((S["frame"], what, self.tid, site, cr))


_Watched._use = _fp_use
_fp_reset_inner = reset


def reset(name):  # noqa: F811
    _fp_reset_inner(name)
    _fp_reset()


_fp_emit_inner = emit_scene


def _fp_q(v):
    v = sorted(v)
    return [v[len(v) // 2], v[int(0.9 * (len(v) - 1))], v[-1]] if v else None


def emit_scene(err, cls=None):  # noqa: F811
    _fp_emit_inner(err, cls)
    anim_all = set().union(*S["animated"].values()) if S["animated"] else set()
    sites = {}
    for k, s in F["sites"].items():
        sites[k] = {"calls": s["calls"], "frames": len(s["frames"]), "first_frame": s["first_frame"],
                    "members": _fp_q(s["members"]), "member_entries": [len(x) for x in s["keys"]],
                    "family_entries": [len(x) for x in s["fam"]], "points": s["pts"], "verbs": s["verbs"],
                    "wire": s["wire"], "new_raw_at": s["new_raw_at"][:5000], "new_tr_at": s["new_tr_at"][:5000],
                    "struct_stable": s["struct_changes"] == 0, "struct_changes": s["struct_changes"],
                    "struct_first_change": s["struct_first_change"],
                    "struct_dir": ("grows" if s["grow"] and not s["shrink"] else "shrinks" if s["shrink"]
                                   and not s["grow"] else "both" if s["grow"] else None),
                    "upd_member_calls": s["upd_member_calls"], "kinds": dict(s["kinds"]),
                    "first_div": s["first_div"], "samples": s["samples"], "unchecked_refused": s["unchecked"],
                    "b_fails": dict(s["b_fails"]),
                    "checked": dict(s["checked"]), "failed": dict(s["failed"]), "diff_attrs": dict(s["diff_attrs"]),
                    "fail_samples": s["fail_samples"]}
    ar = [v for k, v in sites.items() if k.startswith("ar ")]
    out.write(json.dumps({"t": "fp", "scene": S["name"], "error": err, "fps": config.frame_rate, "sites": sites,
                          "frames_with_redraw": len(F["frames"]),
                          "members_per_frame": _fp_q(list(F["frames"].values())),
                          "ar_struct_stable": all(v["struct_stable"] for v in ar) if ar else None,
                          "any_upd_member": any(v["upd_member_calls"] for v in sites.values()),
                          "creation_reads": [list(x) + [x[2] in anim_all] for x in F["creads"]],
                          "n_creation_reads": F["n_creads"], "other_become": F["other_become"],
                          "hash_s": round(F["t_hash"], 3), "sim_s": round(F["t_sim"], 3),
                          "check_s": round(F["t_check"], 3),
                          "members_hashed": F["n_hash"], "errors": dict(F["errors"])}, default=str) + "\n")
    out.flush()


_fp_reset()
