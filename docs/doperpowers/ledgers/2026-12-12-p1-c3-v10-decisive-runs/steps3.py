"""What an updater's step keeps and reads, frame by frame, in the pinned release's full loop (V10's census,
2026-12-11, for the step run at build). Run by drive.py under the pinned release's venv (`tests/parity/README.md`:
Manim CE 0.20.1), on the owner's reference set at ~/.local/share/palladion-manim-ref/ (never copied into the
repository), each unit in the owner-set driver's sandbox (`tests/parity/registration/owner_set.py`).

    python -I steps.py WORK MEDIA MODULE OUT full [SCENE ...]

Every frame at 30 fps through `Scene.play_internal` and `update_to_time`, the raster stubbed and the renderer's
clock counting every frame. `Mobject.update` is the release's own loop with each updater call wrapped:
- state: every ndarray, number and list of numbers reachable from the updater (its closure, the module globals its
  code names, its defaults, a bound method's `__self__`, up to three levels into containers and author objects,
  and the author attributes of the mobjects among them), hashed before and after the call, each labelled by where it
  lives and by kind (`array`, `number`, `list`);
- reads: the mobjects whose attributes the call reads (`Mobject.__getattribute__` patched only for the call), and
  whether any of them changed between two calls of the updater by something else: an animation of the play, another
  updater, or the scene's body between plays;
- writes: the read mobjects whose points, colours, opacities or widths the call changed;
- whether the call adds or removes mobjects (`Scene.add/remove`, `Mobject.add/remove`);
- idle frames: on each frame the updater is called, whether the drawn state of its object's family and of every object
  it has written equals the previous frame's;
- a property it writes that an animation also writes (fingerprints of the animated families before the play's
  interpolate and before the scene's updaters, less what updaters wrote), with the animation's class;
- its calls on a play's copy (made while an animation's `update_mobjects` runs), with where the state it changed
  lives (argument or bound self, against closure or global).
One `updater` line per updater of a scene (aggregated over its calls), one `scene` line per scene.

steps2 (the bake pass, C3/V5 2026-12-12) adds, per updater: the frames it is called, attached (in its holder's
updaters with the holder in the scene's drawn family) and suspended; each animation entry that writes a property the
step writes on the same member (play, leaf class, frames, the leaf's relative arguments as raw data, and how the
animated mobject stands to the written member and to the holder); and drawn-family changes made by a call (the
scene's drawn family or the holder's family), apart from add/remove calls that change neither.

steps3 (V5's decisive pass, fields revision 2, `decisive-fields.md`): one `bake` line per baked updater (BAKE_FILE's
keys for this scene, or every author updater when BAKE_FILE is unset) holding raw facts: its windows and suspended
frames; the Mobject methods it calls from author code per object, and its writes per call; for each animation
instance that changes an object it writes, the animation's arguments, its frames, the timing against the windows,
the calls during it, the frames after it up to the first call that writes the object, and the overwrite probe at
that call (nine perturbations, each replayed alone in a forked child); the updaters whose writes it reads and
whether they read a baked write; drawn-family changes with the peak of objects added; and its box reads with the
written and interpolated sets at each."""
import collections as C, hashlib, importlib.util, inspect, json, os, pathlib, socket, subprocess, sys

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
S = {}
PROPS = ("points", "fill_rgbas", "stroke_rgbas", "stroke_width", "background_stroke_rgbas", "fill_color", "stroke_color",
         "fill_opacity", "stroke_opacity", "color")
BASE_ATTRS = set()
for _f in (manim.Mobject, manim.VMobject, manim.VGroup, manim.Dot, manim.ValueTracker, manim.Line, manim.Circle,
           manim.Square, manim.Arrow, manim.DecimalNumber):
    try:
        BASE_ATTRS |= set(vars(_f()))
    except Exception:
        pass
BASE_ATTRS |= {"target", "saved_state", "updaters", "points", "submobjects", "name"}


def reset(name):
    S.clear()
    S.update(name=name, play=-1, plays=0, frame=-1, inplay=False, seq=0, cur=None, ups={}, lastwrite={}, anim=set(),
             reading=None, structural=None, animwrites={}, oncopy=None, anims=[], pre=None, seq_at_frame=0,
             entries={}, famcache=None, scene=None, labels={}, bakedwritten={}, interp={}, leafinfo={},
             lastreads={}, animleaf=set(), parents=None, bake_keys=bake_keys_for(name), ended=[], animfam={},
             famintern={}, in_begin=False, cap=None, tfam={},
             rt_sources={})


BAKE_FILE = os.environ.get("BAKE_FILE")
BAKE_VIDEO = os.environ.get("BAKE_VIDEO", "")
_BAKE = None


def bake_keys_for(scene):
    """The baked keys V5 lists for this scene (None: every author updater is taken as baked)."""
    global _BAKE
    if not BAKE_FILE:
        return None
    if _BAKE is None:
        doc = json.load(open(BAKE_FILE))
        _BAKE = {}
        for rows in doc["groups"].values():
            for r in rows:
                _BAKE[(r["video"], r["unit"], r["scene"])] = set(r["baked"]) | set(r.get("unnamed_steps") or [])
    return _BAKE.get((BAKE_VIDEO, MODULE, scene), set())


def label(obj):
    """A per-scene label for an object, kept by reference so an id is not reused while labelled."""
    k = id(obj)
    e = S["labels"].get(k)
    if e is None:
        e = S["labels"][k] = (f"{type(obj).__name__}#{len(S['labels'])}", obj)
    return e[0]


def owner_line():
    f, line = sys._getframe(1), None
    while f is not None:
        fn = os.path.realpath(f.f_code.co_filename)
        if fn.startswith(WORKP):
            line = f"{os.path.relpath(fn, WORKP)}:{f.f_lineno}"
        f = f.f_back
    return line


def author(obj):
    mod = getattr(type(obj), "__module__", "") or ""
    m = sys.modules.get(mod)
    fn = getattr(m, "__file__", "") or ""
    return bool(fn) and os.path.realpath(fn).startswith(WORKP)


def leaf(v):
    """(kind, digest) for a value kept as state, or None."""
    if isinstance(v, np.ndarray):
        if v.dtype == object:
            return None
        return ("array", hashlib.blake2b(np.ascontiguousarray(v).tobytes() + str(v.shape).encode(), digest_size=8).hexdigest(),
                list(v.shape), str(v.dtype))
    if isinstance(v, (bool, int, float, np.integer, np.floating)) and not isinstance(v, type):
        return ("number", repr(float(v)), [], type(v).__name__)
    if isinstance(v, (list, tuple)) and v and len(v) <= 100000 and all(
            isinstance(x, (int, float, np.integer, np.floating)) and not isinstance(x, bool) for x in v):
        return ("list", hashlib.blake2b(repr([float(x) for x in v]).encode(), digest_size=8).hexdigest(), [len(v)], "list")
    return None


def roots(fn, mob):
    """(label, value) of everything the updater can reach directly."""
    out_ = []
    f = getattr(fn, "__func__", fn)
    code = getattr(f, "__code__", None)
    if getattr(fn, "__self__", None) is not None:
        out_.append(("self", fn.__self__))
    if code is not None:
        for name, cell in zip(code.co_freevars, getattr(f, "__closure__", None) or ()):
            try:
                out_.append((f"closure:{name}", cell.cell_contents))
            except ValueError:
                pass
        g = getattr(f, "__globals__", {})
        for name in code.co_names:
            if name in g and not isinstance(g[name], (type(sys), type)) and not callable(g[name]):
                out_.append((f"global:{name}", g[name]))
        for i, dv in enumerate(getattr(f, "__defaults__", None) or ()):
            out_.append((f"default:{i}", dv))
    out_.append(("arg", mob))
    return out_


