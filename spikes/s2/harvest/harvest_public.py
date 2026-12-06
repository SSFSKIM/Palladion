#!/usr/bin/env python3
"""Harvest literal LaTeX math strings from the public clones listed in repos.txt.

Usage: python3 -I harvest_public.py      (after: bash clone_public.sh)
Writes spikes/s2/corpus/public.jsonl, public-summary.json (repos + SHAs + skip counts).
"""
import json, sys, warnings
from collections import Counter, defaultdict
from pathlib import Path

warnings.simplefilter("ignore", SyntaxWarning)
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import texextract as tx
import units

out = Path(__file__).resolve().parents[1] / "corpus"
out.mkdir(exist_ok=True)
C = tx.Corpus()
ustats = Counter()
skipped = {"ce": Counter(), "gl": Counter()}
per_repo = defaultdict(lambda: {"units_ce": 0, "units_gl": 0, "strings": 0, "distinct": set()})
repos = units.read_repos()
AI = {r for r, tags in units.read_repos(with_tags=True) if "ai" in tags}
human_keys = {"ce": set(), "gl": set()}
ai_keys = set()
for u in units.public_units(repos, ustats):
    fl = u["flavor"]
    items, sk = tx.harvest_script(u["src"], fl)
    skipped[fl].update(sk)
    r = per_repo[u["repo"]]
    r["units_" + fl] += 1
    for s, line, extra in tx.expand(items):
        if C.add(s, "public-" + fl, {"repo": u["repo"], "path": u["path"], "line": u["line0"] + line - (1 if u["line0"] else 0)}, extra):
            r["strings"] += 1
            k = tx.norm_key(s)
            r["distinct"].add(k)
            if u["repo"] in AI:
                ai_keys.add(k)
            else:
                human_keys[fl].add(k)

human_all = human_keys["ce"] | human_keys["gl"]
for k, d in C.e.items():
    if k not in human_all:
        d["ai_only"] = True   # seen only in repos tagged `ai` (agent-authored scenes)
rows = C.write(out / "public.jsonl")
repo_info = []
for repo in repos:
    r = per_repo.get(repo)
    repo_info.append({"repo": repo, "sha": units.repo_sha(repo), "ai": repo in AI,
                      **({k: (len(v) if isinstance(v, set) else v) for k, v in r.items()} if r else {"strings": 0})})
summary = {"by_kind": C.stats(), "distinct_total": len(rows),
           "distinct_ce_only_or_both": sum(1 for d in rows if "public-ce" in d["kinds"]),
           "distinct_ce_human_repos": len(human_keys["ce"]), "distinct_gl_human_repos": len(human_keys["gl"]),
           "distinct_ai_only": sum(1 for d in rows if d.get("ai_only")),
           "unit_stats": dict(ustats), "skipped_args": {k: dict(v) for k, v in skipped.items()},
           "text_ce": sum(1 for d in rows if d.get("text_ce")), "repos": repo_info}
(out / "public-summary.json").write_text(json.dumps(summary, indent=1))
print(json.dumps({k: v for k, v in summary.items() if k != "repos"}, indent=1))
for r in sorted(repo_info, key=lambda r: -r.get("distinct", 0)):
    print(f'{r["repo"]:50s} ce={r.get("units_ce",0):5d} gl={r.get("units_gl",0):5d} strings={r["strings"]:6d} distinct={r.get("distinct",0)}')
