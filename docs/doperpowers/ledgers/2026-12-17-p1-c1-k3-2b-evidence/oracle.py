#!/usr/bin/env python3
"""LaTeX's lines for each frozen case, from the file Manim compiled (local: reads the
reference set in place and runs `latex` from the PATH).

    python3 oracle.py FROZEN_JSONL > latex.jsonl

Each case's cache file is set as it stands, with `\\tracingoutput` added before
`\\begin{document}`, and the shipped page is read: the paragraph's lines are the
`\\hbox`es of the environment's vertical list (three levels down: the page, the
preview box, its list). Per line: height, depth, its baseline from the list's top
(each box's height and depth and each glue's and kern's natural size in turn), its
natural width (the set width less what its fil glue took, or the width when nothing
was stretched), and the letters and digits of its text fonts outside mathematics, a
ligature as its letters. When the paragraph's one line holds a `\\parbox` or a
`minipage`, `box` holds that box's width and its lines, read the same way."""
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

REF = Path(os.environ.get("PALLADION_MANIM_REF", Path.home() / ".local/share/palladion-manim-ref"))
BOX = re.compile(r"^(\.*)\\([hv])box\((-?[\d.]+)\+(-?[\d.]+)\)x(-?[\d.]+)(?:, glue set (- )?([\d.]+)(fil+)?)?")
GLUE = re.compile(r"^\.*\\glue(?:\(\\\w+\))? (-?[\d.]+)")
KERN = re.compile(r"^\.*\\kern ?(-?[\d.]+)")
CH = re.compile(r"^\.*\\(?:OT1|T1)/\S+ (.+?)(?: \(ligature (.*)\))?$")


def find(ref: str) -> Path:
    video, name = ref.split("/")
    hits = list((REF / video).rglob(f"Tex/{name}.tex"))
    return hits[0]


def dots(r: str) -> int:
    return len(r) - len(r.lstrip("."))


def lines_in(rows: list[str], depth: int) -> list[dict]:
    """The lines of a vertical list whose members are at `depth`: each `\\hbox` member with
    its baseline (each member's height and depth and each glue's and kern's natural size in
    turn, from the list's top), natural width and text: the letters and digits of its own
    characters (not those of a box inside it), outside mathematics. A line that starts
    inside a formula has lost the formula's `\\mathon` to the break (TeX discards it there),
    so a `\\mathoff` with no `\\mathon` before it on the line closes a formula that held
    everything before it."""
    lines, y = [], 0.0
    cur, chars, inmath = None, [], False
    for r in rows:
        d = dots(r)
        if d == 0:  # the rest of a row the log wrapped
            continue
        if d < depth:
            break
        if d == depth:
            if cur is not None:
                cur["text"] = "".join(c for c, m in chars if not m)
                cur = None
            m = BOX.match(r)
            if m:
                h, dp = float(m.group(3)), float(m.group(4))
                y += h
                if m.group(2) == "h":
                    cur = {"h": h, "d": dp, "w": float(m.group(5)), "baseline": round(y, 5),
                           "shrink": bool(m.group(6)), "set": float(m.group(7) or 0), "order": m.group(8) or "",
                           "fils": 0, "rows": []}
                    lines.append(cur)
                    chars, inmath = [], False
                y += dp
                continue
            g = GLUE.match(r) or KERN.match(r)
            if g:
                y += float(g.group(1))
            continue
        if cur is None:
            continue
        cur["rows"].append(r)
        if d != depth + 1:
            continue
        if r[d:].startswith("\\glue") and "plus 1.0fil" in r:
            cur["fils"] += 1
        if r[d:].startswith("\\mathon"):
            inmath = True
        elif r[d:].startswith("\\mathoff"):
            if not inmath:
                chars = [(c, True) for c, _ in chars]
            inmath = False
        m = CH.match(r)
        if m:
            t = m.group(2) if m.group(2) is not None else m.group(1)
            chars.extend((ch, inmath) for ch in t if ch.isalnum())
    if cur is not None:
        cur["text"] = "".join(c for c, m in chars if not m)
    # an empty line (a list's label box alone) is no line of text
    lines = [ln for ln in lines if ln["h"] or ln["d"]]
    for ln in lines:
        if ln["order"] == "fil" and ln["fils"]:
            ln["natural"] = round(ln["w"] - ln["set"] * ln["fils"], 5)
        else:
            ln["natural"] = ln["w"]
    return lines


def lines_of(log: str, boxed: bool) -> dict:
    """The environment's lines (three levels down: the page, the preview box, its list),
    and, when its one line holds a `\\parbox` or `minipage` (a `\\vbox` of lines), the box's
    lines."""
    rows = log.split("Completed box being shipped out", 1)[1].split("\n")
    k = next(k for k, r in enumerate(rows) if dots(r) == 2 and r[2:].startswith("\\vbox"))
    top = lines_in(rows[k + 1:], 3)
    out = {"lines": top, "box": None}
    for ln in top if boxed else ():
        inner = [k for k, r in enumerate(ln["rows"]) if dots(r) == 4 and BOX.match(r) and BOX.match(r).group(2) == "v"]
        if len(inner) == 1:
            k = inner[0]
            sub = lines_in(ln["rows"][k + 1:], 5)
            if sub:
                out["box"] = {"width": float(BOX.match(ln["rows"][k]).group(5)), "lines": sub}
    for ln in top + (out["box"]["lines"] if out["box"] else []):
        del ln["rows"]
    return out


def main() -> int:
    work = Path(tempfile.mkdtemp(prefix="k3-2b-oracle-"))
    for line in open(sys.argv[1]):
        c = json.loads(line)
        t = find(c["ref"]).read_text().replace(
            "\\begin{document}", "\\showboxdepth=10000 \\showboxbreadth=1000000 \\tracingoutput=1 "
            "\\tracingonline=0\n\\begin{document}", 1)
        (work / "c.tex").write_text(t)
        subprocess.run(["nice", "-n", "10", "latex", "-interaction=nonstopmode", "c.tex"], cwd=work,
                       capture_output=True)
        log = (work / "c.log").read_text(errors="replace")
        if "Completed box being shipped out" not in log or "\n! " in log:
            err = next((r for r in log.split("\n") if r.startswith("! ")), "")
            print(json.dumps({"id": c["id"], "ok": False, "error": err}), flush=True)
            continue
        print(json.dumps({"id": c["id"], "ok": True, **lines_of(log, "\\parbox" in c["source"] or "\\begin{minipage}" in c["source"])}), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
