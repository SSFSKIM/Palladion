"""Builds admit.py from held4.py (V10's, sha256 b1f7a181) by exact replacements, each asserted to match once."""
import json, sys
src = open("held4.py").read()
ROWS = json.load(open("idiom_raise_rows.json"))


def rep(old, new, count=1):
    global src
    n = src.count(old)
    assert n == count, (n, old[:80])
    src = src.replace(old, new)


rep('"""held4 (V10 for C3, 2026-12-13):', '''"""admit (P1 for V10, 2026-12-15): held4.py, below, with mirrors of the refusals at b60c79f4b added; one `admit` line
per scene. A run of each scene through the pinned release (Manim CE 0.20.1), not a build through the SDK: every share it
gives is a mirror, not an SDK build. Added to held4's record (admit_summary.py decides from it):

- the bake's refusals: a hold within an author updater's window (`_Loop._refuse_held`: its family suspended by a play,
  held4's holds), a call on a live copy (`_Loop._calls`: a copy's call, `copy_first`), a write of a property an item
  also writes inside the window (`_Loop._first_write`'s two writers: each write's aspects against the plays' sampled
  leaf writes), BAKE_MAKES_MOBJECT (a Mobject made, copied, or a member added or removed, by the author's own call,
  during a step), BAKE_EDITS_UPDATERS (held4's schedule verb in a step), BAKE_ANIMATED_READ (a read, in a step, of an
  object a play animates before the window's end), BAKE_LIVE_OBJECT_WRITE (a write, during a play, of an object that
  play animates, outside the carrier's family), STEP_NOT_FINITE (a written point not finite);
- per play, each leaf's writes sampled at its own progress 0.25, 0.5 and 1 (its `interpolate` wrapped on the instance:
  the members and aspects the call changed): `animated` and PROPERTY_CONFLICT's two leaves overlapping in time that
  write one aspect of one member;
- the scene-list owners (`timeline/owners.py`): each `Scene.replace` whose old object sat in an owner's members, and
  every later play naming that owner (OwnerRefused); an exact `Group` the script adds between plays and the matching
  transforms (ModelStopped's Unmodelled);
- MANIM_IDIOM: the compat table's raise rows at b60c79f4b, by the author's own call where a hook can see it (`run`),
  else by the scene class's source (`shape`); play, wait, construct, setup, render and tear_down are the
  translation's frame and are not counted;
- TIME_VARYING_READ: a ValueTracker's value used as a number by the author's code (bool, comparison, int, round,
  format, float), in construct or in a step, the value carried through arithmetic (`_Watched`); and, per updater, the
  concrete-use opcodes its code holds (a shape match).

held4 (V10 for C3, 2026-12-13):''')
rep('One `held4` line per scene."""', 'One `held4` line per scene (here one `admit` line)."""')
rep('DECIDERS = "python/palladion/animation/updaters.py at 1716b4b70"',
    'DECIDERS = ("held4: python/palladion/animation/updaters.py at 1716b4b70; admit: animation/{updaters,bake,callform,'
    'schedule}.py, timeline/owners.py and compat/table.py at b60c79f4b")\n'
    'IDIOM_ROWS = ' + repr([tuple(r) for r in ROWS]) + '\n'
    'FRAME_NAMES = {"construct", "play", "wait", "setup", "render", "tear_down"}  # the translation\'s frame')
rep("""             sdepth=0)""", """             sdepth=0, play_frame={}, play_fam=set(), pfam={}, leafw={}, animated={}, replaces=[],
             idioms={}, group_adds=[], tvr_construct=[], mk=0)""")
# per-aspect fingerprints
rep("def _mobs(v):", '''ASPECTS = ("points", "fill", "stroke", "width", "members")


def _fpa(m):
    """Per aspect: hashes of the points, fill and stroke rgbas, the stroke width and the members (by id)."""
    d = m.__dict__
    out = []
    for a in ("points", "fill_rgbas", "stroke_rgbas"):
        v = d.get(a)
        out.append(hashlib.blake2b(str(v.shape).encode() + np.ascontiguousarray(v).tobytes(), digest_size=8).digest()
                   if isinstance(v, np.ndarray) else None)
    out.append(repr(d.get("stroke_width")))
    out.append(tuple(id(x) for x in d.get("submobjects", ())))
    return tuple(out)


def _changed(a, b):
    return frozenset(ASPECTS[i] for i in range(5) if a[i] != b[i])


def _mobs(v):''')
rep('''c["rec"]["verbs_step"].add(name)''', '''c["rec"]["verbs_step"].add(name)
        if c["rec"].get("verbs_first") is None:
            c["rec"]["verbs_first"] = S["frame"]''')
rep('''"ancestry": _ancestry(type(self)), "late_call": bool(call_updater) and S["play"] > 0}''',
    '''"ancestry": _ancestry(type(self)), "late_call": bool(call_updater) and S["play"] > 0,
           "live_obj": None, "nonfinite": None, "makes": None, "copy_first": None, "verbs_first": None,
           "read_first": {}, "write_first": None, "tvr": None}''')
rep('''                        rec["reads"][id(x)] = x''', '''                        rec["reads"][id(x)] = x
                        rec["read_first"][id(x)] = S["frame"]''')
rep('''            before = {k: _fp(v[0]) for k, v in routes.items()}''',
    '''            before = {k: _fpa(v[0]) for k, v in routes.items()}''')
