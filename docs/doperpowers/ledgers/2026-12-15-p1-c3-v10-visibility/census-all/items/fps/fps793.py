"""Each exact-pass scene's own frame rate (M1 for V10, C3, 2026-12-17), a static shape match, not a run: for every file of
each of the 793 [1,032] (population.json entries, grouped to the kept file the census ran), own_fps.py's `calls()`
(taken by AST, unchanged, as mkfpsmap.py does) on its video's render_commands.txt: the fps of the last full-render manim
call naming the scene, else of the last naming none, else none (no such call). The source file is also searched for a
frame_rate assignment (`config.frame_rate =`, `config["frame_rate"] =`, `frame_rate=` in a tempconfig or config
dict), which overrides the CLI and settle() alike. fps-map.json's coverage of these scenes is reported.

    python3 -I fps793.py own_fps.py REF_ROOT population.json census-verdicts.jsonl fps-map.json OUT.jsonl"""
import ast
import collections as C
import json
import os
import re
import shlex
import sys

OWN, REF, POP, VERD, FMAP, OUT = sys.argv[1:7]
ns = {"re": re, "shlex": shlex, "os": os, "RC": REF, "Q": {"l": 15, "m": 30, "h": 60, "p": 60, "k": 60}}
for n in ast.parse(open(OWN).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "calls":
        exec(compile(ast.Module([n], []), OWN, "exec"), ns)
calls = ns["calls"]
builds = set()
for line in open(VERD):
    d = json.loads(line)
    if d.get("exact", [None])[0] == "builds":
        builds.add(d["kept"])
pop = json.load(open(POP))
fmap = json.load(open(FMAP))
RATE = re.compile(r"""(config\s*(\.\s*frame_rate|\[\s*['"]frame_rate['"]\s*\])\s*=(?!=)|['"]frame_rate['"]\s*:|frame_rate\s*=\s*\d)""")
cache, src_cache, rows = {}, {}, {}
for e in pop["entries"]:
    kept = "|".join(pop["kept"][e[3]])
    if kept not in builds:
        continue
    v, u, s = e[0], e[1], e[2]
    if v not in cache:
        cache[v] = calls(v)
    cs = cache[v]
    named = [f for toks, f in cs or [] if s in toks]
    bare = [f for toks, f in cs or [] if not any(re.fullmatch(r"S\d+\w*|[A-Z]\w*Scene\w*", t) for t in toks)]
    f = named[-1] if named else bare[-1] if bare else None
    p = os.path.join(REF, v, "source", u)
    if p not in src_cache:
        try:
            src_cache[p] = sorted({m.group(0).strip() for m in RATE.finditer(open(p, errors="replace").read())})
        except OSError:
            src_cache[p] = None
    r = rows.setdefault(kept, {"scene": kept, "files": []})
    r["files"].append({"file": "|".join(e[:3]), "kept": "|".join(e[:3]) == kept, "fps": f,
                       "how": "no render_commands.txt" if cs is None else "named" if named else "bare" if bare else "none",
                       "source_rate": src_cache[p], "in_fps_map": "|".join(e[:3]) in fmap})
assert set(rows) == builds, (len(rows), len(builds))
cnt, cov = C.Counter(), C.Counter()
with open(OUT, "w") as fo:
    for k in sorted(rows):
        r = rows[k]
        kf = next(x for x in r["files"] if x["kept"])
        r["fps"] = kf["fps"] if kf["fps"] is not None else 30
        r["fps_how"] = kf["how"]
        r["files_agree"] = len({x["fps"] for x in r["files"]}) == 1
        r["source_rate"] = sorted({y for x in r["files"] for y in (x["source_rate"] or [])})
        fo.write(json.dumps(r) + "\n")
        cnt[(r["fps"], r["fps_how"])] += 1
        cov[kf["in_fps_map"]] += 1
print("scenes", len(rows), "by (fps, how):", dict(cnt))
print("kept file in fps-map.json:", dict(cov))
print("files disagree:", sum(not r["files_agree"] for r in rows.values()),
      "; a frame_rate assignment in source:", sum(bool(r["source_rate"]) for r in rows.values()))
