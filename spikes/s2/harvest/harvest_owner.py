#!/usr/bin/env python3
"""Harvest the owner's Manim CE videos: Tex cache (.tex) + chapter scripts -> owner.jsonl.

Output stays OUTSIDE the repository (owner material must never be committed).
Usage: python3 -I harvest_owner.py   (OWNER_ROOT / S2 env vars override the default roots)
"""
import json, os, sys, warnings
from collections import Counter, defaultdict
from pathlib import Path

warnings.simplefilter("ignore", SyntaxWarning)
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import texextract as tx
import units

root = units.OWNER_ROOT
out = units.S2 / "corpus"
repo = Path(__file__).resolve().parents[3]
assert not out.resolve().is_relative_to(repo), "owner corpus must not be written into the repo"
out.mkdir(parents=True, exist_ok=True)

C = tx.Corpus()
stats = Counter()
per_video = defaultdict(Counter)
chapters = units.owner_chapters()

# 1. Tex cache: every .tex under <chapter>/ (media/Tex, repair/media/Tex, media_a/Tex, ...),
#    symlinked source/ dirs followed. A file is read once per real path; Manim names cache files
#    by content hash, so within a chapter a filename is one rendered string (copies in repair/
#    or fork dirs count once).
seen_real, seen_cache = set(), set()
for ch in chapters:
    for f in map(Path, tx.walk(ch, ".tex")):
        real = os.path.realpath(f)
        if real in seen_real:
            stats["cache_dup_realpath"] += 1
            continue
        seen_real.add(real)
        text = f.read_text(errors="replace")
        if "\\begin{document}" not in text:
            stats["tex_not_document"] += 1
            continue
        stats["cache_files_read"] += 1
        per_video[ch.name]["tex_files"] += 1
        k = (ch.name, f.name)
        if k in seen_cache:
            stats["cache_dup_in_chapter"] += 1
            continue
        seen_cache.add(k)
        recs, pkgs, macros = tx.parse_cache_tex(text)
        if not recs:
            stats["cache_no_math"] += 1
        for s, line, extra in recs:
            if C.add(s, "owner-cache", {"repo": "palladion-manim-ref", "path": str(f.relative_to(root)), "line": line},
                     extra, pkgs, macros, cache=True):
                C.e[tx.norm_key(s)].setdefault("tex_file", str(f))
                stats["cache_strings"] += 1
                per_video[ch.name]["cache_strings"] += 1

# 2. Scripts (units.owner_units: all source/**.py but scene_checks.py, deduped).
skipped, ust = Counter(), Counter()
for u in units.owner_units(ust):
    items, sk = tx.harvest_script(u["src"], u["flavor"])
    skipped.update(sk)
    for s, line, extra in tx.expand(items):
        if C.add(s, "owner-script", {"repo": "palladion-manim-ref", "path": u["path"], "line": line}, extra):
            stats["script_strings"] += 1
            per_video[u["chapter"]]["script_strings"] += 1

rows = C.write(out / "owner.jsonl")
vids = [c.name for c in chapters]
summary = {"stats": dict(stats), "script_units": dict(ust), "script_skipped_args": dict(skipped),
           "by_kind": C.stats(), "distinct_total": len(rows),
           "videos": len(vids),
           "folders_not_in_index": sorted(p.name for p in root.iterdir() if p.is_dir() and not p.name.startswith("_")
                                          and p not in chapters),
           "videos_with_strings": sum(1 for v in vids if per_video[v]["cache_strings"] or per_video[v]["script_strings"]),
           "videos_with_cache_strings": sum(1 for v in vids if per_video[v]["cache_strings"]),
           "videos_without_tex_files": [v for v in vids if not per_video[v]["tex_files"]],
           "with_preamble_packages": Counter(p for r in rows for p in r.get("preamble_packages", [])),
           "with_preamble_macros": sum(1 for r in rows if r.get("preamble_macros")),
           "text_ce": sum(1 for r in rows if r.get("text_ce")),
           "per_video": {v: dict(per_video[v]) for v in vids}}
(out / "owner-summary.json").write_text(json.dumps(summary, indent=1))
print(json.dumps({k: v for k, v in summary.items() if k != "per_video"}, indent=1))