rep('''        rec["calls" if on_orig else "copy_calls"] += 1''', '''        rec["calls" if on_orig else "copy_calls"] += 1
        if not on_orig and rec["copy_first"] is None:
            rec["copy_first"] = S["frame"]
        own_now = None''')
rep('''                if _fp(obj) != before[k]:
                    ALIVE.append(obj)
                    e = tgt.setdefault(k, {"class": type(obj).__name__, "routes": set(), "calls": 0})
                    e["routes"] |= rs
                    e["calls"] += 1''', '''                after = _fpa(obj)
                if after != before[k]:
                    ALIVE.append(obj)
                    e = tgt.setdefault(k, {"class": type(obj).__name__, "routes": set(), "calls": 0, "aspects": set(),
                                           "first": (S["frame"], S["play"], S["inplay"])})
                    e["routes"] |= rs
                    e["calls"] += 1
                    e["aspects"] |= _changed(before[k], after)
                    if rec["write_first"] is None:
                        rec["write_first"] = S["frame"]
                    if own_now is None:
                        own_now = {id(x) for x in m.get_family()}
                    # BAKE_LIVE_OBJECT_WRITE: outside the carrier's family, an object the running play animates
                    if rec["live_obj"] is None and S["inplay"] and k not in own_now and k in S["play_fam"]:
                        rec["live_obj"] = (S["frame"], S["play"], type(obj).__name__)
                    if rec["nonfinite"] is None:  # STEP_NOT_FINITE
                        p_ = obj.__dict__.get("points")
                        if isinstance(p_, np.ndarray) and p_.size and not np.isfinite(p_).all():
                            rec["nonfinite"] = S["frame"]''')
# leaves sampled, the play's animated family, per play
rep('''def begin_animations(self):
    r = _begin(self)''', '''SAMPLE_AT = (0.25, 0.5)


def _leafwalk(a, t0, scale, out_):
    subs = getattr(a, "animations", None)
    if isinstance(a, manim.AnimationGroup) and subs:
        k = float(a.run_time) / float(a.max_end_time) if a.max_end_time else 0.0
        for row in a.anims_with_timings:
            _leafwalk(row["anim"], t0 + float(row["start"]) * k * scale, scale * k, out_)
    else:
        out_.append((a, t0, t0 + float(a.run_time) * scale))


def _sample(a, lr, q):
    """Wraps leaf `a`'s interpolate (on the instance): at its progress crossing 0.25 and 0.5, and at 1, the members and
    aspects of its object's family that call changed (the leaf's own write, apart from any updater's)."""
    orig = a.interpolate
    st = {"n": 0, "end": False}

    def interpolate(alpha, *args, **kw):
        due = False
        while st["n"] < len(SAMPLE_AT) and alpha >= SAMPLE_AT[st["n"]]:
            st["n"] += 1
            due = True
        if alpha >= 1.0 and not st["end"]:
            st["end"] = due = True
        if not due:
            return orig(alpha, *args, **kw)
        try:
            fam = a.mobject.get_family()
            before = [_fpa(x) for x in fam]
        except Exception:  # noqa: BLE001
            return orig(alpha, *args, **kw)
        r = orig(alpha, *args, **kw)
        try:
            for x, b in zip(fam, before):
                ch = _changed(b, _fpa(x))
                if ch:
                    lr["w"].update((id(x), c) for c in ch)
                    S["animated"].setdefault(q, set()).add(id(x))
        except Exception as ex:  # noqa: BLE001
            S["errors"]["sample " + type(ex).__name__] += 1
        return r
    a.interpolate = interpolate


def begin_animations(self):
    q = S["play"]
    S["play_frame"][q] = S["frame"]
    r = _begin(self)
    try:
        leaves, pf, lrs = [], set(), []
        for a in self.animations or []:
            _leafwalk(a, 0.0, 1.0, leaves)
        for j, (a, s0, e0) in enumerate(leaves):
            mob = getattr(a, "mobject", None)
            if type(a).__name__ == "Wait" or not isinstance(mob, manim.Mobject) or e0 - s0 <= 0:
                continue
            fam = mob.get_family()
            ALIVE.extend(fam)
            pf.update(id(x) for x in fam)
            lr = {"j": j, "class": type(a).__name__, "s": s0, "e": e0, "w": set()}
            lrs.append(lr)
            _sample(a, lr, q)
        S["play_fam"] = pf
        S["pfam"][q] = pf
        S["leafw"][q] = lrs
    except Exception as ex:  # noqa: BLE001
        S["errors"]["leaves " + type(ex).__name__] += 1''')
rep('''        S["inplay"] = False''', '''        S["inplay"] = False
        S["play_fam"] = set()''')
