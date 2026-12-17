"""The own-fps rerun against the 30 fps census (M1 for V10, C3, 2026-12-17): the 793 [1,032] exact-pass scenes rerun
under item 5's ratio rider at each scene's own fps (admit-rfps.py; fps793.jsonl). Per clock column (exact, manim, a2):
census_summary.py's verdict on the own-fps record (compacted) against the 30 fps census's (sum-settled-verdicts.jsonl);
the 605 and 589 re-derived from the own-fps record by mklists.py's logic (exact builds; less item 5's run-time mirror
refusals, ratio_summary.DECIDED on the scene's ratio line with P1's outcome() on its admit line; less
refuse_lagged_glyphs, ratio_summary.lag_refused), all loaded by AST, against the lists of record; and the route split
(outcome()[3] on the exact clock) against m1b-routes.jsonl. Every count is split into inside the 589 | inside the 605,
outside the 589 | the rest of the 793 (the old lists), distinct scenes [files]; the 8 [12] of the static exposure are
flagged.

    python3 -I rfps_diff.py OLD_VERD NEW_VERD rfps.jsonl s605 s589 m1b-routes.jsonl fps793.jsonl fps-exposure.jsonl \
        ADMIT_SUMMARY.py RATIO_SUMMARY.py OUTDIR"""
import ast
import collections as C
import json
import os
import sys

OLD, NEW, RUN, L605, L589, ROUTES, FPS, EXPO, ADS, RS, OUTDIR = sys.argv[1:12]
os.makedirs(OUTDIR, exist_ok=True)
ns = {"__file__": os.path.abspath(ADS), "__name__": "admit_summary"}
SKIP = ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR", "cp[", "core_set")
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in SKIP):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome = ns["outcome"]
rns = {}
for n in ast.parse(open(RS).read()).body:
    if (isinstance(n, ast.Assign) and any(getattr(t, "id", None) == "DECIDED" for t in n.targets)) or \
            (isinstance(n, ast.FunctionDef) and n.name == "lag_refused"):
        exec(compile(ast.Module([n], []), RS, "exec"), rns)
DECIDED, lag_refused = rns["DECIDED"], rns["lag_refused"]


def verd(path):
    return {json.loads(x)["kept"]: json.loads(x) for x in open(path)}


old, new = verd(OLD), verd(NEW)
files = {k: d["files"] for k, d in old.items()}
b793 = {k for k, d in old.items() if d.get("exact", [None])[0] == "builds"}
s605 = {json.loads(x)["scene"] for x in open(L605)}
s589 = {json.loads(x)["scene"] for x in open(L589)}
oroute = {json.loads(x)["scene"]: json.loads(x)["route"] for x in open(ROUTES)}
fps = {json.loads(x)["scene"]: json.loads(x)["fps"] for x in open(FPS)}
expo = {json.loads(x)["scene"] for x in open(EXPO) if json.loads(x)["classes"] and json.loads(x)["fps"] != 30}


def grp(k):
    return "589" if k in s589 else "605" if k in s605 else "rest"


def sf(s):
    s = set(s)
    return f"{len(s):,} [{sum(files[x] for x in s):,}]"


def split(s):
    s = set(s)
    return " | ".join(sf({k for k in s if grp(k) == g}) for g in ("589", "605", "rest"))


def col(d, c):
    if d is None:
        return ("no record", None, None)
    if d["verdict"] != "ran":
        return (d["verdict"], d.get("why") or d.get("error"), None)
    return tuple(d[c])


# the own-fps record: per kept scene, its admit and ratio lines
rec, buf = {}, []
for line in open(RUN):
    try:
        d = json.loads(line)
    except ValueError:
        buf = []
        continue
    if d.get("t") != "unit":
        buf.append(d)
        continue
    rec["|".join((d["video"], d["unit"], d["only"][0]))] = buf
    buf = []
still, today, route = set(), set(), {}
for k in b793:
    lines = rec.get(k) or []
    adm = [x for x in lines if x.get("t") == "admit"]
    rat = [x for x in lines if x.get("t") == "ratio"]
    nb = new.get(k, {}).get("exact", [None])[0] == "builds"
    if adm:
        route[k] = outcome(adm[0], "default")[3]
    if nb and adm and rat and outcome(adm[0], "default")[0] == "builds" \
            and not any(rat[0]["counts"].get(t) for t in DECIDED):
        still.add(k)
        if not any(lag_refused(x) for x in rat[0]["lag_glyph"]):
            today.add(k)