def walk_state(fn, mob):
    """label -> (kind, digest, shape, dtype), and the mobjects reached (for writes)."""
    state, mobs, seen = {}, {}, set()

    def visit(label, v, depth):
        if id(v) in seen and not isinstance(v, (int, float, bool)):
            return
        if isinstance(v, manim.Scene):
            return
        lf = leaf(v)
        if lf is not None:
            state[label] = lf
            return
        seen.add(id(v))
        if isinstance(v, manim.Mobject):
            mobs[id(v)] = v
            if depth <= 2:
                for k, x in vars(v).items():
                    if k not in BASE_ATTRS and not k.startswith("__"):
                        visit(f"{label}.{k}", x, depth + 1)
            return
        if depth > 3:
            return
        if isinstance(v, dict):
            for k, x in list(v.items())[:2000]:
                visit(f"{label}[{k!r}]"[:120], x, depth + 1)
        elif isinstance(v, (list, tuple, set)):
            items = list(v)[:2000]
            if items and all(isinstance(x, manim.Mobject) for x in items):
                for x in items:
                    mobs[id(x)] = x
                return
            for i, x in enumerate(items):
                visit(f"{label}[{i}]", x, depth + 1)
        elif author(v) and hasattr(v, "__dict__"):
            for k, x in vars(v).items():
                visit(f"{label}.{k}", x, depth + 1)

    for label, v in roots(fn, mob):
        visit(label, v, 0)
    return state, mobs


def fingerprint(m):
    vals = []
    for p in ("points", "fill_rgbas", "stroke_rgbas", "stroke_width", "background_stroke_rgbas"):
        x = m.__dict__.get(p)
        if isinstance(x, np.ndarray):
            vals.append((p, hashlib.blake2b(np.ascontiguousarray(x).tobytes(), digest_size=8).hexdigest()))
        elif x is not None:
            vals.append((p, repr(x)))
    for p in ("fill_color", "stroke_color", "fill_opacity", "stroke_opacity", "color"):
        if p in m.__dict__:
            vals.append((p, repr(m.__dict__[p])))
    return dict(vals)


def fam_fp(m):
    return tuple(tuple(sorted(fingerprint(x).items())) for x in m.get_family())


def ident(u):
    return f"{u['qualname']} @ {u['line']} on {u['mob']}"


def changed_props(a, b):
    return sorted({k for k in set(a) | set(b) if a.get(k) != b.get(k)})


def info(fn):
    f = getattr(fn, "__func__", fn)
    code = getattr(f, "__code__", None)
    if code is None:
        return {"qualname": getattr(fn, "__qualname__", type(fn).__name__), "line": None, "author": False}
    fn_path = os.path.realpath(code.co_filename)
    return {"qualname": f.__qualname__, "line": f"{os.path.relpath(fn_path, WORKP)}:{code.co_firstlineno}"
            if fn_path.startswith(WORKP) else f"manim:{f.__qualname__}", "author": fn_path.startswith(WORKP)}


_getattribute = object.__getattribute__


def reading(self, name):
    r = S.get("reading")
    if r is not None and name in PROPS:
        r[id(self)] = self
        cap = S.get("cap")
        if cap is not None and name in DATA and is_author_code(sys._getframe(1).f_code):
            cap["direct"][id(self)] = self
    return _getattribute(self, name)


DATA = {"points", "fill_rgbas", "stroke_rgbas", "background_stroke_rgbas"}
MANIM_DIR = os.path.dirname(os.path.realpath(manim.__file__)) + os.sep
_AUTHOR_CODE, _RELEASE_CODE = {}, {}
BOX = {"get_center", "get_left", "get_right", "get_top", "get_bottom", "get_corner", "get_edge_center",
       "get_critical_point", "get_x", "get_y", "get_z", "width", "height", "length_over_dim", "get_boundary_point"}
REF = {"next_to": "mobject_or_point", "align_to": "mobject_or_point", "move_to": "point_or_mobject"}


def is_author_code(code):
    v = _AUTHOR_CODE.get(code)
    if v is None:
        v = _AUTHOR_CODE[code] = os.path.realpath(code.co_filename).startswith(WORKP)
    return v


def release_name(code):
    """The method name when `code` is the release's own (or this instrument's stand-in for one), else None."""
    v = _RELEASE_CODE.get(code, 0)
    if v == 0:
        v = _RELEASE_CODE[code] = code.co_name if os.path.realpath(code.co_filename).startswith(MANIM_DIR) else None
    return v


def capture_profile(frame, event, arg):
    """Field 2 and 6: the release's Mobject methods called from author code, outermost only (nothing is recorded
    while a recorded method runs), with box reads and box references among them."""
    cap = S.get("cap")
    if cap is None:
        return
    if event == "return":
        act = cap["active"]
        if act and act[-1] is frame:
            act.pop()
        return
    if event != "call" or cap["active"]:
        return
    code = frame.f_code
    name = release_name(code)
    if name is None or code.co_argcount == 0:
        return
    back = frame.f_back
    if back is None or not is_author_code(back.f_code):
        return
    loc = frame.f_locals
    if name == 1:
        name = str(loc.get("kind", "structural")).split(".")[-1]
    me = loc.get(code.co_varnames[0])
    if not isinstance(me, manim.Mobject):
        return
    if name in ("width", "height") and code.co_argcount > 1:
        name += "="
    cap["active"].append(frame)
    cap["verbs"].add((id(me), name))
    cap["objs"][id(me)] = me
    if name in BOX:
        cap["boxes"].append((me, name))
    elif name in REF:
        ref = loc.get(REF[name])
        if isinstance(ref, manim.Mobject):
            cap["boxes"].append((ref, name))


def capture_setattr(self, name, value):
    cap = S.get("cap")
    if cap is not None and not cap["active"] and is_author_code(sys._getframe(1).f_code):
        cap["setattr"].add((id(self), name))
        cap["objs"][id(self)] = self
    object.__setattr__(self, name, value)