# hooks: owners, makes, idioms, tracker values
rep('''manim.Scene.play = _play_w''', '''manim.Scene.play = _play_w
import types as _types  # noqa: E402
_MANIM_DIR = os.path.dirname(manim.__file__) + os.sep
_SELF_FILE = os.path.abspath(__file__)


def _caller_is_author(obj, depth=2):
    """The first frame above, past Manim's own frames on the same object (a subclass's method calling its base's) and
    this instrument's, is the author's."""
    f = sys._getframe(depth)
    while f is not None and ((f.f_code.co_filename.startswith(_MANIM_DIR) and f.f_locals.get("self") is obj)
                             or os.path.abspath(f.f_code.co_filename) == _SELF_FILE):
        f = f.f_back
    return f is not None and f.f_code.co_filename.startswith(WORK_DIRS)


def _ctor_caller_is_author(obj, depth=2):
    """The caller of the outermost constructor of `obj` (frames named __init__ on it, a subclass's included) is the
    author's."""
    f = sys._getframe(depth)
    while f is not None and ((f.f_code.co_name == "__init__" and f.f_locals.get("self") is obj)
                             or os.path.abspath(f.f_code.co_filename) == _SELF_FILE):
        f = f.f_back
    return f is not None and f.f_code.co_filename.startswith(WORK_DIRS)


def _in_step():
    c = S.get("call")
    return c["rec"] if c is not None and c.get("rec") is not None else None


# ---- scene-list owners (timeline/owners.py): Manim's replace writing into an owner's members
_replace = manim.Scene.replace


def _replace_w(self, old_mobject, new_mobject):
    try:
        def find(lst):
            for mob in lst:
                if any(x is old_mobject for x in mob.submobjects):
                    return mob
                got = find(mob.submobjects)
                if got is not None:
                    return got
            return None
        top = any(x is old_mobject for x in list(self.mobjects) + list(self.foreground_mobjects))
        owner = None if top else (find(self.mobjects) or find(self.foreground_mobjects))
        if owner is not None:
            ALIVE.append(owner)
            S["replaces"].append({"owner": id(owner), "owner_class": type(owner).__name__, "play": S["play"],
                                  "frame": S["frame"]})
    except Exception as ex:  # noqa: BLE001
        S["errors"]["replace " + type(ex).__name__] += 1
    return _replace(self, old_mobject, new_mobject)


manim.Scene.replace = _replace_w


# ---- BAKE_MAKES_MOBJECT: made, copied, or a member added or removed, by the author's own call in a step
def _makes(what):
    rec = _in_step()
    if rec is not None and rec["makes"] is None:
        rec["makes"] = (S["frame"], what)


_mob_init = manim.Mobject.__init__


def _mob_init_w(self, *a, **k):
    if not S["mk"] and _in_step() is not None and _ctor_caller_is_author(self):
        _makes("makes a " + type(self).__name__)
    S["mk"] += 1
    try:
        return _mob_init(self, *a, **k)
    finally:
        S["mk"] -= 1


manim.Mobject.__init__ = _mob_init_w


def _member_hook(cls, name, verb):
    orig = cls.__dict__.get(name)
    if orig is None:
        return

    def w(self, *a, **k):
        if _in_step() is not None and _caller_is_author(self):
            _makes(f"{verb} ({type(self).__name__}.{name})")
        return orig(self, *a, **k)
    w.__name__ = name
    setattr(cls, name, w)


for _c in (manim.Mobject, manim.VMobject):
    for _n, _v in (("add", "adds a member"), ("add_to_back", "adds a member"), ("remove", "removes a member"),
                   ("copy", "makes a copy")):
        _member_hook(_c, _n, _v)
_scene_add, _scene_remove = manim.Scene.add, manim.Scene.remove


def _scene_add_w(self, *mobjects):
    if _in_step() is not None and _caller_is_author(self):
        _makes("adds to the scene")
    elif not S["inplay"] and any(type(m) is manim.Group for m in mobjects) and _caller_is_author(self):
        S["group_adds"].append(S["frame"])  # ModelStopped's Unmodelled: an exact Group added between plays
    return _scene_add(self, *mobjects)


def _scene_remove_w(self, *mobjects):
    if _in_step() is not None and _caller_is_author(self):
        _makes("removes from the scene")
    return _scene_remove(self, *mobjects)


manim.Scene.add, manim.Scene.remove = _scene_add_w, _scene_remove_w


# ---- MANIM_IDIOM by the author's own call (the compat table's raise rows at b60c79f4b)
def _idiom(name, how="run"):
    if name not in S["idioms"]:
        S["idioms"][name] = (how, S["frame"])


def _nearest_manim(cls):
    for b in cls.__mro__:
        if (b.__module__ or "").startswith("manim"):
            return b
    return None


def _class_idiom(cls, name):
    orig = cls.__dict__.get("__init__")
    if orig is None:
        return

    def w(self, *a, **k):
        nb = _nearest_manim(type(self))
        if nb is cls and _ctor_caller_is_author(self):
            _idiom(name)
        return orig(self, *a, **k)
    w.__name__ = "__init__"
    cls.__init__ = w


def _function_idiom(name):
    orig = getattr(manim, name, None)
    if orig is None or isinstance(orig, type) or not callable(orig):
        return

    def w(*a, **k):
        if sys._getframe(1).f_code.co_filename.startswith(WORK_DIRS):
            _idiom(name)
        return orig(*a, **k)
    w.__name__ = name
    setattr(manim, name, w)


def _method_idiom(base, name, label):
    for cls in {base, *[c for c in vars(manim).values() if isinstance(c, type) and issubclass(c, base)]}:
        orig = cls.__dict__.get(name)
        if orig is None or not callable(orig):
            continue

        def w(self, *a, _orig=orig, **k):
            if _caller_is_author(self):
                _idiom(label)
            return _orig(self, *a, **k)
        w.__name__ = name
        setattr(cls, name, w)


STATIC_IDIOMS = []  # (label, kind, name): what the scene class's source decides
for _name, _recv, _acc, _fam in IDIOM_ROWS:
    _label = f"{_recv}.{_acc}:{_name}"
    if _recv == "top" and _acc == "call":
        _v = getattr(manim, _name, None)
        if isinstance(_v, type):
            _class_idiom(_v, _label)
        elif callable(_v):
            _function_idiom(_name)
        STATIC_IDIOMS.append((_label, "name", _name))
    elif _recv == "top" and _acc == "get":
        _v = getattr(manim, _name, None)
        if callable(_v) and not isinstance(_v, type):
            _function_idiom(_name)
        STATIC_IDIOMS.append((_label, "name", _name))
    elif _recv in ("Mobject", "Scene", "Animation") and _acc == "call" and _name not in FRAME_NAMES:
        _method_idiom({"Mobject": manim.Mobject, "Scene": manim.Scene, "Animation": Animation}[_recv], _name, _label)
        STATIC_IDIOMS.append((_label, "attr", _name))
        if _recv == "Animation":
            STATIC_IDIOMS.append((_label, "defines", _name))
    elif _acc in ("get", "set") and _recv in ("Mobject", "Scene", "config"):
        STATIC_IDIOMS.append((_label, "store" if _acc == "set" else ("config" if _recv == "config" else "attr"), _name))
    elif _recv == "animate":
        STATIC_IDIOMS.append((_label, "animate", _name))
    elif _recv.startswith("class:"):
        STATIC_IDIOMS.append((_label, "attr", _name))
_TOP_RUN = {f"top.call:{n}" for n, r, a, f in IDIOM_ROWS if r == "top"} | {f"top.get:{n}" for n, r, a, f in IDIOM_ROWS
                                                                           if r == "top"}
for _k in list(_TOP_RUN):
    pass
# `.animate.become(...)` and the like: the builder's attribute read by the author
try:
    from manim.animation.animation import _AnimationBuilder as _AB  # noqa: E402
except ImportError:
    from manim.mobject.mobject import _AnimationBuilder as _AB  # noqa: E402
_ab_getattr = _AB.__getattr__
_ANIMATE_ROWS = {n for n, r, a, f in IDIOM_ROWS if r == "animate"}


def _ab_getattr_w(self, name):
    if name in _ANIMATE_ROWS and sys._getframe(1).f_code.co_filename.startswith(WORK_DIRS):
        _idiom(f"animate.call:{name}")
    return _ab_getattr(self, name)


_AB.__getattr__ = _ab_getattr_w


def static_idioms(cls):
    """The raise rows the scene class's source names (a shape match): a name read, an attribute read or call, an
    attribute stored, an author's Animation subclass defining a hook, `config.<name>`, `.animate.<name>`."""
    import ast as _ast, inspect as _inspect, textwrap as _tw
    try:
        tree = _ast.parse(_tw.dedent(_inspect.getsource(cls)))
    except Exception:  # noqa: BLE001
        return {}
    names, attrs, stores, cfg, anim = set(), set(), set(), set(), set()
    for n in _ast.walk(tree):
        if isinstance(n, _ast.Name):
            names.add(n.id)
        elif isinstance(n, _ast.Attribute):
            attrs.add(n.attr)
            if isinstance(n.ctx, _ast.Store):
                stores.add(n.attr)
            if isinstance(n.value, _ast.Name) and n.value.id == "config":
                cfg.add(n.attr)
            if isinstance(n.value, _ast.Attribute) and n.value.attr == "animate":
                anim.add(n.attr)
    mod = sys.modules.get(cls.__module__)
    defines = set()
    for v in (vars(mod).values() if mod else ()):
        if isinstance(v, type) and issubclass(v, Animation) and v.__module__ == cls.__module__:
            defines |= set(vars(v))
    got = {}
    for label, kind, name in STATIC_IDIOMS:
        hit = (kind == "name" and name in names or kind == "attr" and name in attrs or
               kind == "store" and name in stores or kind == "config" and name in cfg or
               kind == "animate" and name in anim or kind == "defines" and name in defines)
        if hit:
            got[label] = kind
    return got


# ---- TIME_VARYING_READ: a tracker's value used as a number by the author's code
class _Watched(float):
    """A ValueTracker's value as Manim gives it, carried through arithmetic, its concrete uses by the author noted."""
    __slots__ = ("tid",)

    def _use(self, what):
        f = sys._getframe(2)
        if f.f_code.co_filename.startswith(WORK_DIRS):
            rec = _in_step()
            site = (os.path.relpath(f.f_code.co_filename, WORK), f.f_lineno)
            if rec is not None:
                if rec["tvr"] is None:
                    rec["tvr"] = (S["frame"], what, self.tid, site)
            elif len(S["tvr_construct"]) < 20:
                S["tvr_construct"].append((S["frame"], what, self.tid, site))


def _wrap(v, tid):
    w = _Watched(v)
    w.tid = tid
    return w


def _concrete(name, what):
    real = getattr(float, name)

    def m(self, *a):
        self._use(what)
        return real(self, *a)
    m.__name__ = name
    return m


for _n, _what in (("__bool__", "bool()"), ("__int__", "int()"), ("__index__", "an index"), ("__round__", "round()"),
                  ("__format__", "format"), ("__lt__", "a comparison"), ("__le__", "a comparison"),
                  ("__gt__", "a comparison"), ("__ge__", "a comparison"), ("__trunc__", "int()"),
                  ("__floor__", "math.floor"), ("__ceil__", "math.ceil")):
    if hasattr(float, _n):
        setattr(_Watched, _n, _concrete(_n, _what))


def _carry(name):
    real = getattr(float, name)

    def m(self, *a):
        r = real(self, *a)
        if r is NotImplemented or not isinstance(r, float):
            return r
        return _wrap(r, self.tid)
    m.__name__ = name
    return m


for _n in ("__add__", "__radd__", "__sub__", "__rsub__", "__mul__", "__rmul__", "__truediv__", "__rtruediv__",
           "__pow__", "__rpow__", "__neg__", "__pos__", "__abs__", "__mod__", "__rmod__", "__floordiv__",
           "__rfloordiv__"):
    setattr(_Watched, _n, _carry(_n))
_get_value = manim.ValueTracker.get_value


def _get_value_w(self):
    v = _get_value(self)
    if sys._getframe(1).f_code.co_filename.startswith(WORK_DIRS) and isinstance(v, (float, np.floating)) \\
            and not isinstance(v, bool):
        ALIVE.append(self)
        return _wrap(float(v), id(self))
    return v


manim.ValueTracker.get_value = _get_value_w''')
# TVR static: the concrete-use opcodes in an updater's code
rep('''def emit_scene(err):''', '''def concrete_ops(codes):
    """A shape match for TIME_VARYING_READ in a step: the opcodes and builtins of a concrete use in the updater's code
    and the author's functions it reaches."""
    import dis
    got = set()
    for code in codes:
        for i in dis.get_instructions(code):
            if i.opname in ("COMPARE_OP", "FORMAT_VALUE", "FORMAT_SIMPLE", "FORMAT_WITH_SPEC", "CONVERT_VALUE"):
                got.add(i.opname)
            elif i.opname in ("LOAD_GLOBAL", "LOAD_NAME") and i.argval in ("float", "int", "round", "bool", "math"):
                got.add(i.argval)
    return sorted(got)


def emit_scene(err, cls=None):''')
rep('''            ups[uid]["typed"], ups[uid]["parted"] = typed_and_parted(u["fn"], u["owner_obj"], cw)''',
    '''            ups[uid]["typed"], ups[uid]["parted"] = typed_and_parted(u["fn"], u["owner_obj"], cw)
            ups[uid]["concrete_ops"] = concrete_ops(cw["codes"])''')