for name, s in (("s605-own-fps.jsonl", still), ("s589-own-fps.jsonl", today)):
    with open(os.path.join(OUTDIR, name), "w") as f:
        for k in sorted(s):
            f.write(json.dumps({"scene": k, "files": files[k]}) + "\n")
with open(os.path.join(OUTDIR, "routes-own-fps.jsonl"), "w") as f:
    for k in sorted(route):
        f.write(json.dumps({"scene": k, "route": route[k], "fps": fps.get(k)}) + "\n")

no_rec = b793 - set(rec)
L = ["# The own-fps rerun of the 793 against the 30 fps census (a run of the mirror)", "",
     "Each of the 793 [1,032] exact-pass scenes rerun once under item 5's ratio rider at its own fps (fps793.jsonl; "
     "the kept file's last full-render manim call; 30 where none). Columns: inside the 589 | inside the 605, outside "
     "the 589 | the rest of the 793 (the lists of record), distinct scenes [files]. `*` marks the 8 [12] of the static "
     "exposure. Counts are measured (census mirror).", "",
     f"Scenes rerun: {split(set(rec) & b793)}; no record: {split(no_rec)}. Own fps: " +
     ", ".join(f"{f}: {n}" for f, n in sorted(C.Counter(fps.get(k) for k in b793).items())) + ".", ""]
moves = []
for c in ("exact", "manim", "a2"):
    ch = {k for k in b793 if col(old.get(k), c)[0] != col(new.get(k), c)[0]}
    fc = {k for k in b793 if k not in ch and col(old.get(k), c)[:2] != col(new.get(k), c)[:2]}
    rc = {k for k in b793 if col(old.get(k), c)[2] != col(new.get(k), c)[2]}
    L.append(f"**{c}:** verdict moves {split(ch)}; first class moves (same verdict) {split(fc)}; updater path moves "
             f"{split(rc)}.")
    for k in sorted(ch | fc):
        moves.append((c, k))
L += ["", f"**Re-derived lists.** The 605: {sf(still)} (was 605 [801]); left it: {split(s605 - still)}; joined it: "
      f"{split(still - s605)}. The 589: {sf(today)} (was 589 [783]); left it: {split(s589 - today)}; joined it: "
      f"{split(today - s589)}.", ""]
rmove = {k for k in b793 if k in route and route[k] != oroute.get(k)}
by_r = C.Counter(route.values())
L += [f"**Route split (exact clock):** " + ", ".join(f"{r or 'None'} {sf({k for k in route if route[k] == r})}"
                                                   for r in sorted(by_r, key=str)) +
      f"; moved {split(rmove)}" + ("" if not rmove else ": " + "; ".join(
          f"`{k}`{'*' if k in expo else ''} {oroute.get(k)} -> {route[k]}" for k in sorted(rmove))) + ".", "",
      f"The 8 [12] of the static exposure: verdict or route moved in {sf({k for _, k in moves} & expo | rmove & expo)}.",
      "", "Every scene whose verdict or first class moves, by column (30 fps -> own fps):", ""]
for c, k in moves:
    o, n = col(old.get(k), c), col(new.get(k), c)
    L.append(f"- {c}: `{k}`{'*' if k in expo else ''} ({grp(k)}, {fps.get(k)} fps): {o[0]} {o[1] or ''} -> "
             f"{n[0]} {n[1] or ''}".rstrip())
if not moves:
    L.append("- none")
L += ["", "Every scene that leaves or joins the 605 or the 589:", ""]
for k in sorted((s605 - still) | (still - s605) | (s589 - today) | (today - s589)):
    lines = rec.get(k) or []
    rat = [x for x in lines if x.get("t") == "ratio"]
    why = []
    if new.get(k, {}).get("exact", [None])[0] != "builds":
        why.append(f"exact {col(new.get(k), 'exact')[:2]}")
    if rat:
        why += [f"{t} {rat[0]['counts'][t]}" for t in DECIDED if rat[0]["counts"].get(t)]
        if any(lag_refused(x) for x in rat[0]["lag_glyph"]):
            why.append("refuse_lagged_glyphs")
    L.append(f"- `{k}`{'*' if k in expo else ''} ({fps.get(k)} fps): 605 {k in s605} -> {k in still}, 589 {k in s589} "
             f"-> {k in today}; {', '.join(why) or 'no ratio line'}")
if L[-1] == "":
    L.append("- none")
open(os.path.join(OUTDIR, "diff.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
