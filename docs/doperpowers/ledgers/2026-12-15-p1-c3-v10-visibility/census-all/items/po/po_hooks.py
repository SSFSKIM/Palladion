# ---- M1 for V10 and V3 (C3, 2026-12-17): PLAY_PAINT_ORDER's reach, CE side only and head-independent; measured
# (census mirror), each scene at its own fps. CE facts only: nothing here admits, refuses or warns.
# Drawing order is CE's own: the camera's get_mobjects_to_display (families flattened, those with points, the last
# occurrence kept, z_index as the camera uses it) over scene.mobjects and the foreground; during a play, the static
# mobjects (drawn first, as the static image) and then the moving ones, as CairoRenderer draws them. It is taken at
# each play's entry (before compile_animation_data), right after begin_animations, and at the play's end.
# CE's moves: between two snapshots, CE only appends (Scene.add removes and re-appends), so a snapshot is the kept
# elements in their old order followed by the appended ones; an appended element that was drawn before and now sits
# above one it sat below is one CE moved to the top. A re-added element: drawn now, not in the last snapshot, on the
# scene at some earlier snapshot.
# The trigger (C3's structural ruling, in CE terms from V3): a play fires when, at any depth of its composition, a
# subject has submobjects at begin (members) or an animation adds or introduces a subject (adds: an introducer, or a
# subject absent at entry), unless C3's trim exempts it (exactly one subject in the whole composition, with no
# submobjects, held by nothing on the scene at begin). The stopped model has no CE-side condition: every scene counts.
# The first three cases (group, beside, fresh) are kept as sub-splits.
# The tree order the build keeps, two models (provisional until V3's head is read). Both follow CE's moves and re-adds
# made between plays (author adds) and at plays that do not fire, and neither follows them at a play that fires; a
# new element goes in after the element CE draws just below it. They differ in a re-add: "at old slot" (primary;
# V3's build) keeps a removed element's slot and puts it back there at a play that fires, and keeps an owned re-add
# (a subject whose last owner in the scene's tree still has another part on the scene) at its owner's slot at any
# play; "on top" (secondary) drops a removed element and puts it back where CE draws it.
# Per play: each top-level animation's subject (class, members, family size), introducer and remover flags, whether
# the subject was on the scene at entry (top level, in a family), on the scene before and removed, or never added; the
# leaf subjects of a group; the number of subjects; CE's moves and re-adds at begin and end, by subject; and, against
# each model, the elements CE draws above one the model keeps above them ("order differs"). Picture, per model: at
# every rendered frame from that play on (and at each later play's begin and end, for frozen waits) while such a pair
# stays inverted, whether the two overlap (bounding boxes of their own points, padded by half the stroke width) with
# both visible; an upper bound on a changed picture. Budgeted per scene; past the budget it is left unmeasured.
# Failures are counted in PO["errors"].
from manim.utils.iterables import list_update as _po_list_update  # noqa: E402

PO = {}
_PO_CAP_SUBJ = 40
_PO_CAP_X = 400
_PO_CAP_Y = 4000
_PO_BUDGET = 120.0  # processor seconds per scene for the overlap checks
_PO_MODELS = ("at old slot", "on top")


def _po_cpu():
    t = os.times()
    return t.user + t.system


def _po_reset():
    PO.clear()
    PO.update(plays=[], n_plays=0, ever=set(), hold={}, parent={}, P=None, spent=0.0, over=None, cur=None, by_play={},
              errors=C.Counter(), checks=0,
              mods={k: {"B": [], "M": {}, "inv": {}, "done": set(), "slot": k == "at old slot"} for k in _PO_MODELS})


def _po_keep(m):
    PO["hold"][id(m)] = m


def _po_draw(scene, during=False):
    cam = scene.renderer.camera
    every = _po_list_update(scene.mobjects, scene.foreground_mobjects)
    if during:
        mv, st = getattr(scene, "moving_mobjects", None) or [], getattr(scene, "static_mobjects", None) or []
        if mv:
            d = (cam.get_mobjects_to_display(st) if st else []) + cam.get_mobjects_to_display(mv)
        else:
            d = cam.get_mobjects_to_display(every)
    else:
        d = cam.get_mobjects_to_display(every)
    seen, out_ = set(), []
    for m in reversed(d):  # a static element also among the moving ones draws in its last place
        if id(m) not in seen:
            seen.add(id(m))
            out_.append(m)
    out_.reverse()
    for m in out_:
        _po_keep(m)
    return [id(m) for m in out_]