def call(updater, mob, dt, timed):
    key = (id(updater), id(mob))
    u = S["ups"].get(key)
    if u is None:
        u = S["ups"][key] = dict(info(updater), mob=type(mob).__name__, calls=0, first_frame=S["frame"], attach=None,
                                 arrays={}, ext={}, ext_by={}, body_edits={}, writes={}, struct={}, keep=(updater, mob),
                                 prev_reads={}, prev_state=None, prev_seq=-1, prev_play=None, writers={},
                                 read_from={}, relation={}, attached=0, idle=0, last_draw=None,
                                 wobj={}, wrefs={}, robj=set(), copy_calls={}, copy_state={},
                                 called_frames=[], attached_frames=[], suspended_frames=[], drawn={},
                                 win=-1, win_calls=0, prev_tests=[], win_first_done=False,
                                 callrec=[], verbs={}, setattrs={}, unverbed={}, boxes={}, follows={}, resolved={},
                                 probes={}, fam_first=None, fam_peak=0, fam_changes=0, holder_size_changes=0,
                                 written_ever=set(), forks=0, last_pos_seq=-1, ref_written=None, ref_mismatch=0,
                                 fam_before_call=None, treads={})
        k2 = f"{u['qualname']}@{u['line']}"
        # an updater met first on a play's copy (the animation's starting or target copy) is not the scene's own
        u["baked"] = bool(u["author"]) and not S.get("oncopy") and (S["bake_keys"] is None or k2 in S["bake_keys"])
        u["last_uncalled"] = S["frame"] - 1
    state0, mobs = walk_state(updater, mob)
    # what changed since this updater's last call, by someone else
    if u["prev_state"] is not None:
        if u["prev_play"] == (S["play"], S["inplay"]) and any(
                u["prev_state"].get(label) not in (None, v) for label, v in state0.items()):
            u["ext_by"]["state, by another updater or the play"] = u["ext_by"].get("state, by another updater or the play", 0) + 1
        for oid, (m, fp) in u["prev_reads"].items():
            if fam_fp(m) == fp:
                continue
            fam_ids = [id(x) for x in m.get_family()]
            hits = [(fid, S["lastwrite"][fid]) for fid in fam_ids
                    if fid in S["lastwrite"] and S["lastwrite"][fid][1] > u["prev_seq"] and S["lastwrite"][fid][0] != key]
            if hits:
                by = "updater"
                for fid, ws in hits[:1]:
                    w = S["ups"].get(ws[0])
                    who = ident(w) if w else "?"
                    rel = "same object" if fid == oid else "holds the written object"
                    u["writers"][who + " | " + rel] = u["writers"].get(who + " | " + rel, 0) + 1
                    u["relation"][rel] = u["relation"].get(rel, 0) + 1
            elif any(x in S["anim"] for x in fam_ids) and S["inplay"]:
                by = "animation"
            elif u["prev_play"] != (S["play"], S["inplay"]):
                by = "body"
            else:
                by = "other"
            u["ext_by"][by] = u["ext_by"].get(by, 0) + 1
            u["ext"][type(m).__name__] = u["ext"].get(type(m).__name__, 0) + 1
    fam = {}
    for m in mobs.values():
        for x in m.get_family():
            fam[id(x)] = x
    before = {oid: fingerprint(m) for oid, m in fam.items()}
    # field 3: the previous-value test, at calls 1, 2, 4, 8, ... of each called window (forked twins; sampled)
    if u["called_frames"] and u["called_frames"][-1] == S["frame"] - 1:
        u["win_calls"] += 1
    elif not (u["called_frames"] and u["called_frames"][-1] == S["frame"]):
        u["win"] += 1
        u["win_calls"] = 1
        u["win_first_done"] = False
    n = u["win_calls"]
    # tested at the window's first call that writes anything, then at calls 2, 4, 8, ... (the one nearest the window's
    # middle is picked offline); a call that writes nothing has nothing to test
    if u["called_frames"] and u["called_frames"][-1] < S["frame"] - 1:
        u["last_uncalled"] = S["frame"] - 1
    if u["baked"] and PREV_TEST:
        try:
            probe_pending(u, updater, mob, dt, timed, fam, before)
        except Exception as e:  # noqa: BLE001
            u["probes"].setdefault("errors", []).append(f"{S['frame']}: {type(e).__name__}: {str(e)[:100]}")
    if u["baked"] and u["fam_first"] is None:
        u["fam_first"] = scene_family()
    S["reading"] = {}
    S["structural"] = []
    lw_before = dict(S["lastwrite"])
    hsig0 = tuple(id(x) for x in mob.get_family())
    if u["baked"]:
        S["famcache"] = None
    fam_before = scene_family()
    u["fam_before_call"] = fam_before
    manim.Mobject.__getattribute__ = reading
    cap = None
    if u["baked"]:
        cap = {"verbs": set(), "setattr": set(), "dt": dt, "u": u, "active": [], "objs": {}, "boxes": [],
               "direct": {}}
        S["cap"] = cap
        manim.Mobject.__setattr__ = capture_setattr
        sys.setprofile(capture_profile)
    try:
        if timed:
            updater(mob, dt)
        else:
            updater(mob)
    finally:
        if cap is not None:
            sys.setprofile(None)
            del manim.Mobject.__setattr__
            S["cap"] = None
        del manim.Mobject.__getattribute__
        reads, struct = S["reading"], S["structural"]
        S["reading"] = S["structural"] = None
    S["seq"] += 1
    hsig1 = tuple(id(x) for x in mob.get_family())
    if struct or hsig1 != hsig0:
        S["famcache"] = None
        fam_after = scene_family()
        kinds = []
        if fam_after != fam_before:
            kinds.append("scene drawn family")
        if hsig1 != hsig0:
            kinds.append("holder family")
        k3 = " + ".join(kinds) if kinds else "add/remove only, no drawn change"
        u["drawn"][k3] = u["drawn"].get(k3, 0) + 1
    if not u["called_frames"] or u["called_frames"][-1] != S["frame"]:
        u["called_frames"].append(S["frame"])
    state1, mobs1 = walk_state(updater, mob)
    for label, v in state1.items():
        if state0.get(label) != v:
            a = u["arrays"].setdefault(label, {"kind": v[0], "shape": v[2], "dtype": v[3], "frames": []})
            if not a["frames"] or a["frames"][-1] != S["frame"]:
                a["frames"].append(S["frame"])
    written = 0
    for oid, m in {**reads, **mobs1}.items():
        if oid in before:
            ch = changed_props(before[oid], fingerprint(m))
            if ch:
                written += 1
                S["lastwrite"][oid] = (key, S["seq"])
                u["wrefs"][oid] = m
                wp = u["wobj"].setdefault(oid, set())
                wp.update(ch)
                for p in ch:
                    k2 = f"{type(m).__name__}.{p}"
                    u["writes"][k2] = u["writes"].get(k2, 0) + 1
    if u["baked"]:
        after_baked_call(u, key, dt, reads, lw_before, {oid for oid, m in {**reads, **mobs1}.items()
                                                         if oid in before and changed_props(before[oid], fingerprint(m))},
                         {**reads, **mobs1}, cap, hsig0, hsig1)
    for s in struct:
        u["struct"][s] = u["struct"].get(s, 0) + 1
    u["calls"] += 1
    u["called_frame"] = S["frame"]
    u["prev_state"] = state1
    u["robj"].update(reads)
    if S.get("oncopy"):
        cls = S["oncopy"]
        u["copy_calls"][cls] = u["copy_calls"].get(cls, 0) + 1
        for label, v in state1.items():
            if state0.get(label) != v:
                root = label.split(":")[0].split(".")[0].split("[")[0]
                where = "argument or bound self" if root in ("arg", "self") else "closure or global"
                u["copy_state"][where] = u["copy_state"].get(where, 0) + 1
    for oid in reads:
        ws = lw_before.get(oid)
        src = "never written by an updater" if ws is None else "the step's own earlier write" if ws[0] == key else \
            ident(S["ups"][ws[0]]) if ws[0] in S["ups"] else "?"
        u["read_from"][src] = u["read_from"].get(src, 0) + 1
    u["prev_reads"] = {oid: (m, fam_fp(m)) for oid, m in reads.items()}
    u["lastcall_reads"] = reads
    if S["tfam"] or S["rt_sources"]:
        seen = set()
        for oid in reads:
            for k_ in S["tfam"].get(oid, ()):
                seen.add(k_ + ("during",))
            if oid in S["rt_sources"]:
                seen.add(S["rt_sources"][oid][1] + ("after",))
        for k_ in seen:
            fl = u["treads"].setdefault(k_, [])
            if not fl or fl[-1] != S["frame"]:
                fl.append(S["frame"])
    u["prev_seq"] = S["seq"]
    u["prev_play"] = (S["play"], S["inplay"])


