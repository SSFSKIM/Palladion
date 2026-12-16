#!/usr/bin/env python3
"""LaTeX's own lines for the owner's paragraph boxes: the fixture `paragraph_lines.jsonl`.

    python3 rust/palladion_typeset/corpus/paragraph_lines.py [OUT]

Reads every `Tex` the reference set compiled (as `owner_coverage.py harvest` does) whose
source holds a `\\parbox` or a `minipage`, sets each as the author wrote it in real LaTeX
under the pinned Manim's template (`\\setbox0\\hbox{…}\\showbox0`, in `latex` on the PATH),
and writes one line per distinct source: the source, the box's width, height and depth,
and each line's baseline (from the box's top), natural width, the width of what it holds
less its glue, and the letters and digits it spells (from cmr, cmmi and the text
encodings; a ligature as its letters; a discretionary's lists not). The test
`paragraph::tests::line_breaks_land_where_latexs_do` sets the same sources and compares.
OUT defaults to the fixture beside this file. Exits 77 (skipped) without the reference
set or LaTeX.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import owner_coverage as oc  # noqa: E402

TEMPLATE = r"""\documentclass[preview]{standalone}
\usepackage[english]{babel}
\usepackage{amsmath}
\usepackage{amssymb}
\begin{document}
\showboxdepth=10000 \showboxbreadth=1000000
\setbox0\hbox{%s}
\showbox0
\end{document}
"""
FONT = re.compile(r"^(\.+)\\([A-Za-z0-9]+/[^ ]+) (.+?)(?: \(ligature (.*)\))?$")
BOX = re.compile(r"^(\.*)\\(hbox|vbox)\((-?[\d.]+)\+(-?[\d.]+)\)x(-?[\d.]+)")
GLUE = re.compile(r"^(\.+)\\glue(?:\(\\(\w+)\))? (-?[\d.]+)(?: plus (-?[\d.]+)(fil+)?)?(?: minus (-?[\d.]+))?")
KERN = re.compile(r"^(\.+)\\kern ?(-?[\d.]+)")
SET = re.compile(r"glue set (- )?([\d.]+)(fil+)?")


def sources() -> list[str]:
    """The distinct sources, in the reference set's order, that hold a paragraph box."""
    seen: dict[str, None] = {}
    for v in sorted(p for p in oc.REF.iterdir() if p.is_dir() and not p.name.startswith("_")):
        for dp, _, files in os.walk(v, followlinks=True):
            if os.path.basename(dp) != "Tex":
                continue
            for name in sorted(files):
                if not name.endswith(".tex"):
                    continue
                text = (Path(dp) / name).read_text(errors="replace")
                if "\\begin{document}" not in text:
                    continue
                body = text.split("\\begin{document}", 1)[1].rsplit("\\end{document}", 1)[0].strip("\n")
                lines = body.split("\n")
                m = re.fullmatch(r"\\begin\{([^}]*)\}(.*)", lines[0].strip())
                env = None
                if m and len(lines) >= 3 and lines[-1].strip().startswith("\\end{" + m.group(1) + "}"):
                    env, body = m.group(1) + m.group(2), "\n".join(lines[1:-1])
                if (env or "").split("}")[0] in oc.MATH_ENVS:
                    continue
                src = "".join(oc.parts_of(body))
                if "\\parbox" in src or "\\begin{minipage}" in src:
                    seen.setdefault(src)
    return list(seen)


def parse(log: str) -> tuple[dict, list[dict]]:
    """The first \\vbox of `\\showbox0`'s listing: its size and its lines."""
    rows = []
    for r in log[log.index("> \\box0=") :].split("\n")[1:]:
        if r.startswith("!") or not r.strip():
            break
        rows.append(r)
    k = next(k for k, r in enumerate(rows) if (m := BOX.match(r)) and m.group(2) == "vbox")
    m = BOX.match(rows[k])
    depth = len(m.group(1))
    box = {"width": float(m.group(5)), "height": float(m.group(3)), "depth": float(m.group(4))}
    lines, y, cur, disc = [], 0.0, None, None
    for r in rows[k + 1 :]:
        dots = len(r) - len(r.lstrip("."))
        if dots <= depth:
            break
        if disc is not None and (dots > disc or r[dots:].startswith("|")):
            continue
        disc = dots if r[dots:].startswith("\\discretionary") else None
        if dots == depth + 1:
            if b := BOX.match(r):
                y += float(b.group(3))
                gs = SET.search(r)
                cur = {"baseline": round(y, 5), "text": "", "width": float(b.group(5)),
                       "set": (-1 if gs.group(1) else 1) * float(gs.group(2)) if gs else 0.0,
                       "order": len(gs.group(3)) - 2 if gs and gs.group(3) else 0,
                       "glue": 0.0, "stretch": [0.0, 0.0, 0.0], "shrink": 0.0, "math": False}
                lines.append(cur)
                y += float(b.group(4))
            elif g := GLUE.match(r):
                y += float(g.group(3))
            elif kk := KERN.match(r):
                y += float(kk.group(2))
            continue
        if cur is None:
            continue
        if dots == depth + 2:
            if r[dots:].startswith("\\mathon"):
                cur["math"] = True
            elif r[dots:].startswith("\\mathoff"):
                cur["math"] = False
            elif (g := GLUE.match(r)) and not cur["math"]:
                cur["glue"] += float(g.group(3))
                if g.group(4):
                    cur["stretch"][len(g.group(5)) - 2 if g.group(5) else 0] += float(g.group(4))
                if g.group(6):
                    cur["shrink"] += float(g.group(6))
        f = FONT.match(r)
        if f and f.group(2).split("/")[0] in ("OT1", "OML", "T1"):
            ch = f.group(4) if f.group(4) is not None else (f.group(3) if len(f.group(3)) == 1 else "")
            cur["text"] += "".join(c for c in ch if c.isascii() and c.isalnum())
    out = []
    for l in lines:
        if l["set"] > 0:
            nat = l["width"] - l["set"] * l["stretch"][l["order"]]
        else:
            nat = l["width"] - l["set"] * l["shrink"]
        out.append({"text": l["text"], "baseline": l["baseline"], "natural": round(nat, 4),
                    "pieces": round(nat - l["glue"], 4)})
    return box, out


def main(argv: list[str]) -> int:
    if not oc.REF.is_dir() or not shutil.which("latex"):
        print("paragraph_lines.py: no reference set or no latex; skipped")
        return 77
    out = Path(argv[1]) if len(argv) > 1 else Path(__file__).resolve().parent / "paragraph_lines.jsonl"
    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        for n, src in enumerate(sources()):
            rid = f"p{n:03d}"
            (Path(tmp) / f"{rid}.tex").write_text(TEMPLATE % src)
            subprocess.run(["latex", "-interaction=nonstopmode", f"{rid}.tex"], cwd=tmp, capture_output=True)
            log = (Path(tmp) / f"{rid}.log").read_text(errors="replace")
            errors = [l for l in log.split("\n") if l.startswith("! ") and l != "! OK."]
            if errors:
                sys.exit(f"{rid}: LaTeX reports {errors[0]}")
            # TeX wraps its log at 79 characters
            box, lines = parse(re.sub(r"(?m)^(.{79})\n", r"\1", log))
            rows.append({"id": rid, "tex": src, "box": box, "lines": lines})
    with open(out, "w") as fh:
        for r in rows:
            fh.write(json.dumps(r, ensure_ascii=False) + "\n")
    print(f"{len(rows)} paragraph boxes -> {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