def _po_ce_moves(P, D):
    """CE's moves from snapshot P to D: the appended elements of D that were drawn in P and now sit above an element
    they sat below. D is split as the longest prefix in P's order (all drawn in P), then the appended rest."""
    if P is None:
        return []
    pp = {x: i for i, x in enumerate(P)}
    k, last = 0, -1
    while k < len(D) and D[k] in pp and pp[D[k]] > last:
        last = pp[D[k]]
        k += 1
    kept_max = max((pp[x] for x in D[:k]), default=-1)
    return [x for x in D[k:] if x in pp and pp[x] < kept_max]


def _po_follow(B, moved, D):
    """The tree following CE: each moved or re-added element to where CE draws it, the top, in CE's order."""
    s = set(moved)
    return [x for x in B if x not in s] + [x for x in D if x in s]


def _po_reconcile(B, D, keep_slots):
    """The tree against CE's current set: a new element goes in after the element CE draws just below it (first, when
    none); a removed one leaves, or keeps its slot (keep_slots), not drawn."""
    d = set(D)
    b = list(B) if keep_slots else [x for x in B if x in d]
    bs = set(b)
    after, head, anchor = {}, [], None
    for x in D:
        if x in bs:
            anchor = x
        elif anchor is None:
            head.append(x)
        else:
            after.setdefault(anchor, []).append(x)
    out_ = list(head)
    for x in b:
        out_.append(x)
        out_.extend(after.get(x, []))
    return out_


def _po_inversions(B, D, xs):
    """For each x: the elements the tree keeps above x that CE draws below it."""
    pb = {x: i for i, x in enumerate(B)}
    pd = {x: i for i, x in enumerate(D)}
    res = {}
    for x in xs:
        if x not in pb or x not in pd:
            continue
        ys = [y for y in D[:pd[x]] if pb.get(y, -1) > pb[x]]
        if ys:
            res[x] = ys
    return res


def _po_sync(scene, during, play, follow, owned=frozenset()):
    """Take CE's snapshot and update both models; return CE's moves, CE's re-adds and each model's inverted counts
    for this play's elements. `owned`: the elements of an owned re-add at a play with no case, which the old-slot
    model keeps at their owner's slot (V3's build: `introduce` places root children only, presence.py:333-340)."""
    D = _po_draw(scene, during)
    P = PO["P"]
    moved = _po_ce_moves(P, D)
    pset = set(P or [])
    readded = [x for x in D if x not in pset and x in PO["ever"]]
    for md in PO["mods"].values():
        ghosts = set(md["B"]) if md["slot"] else set()
        back = [x for x in readded if x in ghosts]  # re-adds the model holds a slot for
        held = [x for x in back if x in owned] if follow else []
        go = (moved + [x for x in back if x not in owned]) if follow else []
        if go:
            md["B"] = _po_follow(md["B"], go, D)
        md["B"] = _po_reconcile(md["B"], D, md["slot"])
        for x in (held if follow else moved + back):
            md["M"].setdefault(x, play)
        inv = _po_inversions(md["B"], D, list(md["M"]))
        for x in list(md["M"]):
            if x not in inv:
                del md["M"][x]
        md["inv"] = inv
    PO["P"] = D
    for m in scene.get_mobject_family_members():  # every object on the scene so far, groups included
        _po_keep(m)
        PO["ever"].add(id(m))
    stack = list(scene.mobjects)
    while stack:  # each object's owner in the scene's tree, the latest seen (kept after CE splits a group)
        g = stack.pop()
        for x in g.submobjects:
            PO["parent"][id(x)] = g
            stack.append(x)
    counts = {k: sum(1 for x, o in md["M"].items() if o == play and x in md["inv"]) for k, md in PO["mods"].items()}
    return moved, readded, counts