def after_baked_call(u, key, dt, reads, lw_before, written, objs, cap, hsig0, hsig1):
    """Per-call records of a baked updater: verbs, writes, family change, box reads, and whose writes it read."""
    lab = lambda oid: label(cap["objs"][oid] if oid in cap["objs"] else objs.get(oid))  # noqa: E731
    cover = set()
    for oid in {o for o, _ in cap["verbs"]} | {o for o, _ in cap["setattr"]}:
        m = cap["objs"][oid]
        cover |= {id(x) for x in m.get_family()} if isinstance(m, manim.Mobject) else {oid}
    for oid in written:
        u["written_ever"].add(oid)
        u["wrefs"][oid] = objs[oid]
        S["bakedwritten"][oid] = objs[oid]
    rec = {"seq": S["seq"], "frame": S["frame"], "dt": float(dt),
           "verbs": tuple(sorted((lab(o), n) for o, n in cap["verbs"])),
           "setattr": tuple(sorted((lab(o), n) for o, n in cap["setattr"])),
           "writes": tuple(sorted(label(objs[o]) for o in written)), "wids": frozenset(written),
           "uncovered": tuple(sorted(label(objs[o]) for o in written if o not in cover)),
           "direct": tuple(sorted(label(m) for m in cap["direct"].values()))}
    u["callrec"].append(rec)
    if dt > 0:
        u["last_pos_seq"] = S["seq"]
    # field 5
    S["famcache"] = None
    fam_after = scene_family()
    if u["ref_written"] is not None:
        u["ref_mismatch"] += set(written) != u["ref_written"]
        u["ref_written"] = None
    if fam_after != u["fam_before_call"]:
        u["fam_changes"] += 1
    u["fam_peak"] = max(u["fam_peak"], len(fam_after - u["fam_first"]))
    if len(hsig1) != len(hsig0):
        u["holder_size_changes"] += 1
    # field 6
    if cap["boxes"]:
        par = parents()
        for c, meth in cap["boxes"]:
            fam = c.get_family()
            fids = frozenset(id(x) for x in fam)
            fids = S["famintern"].setdefault(fids, fids)
            anc, todo = {}, [id(c)]
            while todo:
                for p_ in par.get(todo.pop(), ()):
                    if id(p_) not in anc:
                        anc[id(p_)] = p_
                        todo.append(id(p_))
            af = S["animfam"]
            k = (label(c), meth, tuple(sorted(label(x) for x in fam if id(x) in S["bakedwritten"])),
                 tuple(sorted(label(x) for x in fam if id(x) in af)),
                 tuple(sorted(label(m) for i, m in anc.items() if i in af)))
            bf = u["boxes"].setdefault(k, {"frames": [], "fids": fids})["frames"]
            if not bf or bf[-1] != S["frame"]:
                bf.append(S["frame"])
            u["boxes"][k]["fids"] = fids
    # field 4
    for oid in reads:
        ws = lw_before.get(oid)
        if ws is None or ws[0] == key or ws[0] not in S["ups"]:
            continue
        w = S["ups"][ws[0]]
        f = u["follows"].setdefault(ws[0], {"frames": [], "reads": {}})
        if not f["frames"] or f["frames"][-1] != S["frame"]:
            f["frames"].append(S["frame"])
        f["reads"].update(w.get("lastcall_reads") or {})


def parents():
    """child id -> [parents] over the scene's drawn tree, once per frame (or after a family change)."""
    c = S.get("parents")
    if c is not None and c[0] == S["frame"] and c[1] is S["famcache"]:
        return c[2]
    par, seen = {}, set()
    sc = S.get("scene")
    todo = list(sc.mobjects) if sc is not None else []
    while todo:
        m = todo.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        for sm in m.submobjects:
            par.setdefault(id(sm), []).append(m)
            todo.append(sm)
    S["parents"] = (S["frame"], S["famcache"], par)
    return par


PROBE_CAP = int(os.environ.get("PROBE_CAP", "800"))  # forks per updater per scene
PROBE_OBJS = int(os.environ.get("PROBE_OBJS", "32"))  # objects probed per animation instance
AXES = {"x": 0, "y": 1, "z": 2}


def _first_with(o, attr):
    for x in o.get_family():
        v = x.__dict__.get(attr)
        if isinstance(v, np.ndarray) and v.size:
            return x, v
    return None, None


def _angle(o):
    for x in o.get_family():
        pts = x.__dict__.get("points")
        if isinstance(pts, np.ndarray) and len(pts) >= 2:
            d = pts - pts[0]
            nz = np.flatnonzero(np.any(d[:, :2] != 0, axis=1))
            if nz.size:
                v = d[nz[0]]
                return float(np.arctan2(v[1], v[0]))
    return None


def measure(o):
    c = o.get_center()
    _, f = _first_with(o, "fill_rgbas")
    _, st = _first_with(o, "stroke_rgbas")
    return {"x": float(c[0]), "y": float(c[1]), "z": float(c[2]), "scale": float(o.width), "angle": _angle(o),
            "fill_color": None if f is None else [float(v) for v in f[0][:3]],
            "stroke_color": None if st is None else [float(v) for v in st[0][:3]],
            "fill_opacity": None if f is None else float(f[0][3]),
            "stroke_opacity": None if st is None else float(st[0][3])}


def perturb(o, kind):
    """Applies one perturbation to `o`; returns the expected change of the measured quantity, or None when it
    cannot be applied (the quantity is absent)."""
    if kind in AXES:
        v = np.zeros(3); v[AXES[kind]] = 1e-3
        o.shift(v)
        return 1e-3
    if kind == "scale":
        o.scale(1 + 1e-3)
        return "x1.001"
    if kind == "angle":
        if _angle(o) is None:
            return None
        o.rotate(1e-3, about_point=o.get_center())
        return 1e-3
    attr = "fill_rgbas" if kind.startswith("fill") else "stroke_rgbas"
    first, v0 = _first_with(o, attr)
    if first is None:
        return None
    exp = None
    for x in o.get_family():
        v = x.__dict__.get(attr)
        if not (isinstance(v, np.ndarray) and v.size):
            continue
        v = v.astype(float).copy()
        if kind.endswith("color"):
            d = np.where(v[:, :3] <= 254 / 255, 1 / 255, -1 / 255)
            v[:, :3] += d
        else:
            d = np.where(v[:, 3] <= 1 - 1e-3, 1e-3, -1e-3)
            v[:, 3] += d
        if x is first:
            exp = [float(t) for t in d[0]] if kind.endswith("color") else float(d[0])
        x.__dict__[attr] = v
    return exp


KINDS = ("x", "y", "z", "scale", "angle", "fill_color", "stroke_color", "fill_opacity", "stroke_opacity")


def classify(kind, i, ii, exp):
    if i is None or ii is None or exp is None:
        return ["not measured", i, ii, exp]
    a, b = np.atleast_1d(np.asarray(i, float)), np.atleast_1d(np.asarray(ii, float))
    tol = 1e-12 * max(1.0, float(np.max(np.abs(a))), float(np.max(np.abs(b))))
    d = b - a
    if kind == "angle":
        d = (d + np.pi) % (2 * np.pi) - np.pi
    if np.all(np.abs(d) <= tol):
        return ["overwrite", i, ii, exp]
    e = a * 1e-3 if exp == "x1.001" else np.atleast_1d(np.asarray(exp, float))
    if np.all(np.abs(d - e) <= tol):
        return ["carry", i, ii, exp]
    return ["other", i, ii, exp]


