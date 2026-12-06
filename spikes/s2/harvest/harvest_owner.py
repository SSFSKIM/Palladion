#!/usr/bin/env python3
"""Harvest the owner's Manim CE videos: Tex cache (.tex) + chapter scripts -> owner.jsonl.

Output stays OUTSIDE the repository (owner material must never be committed).
Usage: python3 -I harvest_owner.py [--root ~/.local/share/palladion-manim-ref]
                                    [--out ~/.local/share/palladion-spikes/s2/corpus]
"""
import argparse, json, os, sys, warnings
warnings.simplefilter("ignore", SyntaxWarning)
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import texextract as tx

ap = argparse.ArgumentParser()
ap.add_argument("--root", default=os.path.expanduser("~/.local/share/palladion-manim-ref"))
ap.add_argument("--out", default=os.path.expanduser("~/.local/share/palladion-spikes/s2/corpus"))
a = ap.parse_args()
root = Path(a.root)
out = Path(a.out)
repo = Path(__file__).resolve().parents[3]
assert not out.resolve().is_relative_to(repo), "owner corpus must not be written into the repo"
out.mkdir(parents=True, exist_ok=True)

C = tx.Corpus()
stats = Counter()
chapters = sorted(p for p in root.iterdir() if p.is_dir() and not p.name.startswith("_"))

# 1. Tex cache: every .tex under <chapter>/ (media/Tex, repair/media/Tex, media_a/Tex, ...).
#    Manim names cache files by content hash, so a (chapter, filename) pair is one rendered
#    string; copies of the same file in a chapter's repair/ or fork dirs count once.
seen_cache = set()
for ch in chapters:
    for f in map(Path, tx.walk(ch, ".tex")):
        stats["cache_files"] += 1
        k = (ch.name, f.name)
        if k in seen_cache:
            stats["cache_files_dup_in_chapter"] += 1
            continue
        seen_cache.add(k)
        text = f.read_text(errors="replace")
        if "\\begin{document}" not in text:
            stats["cache_not_document"] += 1
            continue
        recs, pkgs, macros = tx.parse_cache_tex(text)
        if not recs:
            stats["cache_no_math"] += 1
        for s, line, extra in recs:
            if C.add(s, "owner-cache", {"repo": "palladion-manim-ref", "path": str(f.relative_to(root)), "line": line},
                     extra, pkgs, macros, cache=True):
                stats["cache_strings"] += 1

# 2. Scripts: every .py under <chapter>/source (top level, repair/, patch/, forks/);
#    files with identical content are harvested once.
seen_py = set()
skipped = Counter()
for ch in chapters:
    src_dir = ch / "source"
    if not src_dir.is_dir():
        continue
    for f in map(Path, tx.walk(src_dir, ".py")):
        if "media" in f.relative_to(src_dir).parts:
            continue
        b = f.read_bytes()
        h = tx.sha1(b)
        stats["py_files"] += 1
        if h in seen_py:
            stats["py_files_dup"] += 1
            continue
        seen_py.add(h)
        src = b.decode("utf-8", "replace")
        flavor = tx.classify(src) or "ce"   # helper modules (style.py) import manim indirectly
        try:
            items, sk = tx.harvest_script(src, flavor)
        except SyntaxError:
            stats["py_syntax_error"] += 1
            continue
        skipped.update(sk)
        for s, line, extra in tx.expand(items):
            if C.add(s, "owner-script", {"repo": "palladion-manim-ref", "path": str(f.relative_to(root)), "line": line}, extra):
                stats["script_strings"] += 1

rows = C.write(out / "owner.jsonl")
summary = {"stats": dict(stats), "script_skipped_args": dict(skipped), "by_kind": C.stats(),
           "distinct_total": len(rows),
           "with_preamble_packages": Counter(p for r in rows for p in r.get("preamble_packages", [])),
           "with_preamble_macros": sum(1 for r in rows if r.get("preamble_macros")),
           "text_ce": sum(1 for r in rows if r.get("text_ce"))}
(out / "owner-summary.json").write_text(json.dumps(summary, indent=1))
print(json.dumps(summary, indent=1))