def _po_box(m, cache):
    k = id(m)
    if k in cache:
        return cache[k]
    r = None
    try:
        p = np.asarray(m.points)
        if len(p):
            lo, hi = p[:, :2].min(axis=0), p[:, :2].max(axis=0)
            vis, pad = True, 0.0
            if isinstance(m, manim.VMobject):
                sw = float(m.get_stroke_width() or 0)
                fa = m.fill_rgbas[:, 3] if len(m.fill_rgbas) else np.zeros(1)
                sa = m.stroke_rgbas[:, 3] if len(m.stroke_rgbas) else np.zeros(1)
                bw = float(getattr(m, "background_stroke_width", 0) or 0)
                ba = m.background_stroke_rgbas[:, 3] if len(getattr(m, "background_stroke_rgbas", [])) else np.zeros(1)
                vis = bool(fa.max() > 0 or (sw > 0 and sa.max() > 0) or (bw > 0 and ba.max() > 0))
                pad = 0.005 * max(sw if sa.max() > 0 else 0, bw if ba.max() > 0 else 0)
            r = (lo[0] - pad, lo[1] - pad, hi[0] + pad, hi[1] + pad, vis)
    except Exception as ex:  # noqa: BLE001
        PO["errors"]["box " + type(ex).__name__] += 1
    cache[k] = r
    return r


def _po_check(frame):
    """Per model: overlap of each inverted pair whose origin play is not yet decided, at this frame."""
    if PO["over"] is not None or not any(md["inv"] for md in PO["mods"].values()):
        return
    t0 = _po_cpu()
    cache = {}
    PO["checks"] += 1
    try:
        for name, md in PO["mods"].items():
            for x, ys in list(md["inv"].items())[:_PO_CAP_X]:
                origin = md["M"].get(x)
                if origin is None or origin in md["done"]:
                    continue
                bx = _po_box(PO["hold"][x], cache)
                if bx is None or not bx[4]:
                    continue
                for y in ys[-_PO_CAP_Y:]:
                    by = _po_box(PO["hold"][y], cache)
                    if by is None or not by[4]:
                        continue
                    if bx[0] <= by[2] and by[0] <= bx[2] and bx[1] <= by[3] and by[1] <= bx[3]:
                        md["done"].add(origin)
                        rec = PO["by_play"].get(origin)
                        if rec is not None:
                            rec["picture"][name] = {"frame": frame, "play_now": PO["n_plays"],
                                                    "x": type(PO["hold"][x]).__name__,
                                                    "y": type(PO["hold"][y]).__name__}
                        break
    except Exception as ex:  # noqa: BLE001
        PO["errors"]["check " + type(ex).__name__] += 1
    PO["spent"] += _po_cpu() - t0
    if PO["spent"] > _PO_BUDGET:
        PO["over"] = frame


def _po_site():
    f = sys._getframe(2)
    while f is not None:
        if _scene_code(f) and f.f_code.co_name not in ("play", "wait"):
            return f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


def _po_subject(a, fam_entry, top_entry, ever, leaf=False):
    m = getattr(a, "mobject", None)
    r = {"anim": type(a).__name__, "leaf": leaf}
    try:
        r["introducer"] = bool(a.is_introducer())
    except Exception:  # noqa: BLE001
        r["introducer"] = None
    try:
        r["remover"] = bool(a.is_remover())
    except Exception:  # noqa: BLE001
        r["remover"] = None
    if not isinstance(m, manim.Mobject):
        r["subject"] = None
        return r, None
    _po_keep(m)
    fam = m.get_family()
    for x in fam:
        _po_keep(x)
    mro = [c.__name__ for c in type(m).__mro__]
    r.update(subject=type(m).__name__, group_class="Group" in mro or "VGroup" in mro, members=len(m.submobjects),
             member_classes=dict(C.Counter(type(x).__name__ for x in m.submobjects).most_common(6)),
             family=len(fam), with_points=sum(1 for x in fam if x.has_points()),
             at_entry=("top level" if id(m) in top_entry else "in a family" if id(m) in fam_entry else
                       "on the scene before, removed" if id(m) in ever else "never added"),
             members_on_scene=sum(1 for x in fam if id(x) in fam_entry and x is not m))
    return r, m


def _po_cases(subs, n_subj):
    """V3's three cases as V10 states them and V3 confirmed (the head's exact predicates are read later)."""
    cases = []
    tops = [r for r in subs if not r["leaf"] and r.get("subject") is not None]
    for r in tops:
        grp = r["members"] > 0
        if grp and r["introducer"] is False:
            cases.append(("group", "absent at entry" if r["at_entry"] in ("on the scene before, removed", "never added")
                          else "on the scene at entry"))
        if grp and r["introducer"] and r["at_entry"] == "never added":
            cases.append(("fresh", "members on the scene" if r["members_on_scene"] else "all new"))
        adds = r["introducer"] or r["at_entry"] in ("on the scene before, removed", "never added")
        if n_subj >= 2 and adds:
            cases.append(("beside", ("introducer, " if r["introducer"] else "") + r["at_entry"]))
    out_ = {}
    for c, how in cases:
        out_.setdefault(c, set()).add(how)
    return {c: sorted(v) for c, v in out_.items()}