# per updater: the bake's readings, from the record
rep('''        ups[uid]["holds"] = holds''', '''        ups[uid]["holds"] = holds
        rm_play = u["removed"][0] if u["removed"] else None  # plays begun when its window ended
        inwin = lambda q: q >= u["added_at_play"] and (rm_play is None or q < rm_play)  # noqa: E731
        hold = next((h for h in holds if h["suspends"] and inwin(h["play"])), None)
        ups[uid]["bake_hold"] = None if hold is None else (S["play_frame"].get(hold["play"]), hold["play"], hold["class"])
        anim_q = {}
        for q_, ids in S["animated"].items():
            if rm_play is None or q_ < rm_play:
                for i in ids:
                    anim_q[i] = min(q_, anim_q.get(i, q_))
        hits = sorted((u["read_first"].get(i, 0), anim_q[i]) for i in u["reads"] if i in anim_q)
        ups[uid]["animated_read"] = hits[0] if hits else None
        W = {}
        for k_, e in u["writes"].items():
            for a_ in e["aspects"]:
                W[(k_, a_)] = e["first"][1] - (1 if e["first"][2] else 0)
        tw = None
        for q_ in sorted(S["leafw"]):
            if not inwin(q_):
                continue
            for lr in S["leafw"][q_]:
                both = [x for x in lr["w"] if x in W and q_ >= W[x]]
                if both:
                    tw = (S["play_frame"].get(q_), q_, lr["class"], sorted({x[1] for x in both}))
                    break
            if tw:
                break
        ups[uid]["two_writers_bake"] = tw
        ups[uid]["read_first_n"] = len(u["read_first"])''')