def probe_pending(u, updater, mob, dt, timed, fam, before):
    """Field 3's overwrite probe. A call is the probe call of (A, O) when A's last interpolation ran before it, no
    call of this updater with dt > 0 ran in between, every frame after A's last one up to it had a call, and it
    writes O;
    whether it writes O is read from a reference twin first, then one twin per perturbation replays the call."""
    f = S["frame"]
    cands = {}
    for rec in S["ended"]:
        if rec["last_seq"] is None or rec["a1"] is None or rec["last_seq"] <= u["last_pos_seq"] \
                or u["last_uncalled"] > rec["a1"]:
            continue
        n = 0
        for oid in rec["changed"]:
            if oid in fam and (rec["id"], oid) not in u["probes"]:
                cands.setdefault(oid, []).append(rec)
    if not cands:
        return
    if u["forks"] >= PROBE_CAP:
        for oid, recs in cands.items():
            for rec in recs:
                u["probes"][(rec["id"], oid)] = {"overwrite": "not recorded", "why": "fork cap reached"}
        return
    objs = {oid: fam[oid] for oid in cands}

    def run():
        updater(mob, dt) if timed else updater(mob)

    def ref():  # the steps pass's own write test, as the real call runs it
        S["reading"] = {}
        manim.Mobject.__getattribute__ = reading
        try:
            run()
        finally:
            del manim.Mobject.__getattribute__
        _, mobs1 = walk_state(updater, mob)
        return {"written": [oid for oid, m in {**S["reading"], **mobs1}.items()
                            if oid in before and changed_props(before[oid], fingerprint(m))],
                "meas": {oid: measure(o) for oid, o in objs.items()}}

    R = _in_child(ref)
    u["forks"] += 1
    if R[0] != "ok":
        for oid, recs in cands.items():
            for rec in recs:
                u["probes"][(rec["id"], oid)] = {"overwrite": "not recorded", "why": f"reference twin: {R[0]} {R[1]}"}
        return
    u["ref_written"] = set(R[1]["written"])
    call_i = len(u["callrec"])
    per_rec = {}
    for oid in R[1]["written"]:
        if oid not in cands:
            continue
        recs = cands[oid]
        ok = [r for r in recs if per_rec.get(r["id"], 0) < PROBE_OBJS]
        for r in recs:
            if r not in ok:
                u["probes"][(r["id"], oid)] = {"overwrite": "not recorded", "why": f"more than {PROBE_OBJS} objects"}
        if not ok:
            continue
        for r in ok:
            per_rec[r["id"]] = per_rec.get(r["id"], 0) + 1
        i_meas = R[1]["meas"][oid]
        res = {}
        for kind in KINDS:
            def pert(kind=kind, o=objs[oid]):
                exp = perturb(o, kind)
                if exp is None:
                    return None
                run()
                return exp, measure(o)[kind]
            Q = _in_child(pert)
            u["forks"] += 1
            if Q[0] != "ok":
                res[kind] = [Q[0], str(Q[1])]
            elif Q[1] is None:
                res[kind] = ["not applicable"]
            else:
                res[kind] = classify(kind, i_meas[kind], Q[1][1], Q[1][0])
        entry = {"call": call_i, "frame": f, "dt": float(dt), "overwrite": res}
        for r in ok:
            u["probes"][(r["id"], oid)] = entry


PREV_TEST = os.environ.get("PREV_TEST", "1") == "1"
PREV_LIMIT = float(os.environ.get("PREV_LIMIT", "60"))
import pickle, select, signal, time  # noqa: E402,E401


def _in_child(fn):
    """fn() in a forked child; its pickled result, or ("timeout"|"raise"|"died", why). The deadline counts only time
    this process was awake, so a freeze of the process group is never read as a hang."""
    r, w = os.pipe()
    pid = os.fork()
    if pid == 0:
        try:
            os.close(r)
            try:
                data = pickle.dumps(("ok", fn()))
            except BaseException as e:  # noqa: BLE001
                data = pickle.dumps(("raise", type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:120]))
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
        elif awake > PREV_LIMIT:
            os.kill(pid, signal.SIGKILL)
            os.waitpid(pid, 0)
            os.close(r)
            return ("timeout", round(awake, 1))
    os.waitpid(pid, 0)
    os.close(r)
    return pickle.loads(b"".join(buf)) if buf else ("died", "no result")


def _perturb(m, prop):
    """Changes one property of one member a little and unevenly (so a translation-invariant write still sees it);
    False when the property cannot be perturbed."""
    v = m.__dict__.get(prop)
    if prop == "points":
        if not isinstance(v, np.ndarray) or not v.size:
            return False
        m.__dict__[prop] = v + (np.arange(v.size, dtype=float).reshape(v.shape) % 7 + 1) * 1e-4
        return True
    if prop in ("fill_rgbas", "stroke_rgbas", "background_stroke_rgbas"):
        if not isinstance(v, np.ndarray) or not v.size:
            return False
        x = v.astype(float).copy()
        x = np.where(x > 0.5, x - 0.01, x + 0.01)
        m.__dict__[prop] = x
        return True
    if prop in ("stroke_width", "fill_opacity", "stroke_opacity"):
        if isinstance(v, np.ndarray):
            m.__dict__[prop] = v + 0.01
            return True
        if isinstance(v, (int, float)) and not isinstance(v, bool):
            m.__dict__[prop] = float(v) + 0.01
            return True
    return False


def prev_test(updater, mob, dt, timed, fam, before, win, n):
    """Does the call's write of each (member, property) depend on that pair's value before the call? A reference
    twin runs the call as is and reports what it wrote; one twin per written pair runs it with that pair perturbed."""
    def run():
        updater(mob, dt) if timed else updater(mob)

    def ref():
        run()
        return {f"{oid}|{p}": fingerprint(m).get(p) for oid, m in fam.items()
                for p in changed_props(before[oid], fingerprint(m))}

    R = _in_child(ref)
    if R[0] != "ok":
        return {"win": win, "call": n, "outcome": R[0], "why": R[1]}
    res = {}
    for k, val in R[1].items():
        oid, p = k.split("|")
        m = fam[int(oid)]

        def pert(m=m, p=p):
            if not _perturb(m, p):
                return "not perturbed"
            run()
            return fingerprint(m).get(p)

        Q = _in_child(pert)
        key = f"{type(m).__name__}.{p}"
        if Q[0] != "ok":
            res[key] = Q[0]
        elif Q[1] == "not perturbed":
            res[key] = "not perturbed"
        else:
            res[key] = "depends" if Q[1] != val else "does not depend"
    return {"win": win, "call": n, "outcome": "ok", "pairs": res}


def scene_family():
    """Ids of the scene's drawn family (every member of every mobject on its list), cached until a call changes it."""
    if S["famcache"] is None:
        sc = S.get("scene")
        S["famcache"] = frozenset(id(x) for t in (sc.mobjects if sc is not None else []) for x in t.get_family())
    return S["famcache"]


def leaves_of(anims):
    for a in anims:
        subs = getattr(a, "animations", None)
        if isinstance(a, manim.AnimationGroup) and subs:
            yield from leaves_of(subs)
        else:
            yield a


def relative_raw(a):
    """A leaf's arguments that can make it relative, as raw data: a fade's shift, target point and scale; an
    .animate's method names with their argument counts."""
    r = {}
    if hasattr(a, "shift_vector"):
        sv = np.asarray(a.shift_vector, dtype=float)
        r["fade"] = {"shift": bool(np.any(sv != 0)), "point_target": bool(getattr(a, "point_target", False)),
                     "scale": float(getattr(a, "scale_factor", 1))}
    if getattr(a, "methods", None):
        r["methods"] = [[getattr(m.method, "__name__", "?"), len(m.args), sorted(m.kwargs)] for m in a.methods]
    elif callable(getattr(a, "method", None)):  # ApplyMethod
        r["methods"] = [[getattr(a.method, "__name__", "?"), len(getattr(a, "method_args", []) or []), []]]
    return r


def update(self, dt=0, recursive=True):
    if not self.updating_suspended:
        for updater in self.updaters:
            timed = "dt" in inspect.signature(updater).parameters
            if S.get("cur") is None:
                S["cur"] = True
                try:
                    call(updater, self, dt, timed)
                finally:
                    S["cur"] = None
            elif timed:
                updater(self, dt)
            else:
                updater(self)
    if recursive:
        for submob in self.submobjects:
            submob.update(dt, recursive=recursive)
    return self


manim.Mobject.update = update
_RELEASE_CODE[update.__code__] = "update"


def structural(kind, orig):
    def wrapped(self, *a, **k):
        if S.get("structural") is not None:
            S["structural"].append(kind)
        return orig(self, *a, **k)
    return wrapped


manim.Scene.add = structural("scene.add", manim.Scene.add)
_RELEASE_CODE[manim.Scene.add.__code__] = 1
manim.Scene.remove = structural("scene.remove", manim.Scene.remove)
manim.Mobject.add = structural("mobject.add", manim.Mobject.add)
manim.Mobject.remove = structural("mobject.remove", manim.Mobject.remove)
_play = manim.Scene.play