def _po_nodes(an, out_, depth=0):
    """Every animation of the play's composition at any depth, with its subject: an AnimationGroup is opened, and its
    own Group (CE's anim.mobject, which add_mobjects_from_animations adds) is a node of its own, labelled so the
    head's predicate can keep or drop it; a TransformMatching form is one node; Waits are none."""
    names = [c.__name__ for c in type(an).__mro__]
    if type(an).__name__ == "Wait":
        return
    if (isinstance(an, manim.AnimationGroup) and "TransformMatchingAbstractBase" not in names
            and getattr(an, "animations", None)):
        out_.append((an, depth, True))
        for b in an.animations:
            _po_nodes(b, out_, depth + 1)
        return
    out_.append((an, depth, False))


def _po_trigger(nodes, begin_fam_parent):
    """C3's structural trigger in CE terms (members or adds, at any depth), with C3's trim; the stopped model is not
    decidable CE-side, so every scene counts as stopped (an upper bound)."""
    members, adds, subj = set(), set(), {}
    for s, m in nodes:
        if m is None:
            continue
        subj[id(m)] = (s, m)
        own = "AnimationGroup's own Group" if s.get("composition") else None
        if s["members"] > 0:
            members.add(own or ("Group/VGroup" if s["group_class"] else "other with submobjects"))
        if s["introducer"] or s["at_entry"] in ("on the scene before, removed", "never added"):
            adds.add(own or (("introducer, " if s["introducer"] else "") + s["at_entry"]))
    exempt = False
    if len(subj) == 1:
        (s, m), = subj.values()
        exempt = s["members"] == 0 and id(m) not in begin_fam_parent
    fires = bool(members or adds) and not exempt
    return {"members": sorted(members), "adds": sorted(adds), "trim_exempt": exempt, "fires": fires,
            "n_subjects_any_depth": len(subj)}


_po_play_inner = manim.Scene.play


def _po_play_w(self, *a, **k):
    PO["n_plays"] += 1
    q = PO["n_plays"]
    cur = {"play": q, "frame0": S.get("frame")}
    try:
        fam_entry = {id(m) for m in self.get_mobject_family_members()}
        top_entry = {id(m) for m in self.mobjects}
        ever = set(PO["ever"])
        moved, readded, _ = _po_sync(self, False, q, True)  # between plays: author adds; the list model follows
        cur.update(fam_entry=fam_entry, top_entry=top_entry, ever=ever, between_moves=len(moved) + len(readded))
    except Exception as ex:  # noqa: BLE001
        PO["errors"]["entry " + type(ex).__name__] += 1
    PO["cur"] = cur
    try:
        return _po_play_inner(self, *a, **k)
    finally:
        try:
            rec = cur.get("rec")
            if rec is not None:
                moved, readded, counts = _po_sync(self, False, q, cur.get("follow", True), cur.get("owned", frozenset()))
                rec["ce_moves_end"] = len(moved)
                rec["ce_readds_end"] = len(readded)
                rec["ce_moves_end_classes"] = dict(C.Counter(type(PO["hold"][x]).__name__
                                                             for x in moved + readded).most_common(6))
                for name, n in counts.items():
                    rec["order"][name]["inverted_after_end"] = n
                    rec["order"][name]["differs"] = rec["order"][name]["differs"] or n > 0
                _po_check(S.get("frame"))
        except Exception as ex:  # noqa: BLE001
            PO["errors"]["end " + type(ex).__name__] += 1
        PO["cur"] = None


manim.Scene.play = _po_play_w
_po_begin_inner = manim.Scene.begin_animations