rep('''        ups[uid]["writes"] = [{"id": k, "class": e["class"], "routes": sorted(e["routes"]), "calls": e["calls"]}
                              for k, e in u["writes"].items()]''',
    '''        ups[uid]["writes"] = [{"id": k, "class": e["class"], "routes": sorted(e["routes"]), "calls": e["calls"],
                               "aspects": sorted(e["aspects"]), "first": e["first"]} for k, e in u["writes"].items()]''')
rep('''                                                            "removed", "sets")}''',
    '''                                                            "removed", "sets", "read_first")}''')
# scene-level: conflicts, owners, idioms, tvr
rep('''    out.write(json.dumps({"t": "held4", "deciders": DECIDERS, "scene": S["name"], "error": err, "plays": plays,''',
    '''    conflicts = []  # PROPERTY_CONFLICT: two leaves of one play overlapping in time writing one aspect of one member
    for q_, lrs in sorted(S["leafw"].items()):
        for i_, a_ in enumerate(lrs):
            for b_ in lrs[i_ + 1:]:
                if a_["s"] < b_["e"] - 1e-9 and b_["s"] < a_["e"] - 1e-9:
                    both = a_["w"] & b_["w"]
                    if both and len(conflicts) < 20:
                        conflicts.append((S["play_frame"].get(q_), q_, a_["class"], b_["class"],
                                          sorted({x[1] for x in both})))
    owners = []  # OwnerRefused: a play naming an owner Manim's replace wrote into, from the replacing play on
    for r_ in S["replaces"]:
        for q_ in sorted(S["pfam"]):
            if q_ >= r_["play"] - 1 and r_["owner"] in S["pfam"][q_]:
                kind = "in_play" if q_ == r_["play"] - 1 else "later"
                if kind == "in_play" and not any(r_["owner"] in set() for _ in ()):
                    pass
                owners.append((S["play_frame"].get(q_), q_, kind, r_["owner_class"]))
                break
    matching = sorted({s["class"] for s in S["sus_all"] if s["class"] in ("TransformMatchingShapes", "TransformMatchingTex")})
    try:
        stat = static_idioms(cls) if cls is not None else {}
    except Exception as ex:  # noqa: BLE001
        S["errors"]["static " + type(ex).__name__] += 1
        stat = {}
    idioms = {k: list(v) for k, v in S["idioms"].items()}
    for k, v in stat.items():
        idioms.setdefault(k, ["shape:" + v, None])
    out.write(json.dumps({"t": "admit", "deciders": DECIDERS, "scene": S["name"], "error": err, "plays": plays,
                          "conflicts": conflicts, "owners": owners, "replaces": len(S["replaces"]),
                          "group_adds": S["group_adds"][:5], "matching": matching, "idioms": idioms,
                          "tvr_construct": S["tvr_construct"], "play_frames": [S["play_frame"].get(q_) for q_ in
                                                                                range(S["play"])],''')
