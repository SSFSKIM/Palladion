"""The 30 fps caveat, sized statically (M1 for V10, C3, 2026-12-17): of the 793 [1,032] exact-pass scenes, those whose own
fps (fps793.jsonl, a shape match on render_commands.txt) is not 30 and whose 30 fps census record (census.jsonl's admit
line, the scene's latest) carries an event in a class whose firing can move with the frame grid. The classes and the
presence conditions are a static read of P1's admit.py / admit_summary.py (sampled leaf writes [S], per-call unions
[C], the 20-entry tvr_construct cap [K]); "thin" signs (one-frame plays beside a timed updater, writes or copy calls
seen on two calls or fewer, a carrier seen in more than one kind, a scene reading config.frame_rate) are counted apart.
A static exposure: what a 30 fps record cannot show (a class that fires only at 15 or 60) is not here.

    python3 -I fpsexp.py census.jsonl census-verdicts.jsonl fps793.jsonl s605.jsonl s589.jsonl OUT.jsonl OUT.md"""
import collections as C
import json
import sys

CEN, VERD, FPS, L605, L589, OUTJ, OUTM = sys.argv[1:8]
files, builds = {}, set()
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
    if d.get("exact", [None])[0] == "builds":
        builds.add(d["kept"])
fps = {json.loads(x)["scene"]: json.loads(x)["fps"] for x in open(FPS)}
s605 = {json.loads(x)["scene"] for x in open(L605)}
s589 = {json.loads(x)["scene"] for x in open(L589)}
adm, buf = {}, []
for cen in CEN.split(","):  # census.jsonl, then the census reruns (a later line wins, as the census summary takes it)
  with open(cen) as f:
    for line in f:
        if '"t": "admit"' not in line and '"t": "unit"' not in line:
            continue
        try:
            d = json.loads(line)
        except ValueError:
            buf = []
            continue
        if d.get("t") == "admit":
            buf = [d]
            continue
        k = "|".join((d["video"], d["unit"], d["only"][0]))
        if k in builds and buf:
            adm[k] = buf[0]  # the latest copy wins
        buf = []
missing = sorted(builds - set(adm))


def flags(d):
    """{class: why} for every frame-moving class whose presence the record shows, and {sign: why} for thin evidence."""
    fl, thin = {}, {}
    if d.get("conflicts"):
        fl["PROPERTY_CONFLICT"] = f"{len(d['conflicts'])} pairs ([S])"
    tc = d.get("tvr_construct") or []
    if any(x and x[-1] for x in tc):
        fl["TIME_VARYING_READ:construct"] = "an animated tracker read ([S])"
    if len(tc) >= 20:
        fl["TIME_VARYING_READ:construct cap"] = "20 entries ([K])"
    ups = {k: u for k, u in (d.get("updaters") or {}).items() if u.get("added_by") == "author"}
    au = {str(k) for k in ups}
    pf = d.get("play_frames") or []
    for uid, u in ups.items():
        def put(c, why):
            fl.setdefault(c, why + f" (updater {uid})")
        if u.get("tvr") and u["tvr"][-1]:
            put("TIME_VARYING_READ:step", "tvr[-1] ([S])")
        if u.get("concrete_ops") and u.get("animated_read"):
            put("TIME_VARYING_READ:step-shape", "concrete_ops and animated_read ([S])")
        for c, fld in (("BAKE_ANIMATED_READ", "animated_read"), ("bake:two-writers", "two_writers_bake"),
                       ("bake:live-copy", "copy_first"), ("BAKE_MAKES_MOBJECT", "makes"),
                       ("BAKE_EDITS_UPDATERS", "verbs_first"), ("BAKE_LIVE_OBJECT_WRITE", "live_obj"),
                       ("STEP_NOT_FINITE", "nonfinite")):
            if u.get(fld) is not None and u.get(fld) is not False:
                put(c, f"{fld} ([C]/[S])")
        ws = (u.get("writes") or []) + (u.get("copy_writes") or [])
        if any("argument, family" not in (w.get("routes") or []) for w in ws):
            put("admission:clause-1 (writes)", "a write routed outside argument, family ([C])")
        an = u.get("ancestry") or [None, False]
        if an[1] and an[0] in ("Mobject", "VMobject") and set(u.get("kinds") or {}) & {"collection", "empty"}:
            put("admission:clause-2 (kinds)", "kinds on an author Mobject/VMobject subclass ([C])")
        if u.get("verbs_step") or "captured value changed" in (u.get("pystate") or []) or u.get("draws"):
            put("admission:clause-3 (dynamic)", "verbs_step / captured value changed / draws ([C])")
        if {str(x) for x in (u.get("read_written_outside_family") or [])} & au:
            put("admission:clause-4 (read_written_outside_family)", "([C])")
        if u.get("reads_own_write") or u.get("together_stateful"):
            put("admission:clause-5 (reads_own_write / together_stateful)", "([C])")
        for c, fld in (("traced:schedule._refuse_two", "two_writers"), ("traced:_check_drawn", "drawn"),
                       ("traced:_refuse_passed", "passes")):
            if u.get(fld):
                put(c, f"{fld} ([C])")
        # thin evidence
        if u.get("timed"):
            q0 = int(u.get("added_at_play") or 0)
            short = [q for q in range(max(q0, 0), len(pf) - 1) if pf[q + 1] - pf[q] <= 2]
            if short:
                thin.setdefault("a play of 2 frames or fewer at 30 fps beside a timed updater",
                                f"updater {uid}, plays {short[:5]}")
        if any((w.get("calls") or 0) <= 2 for w in ws):
            thin.setdefault("a write seen on 2 calls or fewer", f"updater {uid}")
        if u.get("copy_calls") and u["copy_calls"] <= 2:
            thin.setdefault("copy calls 2 or fewer", f"updater {uid}")
        if len(u.get("kinds") or {}) > 1:
            thin.setdefault("a carrier seen in more than one kind", f"updater {uid}")
    if any("frame_rate" in str(k) for k in (d.get("idioms") or {})):
        thin["the scene reads config.frame_rate"] = "idioms"
    return fl, thin


