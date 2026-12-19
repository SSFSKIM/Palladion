"""The id()-reuse check on P1's PROPERTY_CONFLICT (M1 for V10 and C3, 2026-12-17), read from the census's own record
(census.jsonl, the census mirror's admit lines; nothing rerun). P1 records a conflict as (play frame, play index, class
of leaf a, class of leaf b, channels): two leaves of one play overlapping in time that both changed one channel of one
member, the member keyed by id() at sampled instants. A leaf whose interpolate rebuilds its mobject's submobjects
makes new members every frame, so a freed member's id can come back as another leaf's new member.

Per scene where PROPERTY_CONFLICT fires: each pair, and whether either side is a rebuilding class. The scenes it alone
refuses on exact (P1's outcome with PROPERTY_CONFLICT switched off builds) are listed with their pairs.

    python3 conflicts_check.py census.jsonl census-verdicts.jsonl ADMIT_SUMMARY.py OUT.md"""
import ast
import collections as C
import json
import os
import sys

RUN, VERD, ADS, OUT = sys.argv[1:5]
ns = {"__file__": os.path.abspath(ADS), "__name__": "admit_summary"}
SKIP = ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR", "cp[", "core_set")
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in SKIP):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome = ns["outcome"]
# classes whose interpolate replaces the mobject's submobjects each frame (CE 0.20.1): a number rebuilt from its value,
# or a subset shown by rebuilding the family
REBUILD = {"ChangeDecimalToValue", "ChangingDecimal", "ShowIncreasingSubsets", "ShowSubmobjectsOneByOne",
           "AddTextLetterByLetter", "RemoveTextLetterByLetter", "AddTextWordByWord", "TypeWithCursor",
           "UntypeWithCursor"}
# classes that rebuild only if the author's function does (an UpdateFromFunc whose function calls become)
MAYBE = {"UpdateFromFunc", "UpdateFromAlphaFunc"}
# not rebuilding: _MethodAnimation (.animate) and the other Transforms interpolate the family pointwise toward a target
# built once at begin (align_data may add members then, which the family keeps alive through the play); FadeIn,
# FadeOut, Indicate, Write, Create and Rotate likewise keep their members

files, verd = {}, {}
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
    verd[d["kept"]] = d


def sf(s):
    return f"{len(s)} [{sum(files.get(k, 1) for k in s)}]"


rows = {}
buf = []
for line in open(RUN):
    if '"t": "admit"' not in line and '"t": "unit"' not in line:
        continue
    try:
        d = json.loads(line)
    except ValueError:
        buf = []
        continue
    if d.get("t") == "admit":
        buf.append(d)
        continue
    k = "|".join((d["video"], d["unit"], d["only"][0]))
    if buf:
        rows[k] = buf[0]
    buf = []

fires, alone = {}, {}
kinds = C.Counter()
for k, a in rows.items():
    if k not in files:
        continue
    cs = a.get("conflicts") or []
    if not cs:
        continue
    lines = {p["play"]: p.get("line") for p in a.get("plays") or []}
    pairs = []
    for fr, q, ca, cb, ch in cs:
        kind = "rebuilding" if {ca, cb} & REBUILD else "maybe rebuilding" if {ca, cb} & MAYBE else "neither"
        kinds[kind] += 1
        pairs.append({"frame": fr, "play": q, "line": lines.get(q), "a": ca, "b": cb, "channels": ch, "kind": kind})
    fires[k] = pairs
    if outcome(a, "default")[0] == "refused" and outcome(a, "default", frozenset({"PROPERTY_CONFLICT"}))[0] == "builds":
        alone[k] = pairs
ex_alone = {k for k in alone if verd[k].get("exact", [None])[0] == "refused"}

L = ["# PROPERTY_CONFLICT and id() reuse (read from census.jsonl, the census mirror)", "",
     f"Scenes where PROPERTY_CONFLICT fires: {sf(fires)}; pairs recorded (20 a scene at most): "
     f"{sum(len(v) for v in fires.values())}: either side a rebuilding class {kinds['rebuilding']}, either side a class "
     f"that rebuilds only if the author's function does {kinds['maybe rebuilding']}, neither {kinds['neither']}.",
     f"Scenes refused only by it (P1's outcome on the default clock builds with it switched off): {sf(alone)}; of those "
     f"refused on exact in the settled verdicts: {sf(ex_alone)}.", "",
     "What the record does not keep: the conflicting member's id, and so whether it is a submobject made during the "
     "play; the play's line where the play holds no suspender (P1's `plays` keeps only those).", "",
     "## The scenes it alone refuses", ""]
for k in sorted(alone):
    L.append(f"- `{k}` ({files.get(k, 1)} files; exact {verd[k].get('exact', [None])[0]}):")
    for p in alone[k]:
        L.append(f"  - play {p['play']} frame {p['frame']} line {p['line'] or 'not kept'}: {p['a']} and {p['b']} on "
                 f"{', '.join(p['channels'])} ({p['kind']})")
by_pair = C.Counter((p["a"], p["b"], p["kind"]) for v in fires.values() for p in v)
L += ["", "## Every pair, by classes (pairs)", ""] + [f"- {a} and {b} ({kind}): {n}" for (a, b, kind), n in
                                                    by_pair.most_common()]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L[:12]))