def _po_begin_w(self):
    r = _po_begin_inner(self)
    cur = PO.get("cur")
    if cur is None or "fam_entry" not in cur:
        return r
    try:
        q = cur["play"]
        subs, objs = [], []
        for an in self.animations or []:
            if type(an).__name__ == "Wait":
                continue
            s, m = _po_subject(an, cur["fam_entry"], cur["top_entry"], cur["ever"])
            subs.append(s)
            objs.append(m)
            if isinstance(an, manim.AnimationGroup):
                stack = list(getattr(an, "animations", []) or [])
                while stack and len(subs) < _PO_CAP_SUBJ:
                    b = stack.pop(0)
                    if isinstance(b, manim.AnimationGroup) and getattr(b, "animations", None):
                        stack[:0] = list(b.animations)
                        continue
                    s2, _ = _po_subject(b, cur["fam_entry"], cur["top_entry"], cur["ever"], leaf=True)
                    subs.append(s2)
        n_subj = len({id(m) for m in objs if m is not None})
        cases = _po_cases(subs, n_subj)  # the first three cases, kept as sub-splits
        nodes = []
        for an in self.animations or []:
            _po_nodes(an, nodes)
        nfacts = []
        for an, d, comp in nodes:
            s, m = _po_subject(an, cur["fam_entry"], cur["top_entry"], cur["ever"], leaf=d > 0)
            s["composition"] = comp
            nfacts.append((s, m))
        held_at_begin = set()
        stack = list(self.mobjects)
        while stack:
            g = stack.pop()
            for x in g.submobjects:
                held_at_begin.add(id(x))
                stack.append(x)
        trig = _po_trigger(nfacts, held_at_begin)
        follow = not trig["fires"]
        # an owned re-add (V3, c3/v3-group-readd 174e4b142): a subject the play adds (an introducer, or absent at
        # entry) that is re-added or new, held under an owner in the scene's tree (its last owner, with some other part
        # of the owner's family on the scene at entry); the old-slot model keeps it at its owner's slot
        owned_recs, owned_ids = [], set()
        for s, m in nfacts:
            if m is None or s["composition"] or s["at_entry"] not in ("on the scene before, removed", "never added"):
                continue
            g = PO["parent"].get(id(m))
            if g is None:
                continue
            own = {id(x) for x in m.get_family()}
            rest = [x for x in g.get_family() if id(x) not in own and x is not g]
            if any(id(x) in cur["fam_entry"] for x in rest):
                owned_recs.append({"subject": type(m).__name__, "owner": type(g).__name__,
                                   "at_entry": s["at_entry"], "owner_members": len(g.submobjects),
                                   "members": s["members"]})
                owned_ids |= own
        cur["owned"] = owned_ids
        cur["follow"] = follow
        moved, readded, counts = _po_sync(self, True, q, follow, owned_ids)
        by_subj = []
        for m in objs:
            ids = {id(x) for x in m.get_family()} if m is not None else set()
            by_subj.append([sum(1 for x in moved if x in ids), sum(1 for x in readded if x in ids)])
        rec = {"play": q, "admit_play": S.get("play"), "line": _po_site(), "frame0": cur["frame0"],
               "n_subjects": n_subj, "subjects": subs[:_PO_CAP_SUBJ], "cases": cases,
               "ce_moves_begin": len(moved), "ce_readds_begin": len(readded),
               "ce_moves_begin_classes": dict(C.Counter(type(PO["hold"][x]).__name__
                                                        for x in moved + readded).most_common(6)),
               "moved_readded_by_subject": by_subj,
               "order": {k: {"inverted_at_begin": n, "differs": n > 0} for k, n in counts.items()},
               "picture": {}, "owned": owned_recs, "trigger": trig}
        cur["rec"] = rec
        PO["by_play"][q] = rec
        if (cases or moved or readded or owned_recs or any(counts.values()) or trig["fires"]
                or trig["trim_exempt"]):
            PO["plays"].append(rec)
        _po_check(S.get("frame"))
    except Exception as ex:  # noqa: BLE001
        PO["errors"]["begin " + type(ex).__name__] += 1
    return r


manim.Scene.begin_animations = _po_begin_w
_po_render_inner = CairoRenderer.render


def _po_render_w(self, scene, time, moving_mobjects=None):
    r = _po_render_inner(self, scene, time, moving_mobjects)
    _po_check(S.get("frame"))
    return r


CairoRenderer.render = _po_render_w
_po_reset_inner = reset


def reset(name):  # noqa: F811
    _po_reset_inner(name)
    _po_reset()


_po_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    _po_emit_inner(err, cls)
    out.write(json.dumps({"t": "po", "scene": S["name"], "error": err, "plays": PO["n_plays"], "records": PO["plays"],
                          "models": list(_PO_MODELS), "overlap_budget_hit_at_frame": PO["over"],
                          "overlap_cpu_s": round(PO["spent"], 3), "overlap_checks": PO["checks"],
                          "errors": dict(PO["errors"])}, default=str) + "\n")
    out.flush()


_po_reset()