def grp(k):
    return "589" if k in s589 else "605" if k in s605 else "rest"


def sf(s):
    s = set(s)
    return f"{len(s):,} [{sum(files[x] for x in s):,}]"


def split(s):
    s = set(s)
    return " | ".join(sf({k for k in s if grp(k) == g}) for g in ("589", "605", "rest"))


rows, by_cls, by_thin, anyc, anyt = [], C.defaultdict(set), C.defaultdict(set), set(), set()
for k in sorted(adm):
    fl, th = flags(adm[k])
    rows.append({"scene": k, "files": files[k], "fps": fps.get(k), "group": grp(k), "classes": fl, "thin": th})
    if fps.get(k) != 30:
        for c in fl:
            by_cls[c].add(k)
        for t in th:
            by_thin[t].add(k)
        if fl:
            anyc.add(k)
        if th:
            anyt.add(k)
with open(OUTJ, "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")
not30 = {k for k in adm if fps.get(k) != 30}
fpsc = C.Counter(fps.get(k) for k in adm)
L = ["# The 30 fps caveat, sized statically (a static exposure; census.jsonl's 30 fps admit lines)", "",
     f"Scenes: the 793 [1,032] exact-pass scenes, {sf(adm)} with an admit line (missing: {len(missing)}). Own fps "
     f"(fps793.jsonl, the kept file's last full-render manim call in render_commands.txt; fps-map.json covers none of "
     f"them): " + ", ".join(f"{f}: {n}" for f, n in sorted(fpsc.items())) + ". Split columns: inside the 589 | inside "
     "the 605, outside the 589 | the rest of the 793.", "",
     f"Own fps not 30: {split(not30)}.", "",
     f"**Own fps not 30 and the 30 fps record carries an event in a frame-moving class: {split(anyc)}.**", "",
     "| class | 589 | 605 less the 589 | rest of the 793 |", "|---|---|---|---|"]
for c, s in sorted(by_cls.items(), key=lambda x: -len(x[1])):
    L.append(f"| {c} | {split(s)} |")
L += ["", f"Thin evidence (own fps not 30), counted apart: {split(anyt)}.", "",
      "| sign | 589 | 605 less the 589 | rest of the 793 |", "|---|---|---|---|"]
for c, s in sorted(by_thin.items(), key=lambda x: -len(x[1])):
    L.append(f"| {c} | {split(s)} |")
L += ["", "A 30 fps record cannot show a class that would fire only at 15 or 60 (its sampled leaf writes and near-misses "
      "are not stored): every scene of own fps not 30 is exposed to that, " + split(not30) + "."]
open(OUTM, "w").write("\n".join(L) + "\n")
print("\n".join(L))
L2 = ["", "Each scene of own fps not 30 with a frame-moving class or a thin sign (its own fps; the classes and signs):", ""]
for r in rows:
    if r["fps"] != 30 and (r["classes"] or r["thin"]):
        L2.append(f"- `{r['scene']}` ({r['group']}, {r['fps']} fps, {r['files']} file{'s' if r['files'] != 1 else ''}): "
                  + "; ".join(f"{c}: {w}" for c, w in list(r["classes"].items()) + list(r["thin"].items())))
if missing:
    L2 += ["", "No admit line: " + ", ".join(f"`{k}`" for k in missing)]
open(OUTM, "a").write("\n".join(L2) + "\n")
print("\n".join(L2))