rep('''    emit_scene(err)''', '''    emit_scene(err, cls)''')

# ---- second pass: fixes
rep("""                kind = "in_play" if q_ == r_["play"] - 1 else "later"
                if kind == "in_play" and not any(r_["owner"] in set() for _ in ()):
                    pass
""", """                kind = "in_play" if q_ == r_["play"] - 1 else "later"
""")
rep("""_TOP_RUN = {f"top.call:{n}" for n, r, a, f in IDIOM_ROWS if r == "top"} | {f"top.get:{n}" for n, r, a, f in IDIOM_ROWS
                                                                           if r == "top"}
for _k in list(_TOP_RUN):
    pass
""", """ROW_LABELS = {f"{r}.{a}:{n}" for n, r, a, f in IDIOM_ROWS}
""")
rep("""def _function_idiom(name):
    orig = getattr(manim, name, None)""", """def _function_idiom(name, label):
    orig = getattr(manim, name, None)""")
rep("""        if sys._getframe(1).f_code.co_filename.startswith(WORK_DIRS):
            _idiom(name)
        return orig(*a, **k)""", """        if sys._getframe(1).f_code.co_filename.startswith(WORK_DIRS):
            _idiom(label)
        return orig(*a, **k)""")
rep("""            _function_idiom(_name)
        STATIC_IDIOMS.append((_label, "name", _name))
    elif _recv == "top" and _acc == "get":""", """            _function_idiom(_name, _label)
        STATIC_IDIOMS.append((_label, "name", _name))
    elif _recv == "top" and _acc == "get":""")
rep("""        if callable(_v) and not isinstance(_v, type):
            _function_idiom(_name)""", """        if callable(_v) and not isinstance(_v, type):
            _function_idiom(_name, _label)""")
rep("""        orig = cls.__dict__.get(name)
        if orig is None or not callable(orig):
            continue

        def w(self, *a, _orig=orig, **k):
            if _caller_is_author(self):
                _idiom(label)
            return _orig(self, *a, **k)
        w.__name__ = name
        setattr(cls, name, w)""", """        orig = cls.__dict__.get(name)
        if not isinstance(orig, _types.FunctionType):
            continue

        def w(self, *a, _orig=orig, **k):
            if _caller_is_author(self):
                _idiom(label)
            return _orig(self, *a, **k)
        w.__name__ = name
        w.__code__ = w.__code__.replace(co_name=name)  # held4's `_incidental` reads a method's name off its frame
        setattr(cls, name, w)""")
rep("""            _makes(f"{verb} ({type(self).__name__}.{name})")
        return orig(self, *a, **k)
    w.__name__ = name
    setattr(cls, name, w)""", """            _makes(f"{verb} ({type(self).__name__}.{name})")
        return orig(self, *a, **k)
    w.__name__ = name
    w.__code__ = w.__code__.replace(co_name=name)
    setattr(cls, name, w)""")
rep("""    __slots__ = ("tid",)

""", "")
rep("""                  ("__floor__", "math.floor"), ("__ceil__", "math.ceil")):""",
    """                  ("__floor__", "math.floor"), ("__ceil__", "math.ceil"), ("__eq__", "a comparison"),
                  ("__ne__", "a comparison")):""")
