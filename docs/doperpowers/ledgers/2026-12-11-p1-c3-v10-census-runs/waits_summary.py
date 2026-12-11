"""The wait pass, under the release's skipping play. python3 -I waits_summary.py WAITS.jsonl CENSUS.jsonl"""
import json, sys, re, pathlib, collections as C
census = {}
for l in open(sys.argv[2]):
    d = json.loads(l)
    if d["t"] == "scene":
        census[(d["video"], d["unit"], d["scene"])] = d["plays"]
scenes, waits, offs, mods, units = {}, [], [], [], []
for l in open(sys.argv[1]):
    d = json.loads(l)
    k = (d.get("video"), d.get("unit"), d.get("scene"))
    {"scene": lambda: scenes.__setitem__(k, d), "wait": lambda: waits.append(d), "offscene": lambda: offs.append(d),
     "module": lambda: mods.append(d), "unit": lambda: units.append(d)}.get(d["t"], lambda: None)()
key = lambda d: (d["video"], d["unit"], d["scene"])
diff = {k for k, s in scenes.items() if k in census and census[k] != s["plays"]}
ok = {k for k in scenes if k not in diff}
REF = pathlib.Path.home() / ".local/share/palladion-manim-ref"
_clock = {}
def clock(v):
    if v not in _clock:
        _clock[v] = any(re.search(r"renderer\.time", p.read_text(errors="ignore")) for p in (REF / v / "source").rglob("*.py"))
    return _clock[v]
P = print
P("# wait pass, under the release's skipping play")
P(f"population: {len(units)} units, {len(scenes)} scenes; import failures {sum(1 for m in mods if 'error' in m)}; "
  f"scenes raised {sum(1 for s in scenes.values() if s['error'])}")
P(f"play-count check against the census: {len(diff)} scenes differ and are left out; "
  f"their waits {sum(1 for w in waits if key(w) in diff)}, their off-scene cases {sum(1 for o in offs if key(o) in diff)}")
W = [w for w in waits if key(w) in ok]
_src = {}
def how(w):
    """the call line's text: a literal `.wait(<number>)` or `.wait()`, else computed (a helper or an expression, nearly always from the clock)"""
    rel, _, n = w["line"].rpartition(":") if w["line"] else ("", "", "0")
    p = REF / w["video"] / "source" / rel
    if p not in _src:
        _src[p] = p.read_text(errors="ignore").splitlines() if p.exists() else []
    t = _src[p][int(n) - 1] if 0 < int(n) <= len(_src[p]) else ""
    return "literal" if re.search(r"\.wait\(\s*([0-9.]+\s*)?(,|\))", t) else "computed"


def loc(w): return f"{w['video']}/source/{w['line']} {w['scene']}"
def line(name, ws, n=8):
    P(f"\n## {name}: {len(ws)} waits, {len({key(w) for w in ws})} scenes, {len({(w['video'], w['line']) for w in ws})} lines; "
      f"in files reading renderer.time {sum(1 for w in ws if clock(w['video']))}; by call: {dict(C.Counter(how(w) for w in ws))}")
    for (l, c) in C.Counter(loc(w) for w in ws).most_common(n):
        P(f"   e.g. {l} ({c})")
P(f"\nall lone waits: {len(W)} in {len({key(w) for w in W})} scenes; frozen_frame given {sum(1 for w in W if w['explicit'])}; "
  f"static {sum(1 for w in W if w['static'])}, non-static {sum(1 for w in W if not w['static'])}; by call {dict(C.Counter(how(w) for w in W))}")
for fps in (30, 15):
    line(f"waits with D at {fps} fps (int(d*fps) != len(arange(0, d, 1/fps)))", [w for w in W if w[f"D{fps}"]], 4)
SA = [w for w in W if w["static"] and w["A"]]
line("static while A holds (a dt-updater holder off the scene's family)", SA)
line("  of those, with D at 30 fps", [w for w in SA if w["D30"]], 20)
line("  of those, with D at 15 fps", [w for w in SA if w["D15"]], 20)
SS = [w for w in W if not w["static"] and not w["explicit"] and not w["other_reason"] and w["fam_dt"] > 0 and w["fam_dt_live"] == 0]
line("non-static only because of a suspended time-based updater (every family dt holder suspended, no other reason)", SS, 20)
line("  of those, with D at 30 fps", [w for w in SS if w["D30"]], 20)
O = [o for o in offs if key(o) in ok]
P(f"\n## off-scene updaters (an object off the scene's family across a play, holding an updater)")
for kind in ("first_entry", "return", "leaves_for_good"):
    for dt in (True, False):
        os_ = [o for o in O if o["kind"] == kind and o["dt"] == dt]
        P(f"  {kind}, {'dt' if dt else 'no dt'}: {len(os_)} objects, {len({key(o) for o in os_})} scenes, "
          f"{len({(o['video'], o['attach_line']) for o in os_})} attach lines")
        for o in os_[:6]:
            P(f"     e.g. {o['video']}/source {o['scene']} {o['obj']}: attached {o['attach_line']}, "
              + (f"on again at {o['entry_line']}" if kind != "leaves_for_good" else f"left at {o['left_line']}"))
