"""The whole-set census's population and its units (M1 for V10, 2026-12-16).

The population is glyphs_all.py's (counts/glyphs_all.py at 61c946952, its enumerator executed here by AST, unchanged):
every class whose class chain in its file defines construct, in every .py file under each INDEX.md video's source/,
media/ skipped; distinct scenes are the union of copies.py's rules (i) and (ii) as glyphs_all.py unions them. Each
distinct scene keeps its latest copy as copies.py keeps one (the file's mtime in the reference set; ties patch/ over
repair/ over the base file, then the path), and that copy is the scene's one unit.

    python3 census_pick.py REFROOT glyphs_all.py OUTDIR
Writes OUTDIR/population.json ({"entries": [[v, u, s, root_key]...], "kept": {root_key: [v, u, s]}, "unparsed": n})
and OUTDIR/pick.json ([[v, u, [s]], ...], one per distinct scene, in a fixed order)."""
import ast
import json
import os
import sys

REFROOT, GA, OUTDIR = sys.argv[1:4]
os.makedirs(OUTDIR, exist_ok=True)
tree = ast.parse(open(GA).read())
ns = {"REFROOT": REFROOT, "__name__": "glyphs_all"}
on = False
for n in tree.body:
    seg = ast.unparse(n)
    if isinstance(n, (ast.Import, ast.ImportFrom)):
        exec(compile(ast.Module([n], []), GA, "exec"), ns)
        continue
    if isinstance(n, ast.Assign) and seg.startswith("names = "):
        on = True
    if isinstance(n, ast.Assign) and seg.startswith("p1 = "):
        break
    if on:
        exec(compile(ast.Module([n], []), GA, "exec"), ns)
entries, find, comps = ns["entries"], ns["find"], ns["comps"]
kind = lambda u: "patch" if "patch/" in u else "repair" if "repair/" in u else "base"  # noqa: E731
rank = {"patch": 2, "repair": 1, "base": 0}


def mt(k):
    return os.path.getmtime(os.path.join(REFROOT, k[0], "source", k[1]))


kept = {}
for r, g in comps.items():
    kept["|".join(r)] = list(max(g, key=lambda k: (mt(k), rank[kind(k[1])], k[1])))
pop = {"entries": [list(k) + ["|".join(find(k))] for k, _, _ in entries], "kept": kept,
       "unparsed": ns["unparsed"], "files": ns["nfiles"]}
json.dump(pop, open(os.path.join(OUTDIR, "population.json"), "w"))
pick = sorted([v, u, [s]] for v, u, s in kept.values())
json.dump(pick, open(os.path.join(OUTDIR, "pick.json"), "w"))
print(f"entries {len(entries)}, distinct {len(comps)}, units {len(pick)}, files parsed {ns['nfiles']}, "
      f"unparsed {ns['unparsed']}")