rep("""for _n in ("__add__", "__radd__",""", """_Watched.__hash__ = float.__hash__
for _n in ("__add__", "__radd__",""")
rep("""        return _wrap(float(v), id(self))
    return v


manim.ValueTracker.get_value = _get_value_w""", """        return _wrap(float(v), id(self))
    return v


_get_value_w.__code__ = _get_value_w.__code__.replace(co_name="get_value")  # a getter by name, for `_incidental`
manim.ValueTracker.get_value = _get_value_w""")
# the scene's own Manim bases that are raise rows (MovingCameraScene, ...): the author's class, constructed here
rep("""    reset(cls.__name__)
    err = None""", """    reset(cls.__name__)
    for _b in cls.__mro__[1:]:
        if (_b.__module__ or "").startswith("manim") and f"top.call:{_b.__name__}" in ROW_LABELS:
            _idiom(f"top.call:{_b.__name__}")
    err = None""")

# ---- third pass: BASE_EDIT_AFTER_TIMELINE (a body edit between plays of an object a play named) and TVR's tracker
rep("""             idioms={}, group_adds=[], tvr_construct=[], mk=0)""",
    """             idioms={}, group_adds=[], tvr_construct=[], mk=0, named={}, snap={}, gap_written=set(),
             base_edit=None)""")
rep("""def _play_w(self, *a, **k):""", """def _base_edits():
    \"\"\"BASE_EDIT_AFTER_TIMELINE: an object a play (or an add after the first play) named, changed between the end of
    the previous play and this one, by no updater call in between (the script's body).\"\"\"
    if S["base_edit"] is None and S["snap"]:
        for i, fp in S["snap"].items():
            x = S["named"].get(i)
            if x is not None and i not in S["gap_written"] and _fpa(x) != fp:
                S["base_edit"] = (S["frame"], S["play"], type(x).__name__, sorted(_changed(fp, _fpa(x))))
                break
    S["gap_written"] = set()


def _play_w(self, *a, **k):""")
rep("""    S["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        S["inplay"] = False
        S["play_fam"] = set()""", """    try:
        _base_edits()
    except Exception as ex:  # noqa: BLE001
        S["errors"]["base_edit " + type(ex).__name__] += 1
    S["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        S["inplay"] = False
        S["play_fam"] = set()
        try:
            if S["base_edit"] is None:
                S["snap"] = {i: _fpa(x) for i, x in S["named"].items()}
        except Exception as ex:  # noqa: BLE001
            S["errors"]["snap " + type(ex).__name__] += 1""")
# what a play names: every leaf's family (kept by object, so the snapshot can read it)
rep("""            fam = mob.get_family()
            ALIVE.extend(fam)
            pf.update(id(x) for x in fam)""", """            fam = mob.get_family()
            ALIVE.extend(fam)
            pf.update(id(x) for x in fam)
            for x in fam:
                S["named"][id(x)] = x""")
rep("""    elif not S["inplay"] and any(type(m) is manim.Group for m in mobjects) and _caller_is_author(self):
        S["group_adds"].append(S["frame"])  # ModelStopped's Unmodelled: an exact Group added between plays""",
    """    elif not S["inplay"] and _caller_is_author(self):
        if any(type(m) is manim.Group for m in mobjects):
            S["group_adds"].append(S["frame"])  # ModelStopped's Unmodelled: an exact Group added between plays
        if S["play"] > 0:  # an add on the timeline names its objects (the SDK's Add item takes them)
            for m in mobjects:
                if isinstance(m, manim.Mobject):
                    for x in m.get_family():
                        S["named"][id(x)] = x
                        ALIVE.append(x)""")
rep("""                    if rec["write_first"] is None:
                        rec["write_first"] = S["frame"]""", """                    if rec["write_first"] is None:
                        rec["write_first"] = S["frame"]
                    if not S["inplay"]:
                        S["gap_written"].add(k)""")
# the tracker of a concrete use: animated by some play
rep("""    out.write(json.dumps({"t": "admit", "deciders": DECIDERS,""", """    anim_all = set().union(*S["animated"].values()) if S["animated"] else set()
    tvr_c = [list(x) + [x[2] in anim_all] for x in S["tvr_construct"]]
    for uid, u in S["ups"].items():
        t_ = u.get("tvr")
        ups[uid]["tvr"] = None if t_ is None else list(t_) + [t_[2] in anim_all]
    out.write(json.dumps({"t": "admit", "deciders": DECIDERS, "base_edit": S["base_edit"],""")
rep("""                          "tvr_construct": S["tvr_construct"], "play_frames":""",
    """                          "tvr_construct": tvr_c, "play_frames":""")

# ---- fourth pass: every replace counted (owners' table runs where any play replaces)
rep("""def _replace_w(self, old_mobject, new_mobject):
    try:""", """def _replace_w(self, old_mobject, new_mobject):
    S["replace_calls"] = S.get("replace_calls", 0) + 1
    try:""")
rep(""""owners": owners, "replaces": len(S["replaces"]),""", """"owners": owners, "replaces": len(S["replaces"]),
                          "replace_calls": S.get("replace_calls", 0),""")

# ---- fifth pass: a Scene row's static match is `self.<name>` only (`time.time()` is no read of the scene's time)
rep("""        _method_idiom({"Mobject": manim.Mobject, "Scene": manim.Scene, "Animation": Animation}[_recv], _name, _label)
        STATIC_IDIOMS.append((_label, "attr", _name))""", """        _method_idiom({"Mobject": manim.Mobject, "Scene": manim.Scene, "Animation": Animation}[_recv], _name, _label)
        STATIC_IDIOMS.append((_label, "selfattr" if _recv == "Scene" else "attr", _name))""")
