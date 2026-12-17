"""Splits the cut's newly refused scenes by where their refused reads are made (the run 4 figures in README.md).

    python3 split.py playreads.jsonl > author-refused.json

A read's site is the scene file and line that called it, or `library` where the caller is CE's own code (a read the
SDK compiles away unless an author's call made it, e.g. `next_to`). `scene_checks.py` is the QA checker bundled with
each reference scene; translations do not carry it, so its reads are no SDK exposure. A scene counts as an author
exposure where a refused read is made at a scene site other than the checker. Each scene's record keeps up to 20
refused reads, so the author count is a lower bound."""
import collections
import json
import sys

author, checker_only, library_only, wrong = {}, [], [], set()
for line in open(sys.argv[1]):
    d = json.loads(line)
    if d.get("t") != "playreads" or d.get("got") not in ("wrong", "right", "unclassified"):
        continue
    k = f"{d['video']}|{d['unit']}|{d['scene']}"
    sites = d.get("newly_sites") or []
    scene = [s for s in sites if s != "library" and "scene_checks.py" not in s]
    if scene:
        author[k] = {"sites": scene, "first": {x: d["newly_first"].get(x) for x in ("read", "obj", "at", "wrong")},
                     "play_at": (d["newly_first"].get("why") or {}).get("play_at"),
                     "leaves": [l[:2] + l[3:] for l in (d["newly_first"].get("why") or {}).get("leaves") or []]}
        if d.get("got") == "wrong":
            wrong.add(k)
    elif any("scene_checks.py" in s for s in sites):
        checker_only.append(k)
    else:
        library_only.append(k)
files = sorted({k.rsplit("|", 1)[0] for k in author})
print(json.dumps({"author": author, "author_files": files, "author_wrong_first_read": sorted(wrong),
                  "checker_only": len(checker_only), "library_only": len(library_only)}, indent=1))
print(f"author {len(author)} scenes in {len(files)} files (first read wrong {len(wrong)}); checker only "
      f"{len(checker_only)}; library only {len(library_only)}", file=sys.stderr)