def body_edits():
    """The scene's body between plays: each known updater's state now, against the end of the last play."""
    for u in S["ups"].values():
        snap = u.get("at_play_end")
        if snap is None:
            continue
        now, _ = walk_state(*u["keep"])
        for label, v in now.items():
            if snap.get(label) not in (None, v):
                u["body_edits"][label] = u["body_edits"].get(label, 0) + 1


def play(self, *a, **k):
    S["scene"] = self
    S["famcache"] = None
    body_edits()
    S["play"] += 1
    S["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        S["plays"] += 1
        S["inplay"] = False
        S.setdefault("play_last", {})[S["play"]] = S["frame"]
        S["anim"] = set()
        S["animfam"] = {}
        S["tfam"] = {}
        for rec in S["leafinfo"].values():
            a = rec["a"]
            if rec["play"] == S["play"] and isinstance(a, manim.ReplacementTransform) and isinstance(a.mobject, manim.Mobject):
                for x in a.mobject.get_family():
                    S["rt_sources"][id(x)] = (x, (type(a).__name__, rec["chain"][0], "mobject"))
        for u in S["ups"].values():
            u["at_play_end"] = walk_state(*u["keep"])[0]


manim.Scene.play = play
_begin = manim.Scene.begin_animations


def leaf_chains(anims, chain=()):
    for a in anims:
        subs = getattr(a, "animations", None)
        c = chain + (type(a).__name__,)
        if isinstance(a, manim.AnimationGroup) and subs:
            yield from leaf_chains(subs, c)
        else:
            yield a, list(c)


RATE_ARGS = (1.0, 1.001, 1.25, 1.5, 2.0)


def rate_past_one(a):
    """The leaf's rate function at 1 and a few arguments above it; `moves` when any differs from its value at 1."""
    rf = getattr(a, "rate_func", None)
    try:
        vals = [float(rf(x)) for x in RATE_ARGS]
    except Exception as e:  # noqa: BLE001
        return {"name": getattr(rf, "__name__", None), "raises": type(e).__name__}
    return {"name": getattr(rf, "__name__", None), "values": vals, "moves": any(v != vals[0] for v in vals[1:])}


def wrap_leaf(a, chain):
    """Per instance: which members each interpolation changes (fingerprints around it), its frames, and when its
    finish starts (after which its last interpolation is known)."""
    rec = {"id": len(S["leafinfo"]), "a": a, "play": S["play"], "chain": chain, "interp": [], "last_seq": None,
           "a1": None, "changed": {}, "begin_changed": {}, "alphas": [], "in_finish": False, "rate": rate_past_one(a)}
    S["leafinfo"][rec["id"]] = rec
    interp0, finish0 = a.interpolate, a.finish

    def interpolate(alpha):
        m = a.mobject
        fam = m.get_family() if isinstance(m, manim.Mobject) else []
        fp0 = [fingerprint(x) for x in fam]
        r = interp0(alpha)
        S["seq"] += 1
        rec["last_seq"] = S["seq"]
        fr = S["frame"]
        for x, f0 in zip(fam, fp0):
            if fingerprint(x) != f0:
                if S["in_begin"]:
                    rec["begin_changed"][id(x)] = x
                else:
                    e = rec["changed"].setdefault(id(x), [x, [], x is not m])
                    if not e[1] or e[1][-1] != fr:
                        e[1].append(fr)
        if not S["in_begin"] and not rec["in_finish"]:
            rec["alphas"].append((fr, float(alpha)))
        if not S["in_begin"]:
            if not rec["interp"] or rec["interp"][-1] != fr:
                rec["interp"].append(fr)
            rec["a1"] = fr
            if rec.get("first_seq") is None:
                rec["first_seq"] = S["seq"]
        return r

    def finish():
        S["ended"].append(rec)
        rec["in_finish"] = True
        try:
            return finish0()
        finally:
            rec["in_finish"] = False

    a.interpolate, a.finish = interpolate, finish


def build_tfam():
    """id -> {(class, top-level class, role)} over the current play's Transform-family leaves (mobject and target
    families), for the reads V5 counts."""
    tf = {}
    for rec in S["leafinfo"].values():
        a = rec["a"]
        if rec["play"] != S["play"] or not isinstance(a, manim.Transform):
            continue
        top = rec["chain"][0]
        for role, m in (("mobject", getattr(a, "mobject", None)), ("target", getattr(a, "target_mobject", None))):
            if isinstance(m, manim.Mobject):
                for x in m.get_family():
                    tf.setdefault(id(x), set()).add((type(a).__name__, top, role))
    return tf


def begin_animations(self):
    for a, chain in leaf_chains(self.animations or []):
        wrap_leaf(a, chain)
    S["in_begin"] = True
    try:
        r = _begin(self)
    finally:
        S["in_begin"] = False
    S["tfam"] = build_tfam()
    ids = set()
    for a in self.animations or []:
        for name in ("mobject", "target_mobject", "starting_mobject"):
            m = getattr(a, name, None)
            if isinstance(m, manim.Mobject):
                ids |= {id(x) for x in m.get_family()}
    S["anim"] = ids
    return r


manim.Scene.begin_animations = begin_animations
_utt = manim.Scene.update_to_time


def anim_family():
    """member id -> (member, top-level class as steps.py had it (the last animation wins), [leaf animations on it])."""
    fam = {}
    for a in S.get("anims") or []:
        m = getattr(a, "mobject", None)
        if isinstance(m, manim.Mobject):
            for x in m.get_family():
                fam[id(x)] = (x, type(a).__name__, fam.get(id(x), (None, None, []))[2])
    for a in leaves_of(S.get("anims") or []):
        m = getattr(a, "mobject", None)
        if isinstance(m, manim.Mobject):
            for x in m.get_family():
                fam.setdefault(id(x), (x, type(a).__name__, []))[2].append(a)
    return fam


_scene_update = manim.Scene.update_mobjects


def scene_update(self, dt):
    pre = S.get("pre")
    if pre is not None:
        S["pre"] = None
        seq0 = S["seq_at_frame"]
        for oid, (x, cls, fp, leaves) in pre.items():
            ch = changed_props(fp, fingerprint(x))
            ws = S["lastwrite"].get(oid)
            if ch and not (ws and ws[1] > seq0):
                for prop in ch:
                    k = (oid, prop)
                    e = S["animwrites"].setdefault(k, {"cls": set(), "first": S["frame"], "last": S["frame"]})
                    e["cls"].add(cls)
                    e["last"] = S["frame"]
                    for a in leaves:
                        lk = (S["play"], id(a))
                        ent = S["entries"].setdefault(k, {}).get(lk)
                        if ent is None:
                            m = a.mobject
                            ent = S["entries"][k][lk] = {"play": S["play"], "cls": type(a).__name__, "frames": [],
                                                         "rel": relative_raw(a), "anim_mob": id(m),
                                                         "anim_fam": frozenset(id(y) for y in m.get_family()),
                                                         "member": type(x).__name__, "member_is_anim_mob": oid == id(m),
                                                         "leaves_on_member": len(leaves)}
                        if not ent["frames"] or ent["frames"][-1] != S["frame"]:
                            ent["frames"].append(S["frame"])
    return _scene_update(self, dt)


manim.Scene.update_mobjects = scene_update
_aum = Animation.update_mobjects


def anim_update_mobjects(self, dt):
    prev = S.get("oncopy")
    S["oncopy"] = type(self).__name__
    try:
        return _aum(self, dt)
    finally:
        S["oncopy"] = prev


Animation.update_mobjects = anim_update_mobjects


def update_to_time(self, t):
    S["frame"] += 1
    S["anims"] = list(self.animations or [])
    S["seq_at_frame"] = S["seq"]
    S["pre"] = {oid: (x, cls, fingerprint(x), leaves) for oid, (x, cls, leaves) in anim_family().items()}
    S["animfam"] = {id(x): x for a in leaves_of(S["anims"]) if isinstance(getattr(a, "mobject", None), manim.Mobject)
                    for x in a.mobject.get_family()}
    S["tfam"] = build_tfam()

    S["scene"] = self
    S["famcache"] = None
    r = _utt(self, t)
    fam_now = scene_family()
    for u in S["ups"].values():
        up, mob = u["keep"]
        if up in mob.updaters and id(mob) in fam_now:
            u["attached_frames"].append(S["frame"])
            if mob.updating_suspended:
                u["suspended_frames"].append(S["frame"])
    for u in S["ups"].values():
        up, mob = u["keep"]
        if not u["author"] or u.get("called_frame") != S["frame"]:
            u["last_draw"] = None
            continue
        h = hash((fam_fp(mob), tuple(tuple(sorted(fingerprint(x).items())) for x in u["wrefs"].values())))
        if u["last_draw"] is not None:
            u["attached"] += 1
            u["idle"] += h == u["last_draw"]
        u["last_draw"] = h
    return r


manim.Scene.update_to_time = update_to_time


def ranges(fr):
    out_, start, prev = [], None, None
    for f in fr:
        if start is None:
            start = prev = f
        elif f == prev + 1:
            prev = f
        else:
            out_.append([start, prev]); start = prev = f
    if start is not None:
        out_.append([start, prev])
    return out_


def shared_writes(u):
    out_ = {}
    for oid, props in u["wobj"].items():
        for prop in props:
            e = S["animwrites"].get((oid, prop))
            if e and e["last"] >= u["first_frame"]:
                for cls in e["cls"]:
                    k = f"{prop} | {cls} | " + ("step reads this object" if oid in u["robj"] else "step does not read it")
                    out_[k] = out_.get(k, 0) + 1
    return out_


def shared_entries(u):
    out_ = []
    up, holder = u["keep"]
    hfam = {id(x) for x in holder.get_family()}
    for oid, props in u["wobj"].items():
        for prop in props:
            for lk, e in (S["entries"].get((oid, prop)) or {}).items():
                rel_h = ("same" if e["anim_mob"] == id(holder) else "holder inside the animated mobject" if id(holder) in e["anim_fam"]
                         else "animated mobject inside the holder" if e["anim_mob"] in hfam else "apart")
                out_.append({"prop": prop, "member": e["member"], "play": e["play"], "cls": e["cls"], "frames": ranges(e["frames"]),
                             "relative": e["rel"], "member_is_animated_mobject": e["member_is_anim_mob"],
                             "holder_vs_animated": rel_h, "step_reads_member": oid in u["robj"],
                             "leaves_on_member": e["leaves_on_member"]})
                if len(out_) >= 300:
                    return out_
    return out_


def merged_windows(u):
    """Windows joined across gaps made only of suspended frames (V5: inside one window, or over suspended frames
    between two calls of one window)."""
    sus = set(u["suspended_frames"])
    out_ = []
    for w in ranges(u["called_frames"]):
        if out_ and all(f in sus for f in range(out_[-1][1] + 1, w[0])):
            out_[-1][1] = w[1]
        else:
            out_.append(list(w))
    return out_


def timing(u, rec):
    """Against the windows (joined over suspended frames). With calls of this updater between A's first and last
    interpolation: `within` when one window holds A's frames [a0, a1], else `straddles`. With none: `before` (every
    call after A), `after` (every call before A), `within` (the calls just before and just after A in one window,
    so A ran over suspended frames), else `between`. Call order, not the frame index, decides which calls come
    after A, so a call at A's last frame index that runs after A's finish counts as after it."""
    ws = merged_windows(u)
    calls = u["callrec"]
    if not calls:
        return "no call"
    win = lambda fr: next((i for i, (s_, e) in enumerate(ws) if s_ <= fr <= e), None)  # noqa: E731
    a0, a1 = rec["interp"][0], rec["a1"]
    if any(rec["first_seq"] < c["seq"] < rec["last_seq"] for c in calls):
        w = win(a0)
        return "within" if w is not None and w == win(a1) else "straddles"
    b = [c for c in calls if c["seq"] < rec["first_seq"]]
    a = [c for c in calls if c["seq"] > rec["last_seq"]]
    if not b:
        return "before"
    if not a:
        return "after"
    return "within" if win(b[-1]["frame"]) == win(a[0]["frame"]) else "between"


def after_gap(u, rec, oid, limit=40):
    """From A's last frame (only the calls after its last interpolation) to the first call that writes O."""
    calls = [c for c in u["callrec"] if c["seq"] > rec["last_seq"]]
    items, fr, k, end = [], rec["a1"], 0, "no call writes O after A"
    last = S["frame"]
    while fr <= last:
        cs = []
        while k < len(calls) and calls[k]["frame"] == fr:
            cs.append(calls[k]); k += 1
        while k < len(calls) and calls[k]["frame"] < fr:
            k += 1
        if not cs and fr > rec["a1"]:
            if items and len(items[-1]) == 3 and items[-1][2] == "not called" and items[-1][1] == fr - 1:
                items[-1][1] = fr
            else:
                items.append([fr, fr, "not called"])
        hit = False
        for c in cs:
            w = oid in c["wids"]
            items.append([fr, c["dt"], w])
            if w:
                hit = True
                break
        if hit:
            end = "write"
            break
        if len(items) > limit:
            end = "truncated"
            break
        fr += 1
    return {"items": items[:limit], "end": end}


def kwargs_of(a):
    r = {"run_time": float(getattr(a, "run_time", 0) or 0),
         "rate_func": getattr(getattr(a, "rate_func", None), "__name__", None)}
    if hasattr(a, "shift_vector"):
        sv = getattr(a, "shift_vector")
        r["shift"] = None if sv is None else [float(v) for v in np.asarray(sv, float).ravel()[:3]]
        r["target_position"] = bool(getattr(a, "point_target", False))
        r["scale"] = float(getattr(a, "scale_factor", 1))
    if getattr(a, "methods", None):
        r["methods"] = [[getattr(m.method, "__name__", "?"), [type(x).__name__ for x in m.args],
                         {k_: type(v).__name__ for k_, v in m.kwargs.items()}] for m in a.methods]
    elif callable(getattr(a, "method", None)):
        r["methods"] = [[getattr(a.method, "__name__", "?"), [type(x).__name__ for x in getattr(a, "method_args", []) or []],
                         {}]]
    return r


def runs(callrec):
    """Calls as runs [first, last, first_frame, dt] over consecutive frames with one dt (call indices count from 0);
    each per-call fact as object -> (method ->) ranges of call indices."""
    cr = []
    for i, c in enumerate(callrec):
        if cr and cr[-1][3] == c["dt"] and c["frame"] == cr[-1][2] + (i - cr[-1][0]) and i == cr[-1][1] + 1:
            cr[-1][1] = i
        else:
            cr.append([i, i, c["frame"], c["dt"]])
    facts = {"verbs": {}, "setattr": {}, "writes": {}, "uncovered": {}, "direct": {}}
    for i, c in enumerate(callrec):
        for o, n in c["verbs"]:
            facts["verbs"].setdefault(o, {}).setdefault(n, []).append(i)
        for o, n in c["setattr"]:
            facts["setattr"].setdefault(o, {}).setdefault(n, []).append(i)
        for f_ in ("writes", "uncovered", "direct"):
            for o in c[f_]:
                facts[f_].setdefault(o, []).append(i)
    for f_ in ("verbs", "setattr"):
        facts[f_] = {o: {n: ranges(v) for n, v in d.items()} for o, d in facts[f_].items()}
    for f_ in ("writes", "uncovered", "direct"):
        facts[f_] = {o: ranges(v) for o, v in facts[f_].items()}
    return cr, facts


def bake_line(u):
    key = f"{u['qualname']}@{u['line']}"
    notes = []
    calls, facts = runs(u["callrec"])
    shared = []
    for rec in S["leafinfo"].values():
        a = rec["a"]
        for oid, (o, chf, desc) in rec["changed"].items():
            if oid not in u["written_ever"] or not rec["interp"]:
                continue
            if len(shared) >= 400:
                notes.append("shared: more than 400 entries, the rest not recorded")
                break
            a0, a1 = rec["interp"][0], rec["a1"]
            pr = u["probes"].get((rec["id"], oid))
            gap = after_gap(u, rec, oid)
            if pr is None:
                failed = any(it[2] == "not called" or (it[1] > 0 and it[2] is False) for it in gap["items"])
                pr = {"overwrite": "not probed",
                      "why": "after_gap fails before O is written" if failed else gap["end"] if gap["end"] != "write"
                      else "the reference twin did not see the probe call write O"}
            shared.append({"play": rec["play"], "class": type(a).__name__, "chain": rec["chain"], "kwargs": kwargs_of(a),
                           "anim_mobject": label(a.mobject) if isinstance(a.mobject, manim.Mobject) else None,
                           "O": label(o), "descendant": desc, "frames": [a0, a1], "interp_frames": ranges(rec["interp"])[:50],
                           "changed_frames": ranges(chf)[:50], "begin_changed": oid in rec["begin_changed"],
                           "timing": timing(u, rec),
                           "writes_during": sum(1 for c in u["callrec"] if rec["first_seq"] < c["seq"] < rec["last_seq"]
                                                and oid in c["wids"]),
                           "after_gap": gap, **{k_: v for k_, v in pr.items()}})
    follows = []
    for wkey, f in u["follows"].items():
        w = S["ups"].get(wkey)
        objs = sorted(label(m) for i, m in f["reads"].items() if i in S["bakedwritten"])
        follows.append({"W": f"{w['qualname']}@{w['line']}", "W_baked": w.get("baked", False),
                        "W_author": w["author"], "frames": ranges(f["frames"])[:50], "objects": objs[:40],
                        "objects_n": len(objs)})
    boxes = []
    for (c, meth, s1, s2, s3), v in list(u["boxes"].items())[:300]:
        ever = sorted(label(S["bakedwritten"][i]) for i in v["fids"] if i in S["bakedwritten"])
        boxes.append({"C": c, "method": meth, "frames": ranges(v["frames"])[:50], "written_by_baked_by_then": list(s1),
                      "written_by_baked_ever": ever, "interpolated_in_family": list(s2),
                      "interpolated_ancestors": list(s3)})
    if len(u["boxes"]) > 300:
        notes.append("boxes: more than 300 distinct entries, the rest not recorded")
    return {"t": "bake", "scene": S["name"], "key": key, "mob": u["mob"], "calls_n": len(u["callrec"]),
            "windows": ranges(u["called_frames"]), "suspended_frames": ranges(u["suspended_frames"]),
            "attached_frames": ranges(u["attached_frames"]), "calls": calls, **facts, "shared": shared,
            "follows_bake": follows,
            "family_change": {"calls_changed": u["fam_changes"], "peak_new": u["fam_peak"],
                              "holder_size_changes": u["holder_size_changes"]},
            "boxes": boxes, "transform_reads": [[*k_, ranges(v)[:50]] for k_, v in u["treads"].items()],
            "forks": u["forks"], "ref_mismatch": u["ref_mismatch"],
            "probe_errors": u["probes"].get("errors", []), "notes": notes}


def rate_shapes():
    """C3's count for part 1 (2026-12-12): per play, a leaf that ends before the play's last frame (its alpha reaches 1
    at an earlier frame) with a rate function that moves past 1, followed by a leaf of the same play first
    interpolated at a later frame than that end, which changes a member the first one changed (dynamic) or shares
    a member of its family (static)."""
    plays = {}
    for rec in S["leafinfo"].values():
        plays.setdefault(rec["play"], []).append(rec)
    out_ = []
    for play, recs in plays.items():
        last = S.get("play_last", {}).get(play)
        info_ = []
        for r in recs:
            act = [f for f, al in r["alphas"]]
            end = next((f for f, al in r["alphas"] if al >= 1), None)
            m = r["a"].mobject
            info_.append((r, act[0] if act else None, end,
                          frozenset(id(x) for x in m.get_family()) if isinstance(m, manim.Mobject) else frozenset()))
        short = [(r, s0, e, fam) for r, s0, e, fam in info_
                 if e is not None and last is not None and e < last and r["rate"].get("moves")]
        if not short:
            continue
        pairs = []
        for r, s0, e, fam in short:
            for r2, s2, e2, fam2 in info_:
                if r2 is r or s2 is None or s2 <= e:
                    continue
                dyn = bool(set(r["changed"]) & set(r2["changed"]))
                pairs.append({"L": type(r["a"]).__name__, "L_chain": r["chain"], "rate": r["rate"], "L_end": e,
                              "L_start": s0, "M": type(r2["a"]).__name__, "M_chain": r2["chain"], "M_start": s2,
                              "same_dynamic": dyn, "same_static": bool(fam & fam2)})
        out_.append({"t": "rateshape", "scene": S["name"], "play": play, "last_frame": last,
                     "short_moving": [{"cls": type(r["a"]).__name__, "chain": r["chain"], "rate": r["rate"], "start": s0,
                                       "end": e} for r, s0, e, fam in short][:50],
                     "pairs": pairs[:100], "pairs_n": len(pairs)})
    return out_


def emit_scene(err):
    body_edits()
    for line in rate_shapes():
        out.write(json.dumps(line) + "\n")
    for u in S["ups"].values():
        if u.get("baked"):
            out.write(json.dumps(bake_line(u)) + "\n")
    for u in S["ups"].values():
        out.write(json.dumps({"t": "updater", "scene": S["name"], "qualname": u["qualname"], "line": u["line"],
                              "author": u["author"], "mob": u["mob"], "calls": u["calls"], "first_frame": u["first_frame"],
                              "state": {k: {"kind": a["kind"], "shape": a["shape"], "dtype": a["dtype"],
                                            "frames_changed": len(a["frames"]), "frames": ranges(a["frames"])[:50]}
                                        for k, a in list(u["arrays"].items())[:200]},
                              "external": u["ext"], "external_by": u["ext_by"],
                              "body_edits": {k: n for k, n in u["body_edits"].items() if n},
                              "writes": u["writes"], "structural": u["struct"], "writers": u["writers"],
                              "relation": u["relation"], "read_from": u["read_from"],
                              "frames_attached": u["attached"], "frames_idle": u["idle"],
                              "shared_with_animation": shared_writes(u), "copy_calls": u["copy_calls"],
                              "copy_state": u["copy_state"], "called_frames": ranges(u["called_frames"])[:400],
                              "attached_frames": ranges(u["attached_frames"])[:400],
                              "suspended_frames": ranges(u["suspended_frames"])[:400],
                              "drawn_changes": u["drawn"], "shared_entries": shared_entries(u),
                              "prev_tests": u["prev_tests"],
                              "transform_reads": [[*k_, ranges(v)[:50]] for k_, v in u["treads"].items()]}) + "\n")
    out.write(json.dumps({"t": "scene", "scene": S["name"], "error": err, "plays": S["plays"], "frames": S["frame"] + 1,
                          "updaters": len(S["ups"])}) + "\n")
    out.flush()


FULL = MODE == "full"
if not FULL:
    _skip = CairoRenderer.update_skipping_status

    def update_skipping_status(self):
        _skip(self)
        self.skip_animations = True

    CairoRenderer.update_skipping_status = update_skipping_status


# MODE "full" (check 2): every frame through the release's loop, no raster; the clock counts every frame
def render(self, scene, time, moving_mobjects=None):
    if FULL:
        self.time += 1 / self.camera.frame_rate


def freeze_current_frame(self, duration):
    if FULL:
        dt = 1 / self.camera.frame_rate
        self.time += int(duration / dt) * dt


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None
manim.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


reset("<module>")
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
    reset(cls.__name__)
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    emit_scene(err)