rep("""        STATIC_IDIOMS.append((_label, "store" if _acc == "set" else ("config" if _recv == "config" else "attr"), _name))""",
    """        STATIC_IDIOMS.append((_label, "store" if _acc == "set" else ("config" if _recv == "config" else
                                                                     "selfattr" if _recv == "Scene" else "attr"), _name))""")
rep("""    names, attrs, stores, cfg, anim = set(), set(), set(), set(), set()""",
    """    names, attrs, stores, cfg, anim, selfattrs = set(), set(), set(), set(), set(), set()""")
rep("""            if isinstance(n.value, _ast.Name) and n.value.id == "config":
                cfg.add(n.attr)""", """            if isinstance(n.value, _ast.Name) and n.value.id == "config":
                cfg.add(n.attr)
            if isinstance(n.value, _ast.Name) and n.value.id == "self":
                selfattrs.add(n.attr)""")
rep("""               kind == "animate" and name in anim or kind == "defines" and name in defines)""",
    """               kind == "animate" and name in anim or kind == "defines" and name in defines or
               kind == "selfattr" and name in selfattrs)""")

# ---- sixth pass (after the smoke): Manim's own calls of a method from another method of the same object (a
# constructor's reset_points, Integer.set_value's add) are Manim's; only a subclass's override reaching its base's
# method of the same name is skipped on the way to the author's frame
rep("""def _caller_is_author(obj, depth=2):
    \"\"\"The first frame above, past Manim's own frames on the same object (a subclass's method calling its base's) and
    this instrument's, is the author's.\"\"\"
    f = sys._getframe(depth)
    while f is not None and ((f.f_code.co_filename.startswith(_MANIM_DIR) and f.f_locals.get("self") is obj)
                             or os.path.abspath(f.f_code.co_filename) == _SELF_FILE):""",
"""def _caller_is_author(obj, depth=2, name=None):
    \"\"\"The first frame above, past Manim's own frames of the same method on the same object (a subclass's override
    calling its base's) and this instrument's, is the author's.\"\"\"
    f = sys._getframe(depth)
    while f is not None and ((f.f_code.co_filename.startswith(_MANIM_DIR) and f.f_locals.get("self") is obj
                              and f.f_code.co_name == name)
                             or os.path.abspath(f.f_code.co_filename) == _SELF_FILE):""")
rep("""        if _in_step() is not None and _caller_is_author(self):
            _makes(f"{verb} ({type(self).__name__}.{name})")""", """        if _in_step() is not None and _caller_is_author(self, name=name):
            _makes(f"{verb} ({type(self).__name__}.{name})")""")
rep("""            if _caller_is_author(self):
                _idiom(label)""", """            if _caller_is_author(self, name=name):
                _idiom(label)""")
rep("""def _scene_add_w(self, *mobjects):
    if _in_step() is not None and _caller_is_author(self):""", """def _scene_add_w(self, *mobjects):
    if _in_step() is not None and _caller_is_author(self, name="add"):""")
rep("""    elif not S["inplay"] and _caller_is_author(self):""", """    elif not S["inplay"] and _caller_is_author(self, name="add"):""")
rep("""def _scene_remove_w(self, *mobjects):
    if _in_step() is not None and _caller_is_author(self):""", """def _scene_remove_w(self, *mobjects):
    if _in_step() is not None and _caller_is_author(self, name="remove"):""")

# ---- seventh pass (after smoke 2): the owner's check harness (scene_checks.py, which the driver never runs as a unit)
# is not the scene's code: its calls (`anim.is_remover()` in guard_fades) are no idiom, make nothing, use no value
rep("""def _caller_is_author(obj, depth=2, name=None):""", """def _scene_code(f):
    return f.f_code.co_filename.startswith(WORK_DIRS) and os.path.basename(f.f_code.co_filename) != "scene_checks.py"


def _caller_is_author(obj, depth=2, name=None):""")
rep("""                             or os.path.abspath(f.f_code.co_filename) == _SELF_FILE):
        f = f.f_back
    return f is not None and f.f_code.co_filename.startswith(WORK_DIRS)


def _ctor_caller_is_author""", """                             or os.path.abspath(f.f_code.co_filename) == _SELF_FILE):
        f = f.f_back
    return f is not None and _scene_code(f)


def _ctor_caller_is_author""")
rep("""                             or os.path.abspath(f.f_code.co_filename) == _SELF_FILE):
        f = f.f_back
    return f is not None and f.f_code.co_filename.startswith(WORK_DIRS)


def _in_step""", """                             or os.path.abspath(f.f_code.co_filename) == _SELF_FILE):
        f = f.f_back
    return f is not None and _scene_code(f)


def _in_step""")
rep("""        if sys._getframe(1).f_code.co_filename.startswith(WORK_DIRS):
            _idiom(label)""", """        if _scene_code(sys._getframe(1)):
            _idiom(label)""")
rep("""    if name in _ANIMATE_ROWS and sys._getframe(1).f_code.co_filename.startswith(WORK_DIRS):""",
    """    if name in _ANIMATE_ROWS and _scene_code(sys._getframe(1)):""")
rep("""        f = sys._getframe(2)
        if f.f_code.co_filename.startswith(WORK_DIRS):
            rec = _in_step()""", """        f = sys._getframe(2)
        if _scene_code(f):
            rec = _in_step()""")
open("admit.py", "w").write(src)
print("ok", len(src))
