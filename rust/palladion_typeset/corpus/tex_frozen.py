#!/usr/bin/env python3
"""K3 2b's frozen case set (`tex-frozen.jsonl`) and Manim's groups for it (local only).

    python3 rust/palladion_typeset/corpus/tex_frozen.py BEFORE_JSON [OUT_DIR]

Each case is a full Manim `Tex` as the reference set compiled it: every cache file
(`**/Tex/*.tex`, Manim's name for it is its content's hash) under the pinned template, in
an environment that is not a math one, with Manim's own part markers. A case keeps the
file's environment as Manim writes it (`center`, `""` for `tex_environment=None`,
`minipage}{14.5cm`), its source with every `\\special` taken out and its newlines kept,
the byte offsets the specials stood at (`markers`), and what that file was compiled
from: the parts (`parts`, Manim's `tex_strings` after its `{{ }}` split) and the
isolated strings (`isolate`, the `substrings_to_isolate` and colour keys that matched:
the file cannot tell the two apart, and only a matching one makes a group). The cases
are, in `sets`:

- `before300`: the 300 strings of the design note's before-table (BEFORE_JSON, the
  measure's own record: each `tex` is a string's parts joined), each the variant in
  `center` if there is one;
- `boxes53`: every distinct string holding a `\\parbox` or a `minipage`, the 53 of
  `paragraph_lines.jsonl`;
- `marker`: every distinct (source, environment, markers) with a part marker between two
  letters (inside a word) or an isolated group (a colour key or an isolate).

Writes OUT_DIR/tex-frozen.jsonl (the lines `pld-typeset-corpus items` and `canon` read,
the extra fields ignored) and OUT_DIR/manim-frozen-groups.json: for each case, the glyphs
of the SVG dvisvgm made of that file (`<use>` and `<rect>`, in document order), each as
[the part whose group holds it, its ink centre x, y] in Manim's units at font size 48
(0.05 per SVG unit, y up) with the whole on its ink centre, as Manim centres a `Tex`; the
ink is the hull of every outline point and control point, as Manim's bounding box is.
OUT_DIR defaults to this directory (the corpus) and the SDK tests' directory
respectively. Exits 77 (skipped) without the reference set.
"""
from __future__ import annotations

import json
import os
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
REF = Path(os.environ.get("PALLADION_MANIM_REF", Path.home() / ".local/share/palladion-manim-ref"))
TEMPLATE = ("\\documentclass[preview]{standalone}\n\\usepackage[english]{babel}\n"
            "\\usepackage{amsmath}\n\\usepackage{amssymb}\n")
MATH_ENVS = {"align", "align*", "equation", "equation*", "gather", "gather*", "multline", "multline*",
             "eqnarray", "eqnarray*", "flalign", "flalign*", "alignat", "alignat*", "math", "displaymath"}
SPECIAL = re.compile(r"\\special\{dvisvgm:raw (?:<g id='unique(\d{3})(substring)?'>|(</g>))\}")
# a template may add packages (mhchem, mathrsfs), which leave text as it was set
PACKAGE = re.compile(r"(?:\\usepackage(?:\[[^]]*\])?\{[A-Za-z0-9,]+\})+")
UNITS = 0.05  # Manim units per SVG unit (bp) at font size 48: SCALE_FACTOR_PER_FONT_POINT * 48


def parse(text: str):
    """(environment, source, markers, parts, isolated) of one cache file, or None when it
    is not a text-mode `Tex` under the pinned template."""
    if "\\begin{document}\n" not in text:
        return None
    pre, rest = text.split("\\begin{document}\n", 1)
    extra = pre[len(TEMPLATE):].split("\n")[:-1] if pre.startswith(TEMPLATE) else None
    if extra is None or any(not PACKAGE.fullmatch(e) for e in extra) or "\n\\end{document}" not in rest:
        return None
    body = rest.rsplit("\n\\end{document}", 1)[0]
    lines = body.split("\n")
    env = ""
    m = re.fullmatch(r"\\begin\{([^}]*)\}.*", lines[0])
    if m and len(lines) >= 3 and lines[-1] == "\\end{%s}" % m.group(1):
        env, body = lines[0][len("\\begin{"):-1], "\n".join(lines[1:-1])
        if m.group(1) in MATH_ENVS:
            return None
    src, markers, parts, isolated, pos, depth, cur = "", [], [], [], 0, [], None
    for sp in SPECIAL.finditer(body):
        piece = body[pos:sp.start()]
        src += piece
        if cur is not None:
            cur += piece
        for frame in depth:
            if frame is not None:
                frame[1] += piece
        pos = sp.end()
        markers.append(len(src.encode()))
        if sp.group(3):  # </g>
            if not depth:
                return None
            frame = depth.pop()
            if frame is None:  # a part closes
                parts.append(cur)
                cur = None
            else:
                isolated.append(frame[1])
        elif sp.group(2):  # an isolated group opens
            depth.append([sp.group(1), ""])
        else:  # a part opens
            depth.append(None)
            cur = ""
    tail = body[pos:]
    src += tail
    if not parts or depth or tail:
        return None
    return env, src, sorted(set(markers)), parts, isolated, "".join(extra)


# --------------------------------------------------------------------------- the SVG


NUM = re.compile(r"[A-Za-z]|-?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")


def path_points(d: str) -> list[tuple[float, float]]:
    """Every anchor and control point of an absolute dvisvgm path (M L H V C Q S T Z)."""
    toks = NUM.findall(d)
    pts, x, y, cmd, i = [], 0.0, 0.0, None, 0
    arity = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "Q": 4, "S": 4, "T": 2, "Z": 0}
    while i < len(toks):
        t = toks[i]
        if t.isalpha():
            cmd = t
            i += 1
            if cmd in "Zz":
                continue
        if cmd not in arity or cmd.islower():
            raise ValueError(f"path command {cmd!r}")
        vals = [float(v) for v in toks[i:i + arity[cmd]]]
        i += arity[cmd]
        if cmd == "H":
            x = vals[0]
        elif cmd == "V":
            y = vals[0]
        else:
            for k in range(0, len(vals), 2):
                pts.append((vals[k], vals[k + 1]))
            x, y = vals[-2], vals[-1]
            continue
        pts.append((x, y))
    return pts


def svg_glyphs(svg: Path) -> list[tuple[int, float, float, float, float]]:
    """(part, x0, y0, x1, y1) of each glyph in document order, in SVG units (y down)."""
    ns = {"svg": "http://www.w3.org/2000/svg"}
    xl = "{http://www.w3.org/1999/xlink}href"
    root = ET.parse(svg).getroot()
    defs = {}
    for p in root.iter("{http://www.w3.org/2000/svg}path"):
        if p.get("id"):
            defs[p.get("id")] = path_points(p.get("d"))
    out = []

    def walk(el, part):
        for ch in el:
            tag = ch.tag.split("}")[1]
            gid = ch.get("id") or ""
            if tag == "g":
                m = re.fullmatch(r"unique(\d{3})", gid)
                walk(ch, int(m.group(1)) if m else part)
            elif tag == "use":
                pts = defs[ch.get(xl).lstrip("#")]
                dx, dy = float(ch.get("x", 0)), float(ch.get("y", 0))
                if pts:
                    xs = [px + dx for px, _ in pts]
                    ys = [py + dy for _, py in pts]
                    out.append((part, min(xs), min(ys), max(xs), max(ys)))
            elif tag == "rect":
                x, y = float(ch.get("x")), float(ch.get("y"))
                out.append((part, x, y, x + float(ch.get("width")), y + float(ch.get("height"))))
            elif tag == "path" and ch.get("d"):
                pts = path_points(ch.get("d"))
                if pts:
                    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
                    out.append((part, min(xs), min(ys), max(xs), max(ys)))
            elif tag != "defs":
                walk(ch, part)

    page = root.find("svg:g", ns)
    walk(page if page is not None else root, -1)
    return out


def manim_groups(svg: Path) -> list[list[float]]:
    g = svg_glyphs(svg)
    if not g:
        return []
    cx = (min(b[1] for b in g) + max(b[3] for b in g)) / 2
    cy = (min(b[2] for b in g) + max(b[4] for b in g)) / 2
    return [[p, round(((b[0] + b[2]) / 2 - cx) * UNITS, 5), round(-((b[1] + b[3]) / 2 - cy) * UNITS, 5)]
            for p, *b in g]


# --------------------------------------------------------------------------- selection


def in_word(src: bytes, markers: list[int]) -> bool:
    return any(0 < m < len(src) and chr(src[m - 1]).isalpha() and chr(src[m]).isalpha() for m in markers)


def main(argv: list[str]) -> int:
    if not REF.is_dir():
        print(f"no reference set at {REF}: skipped")
        return 77
    before = {r["tex"] for r in json.load(open(argv[1]))}
    boxes = {json.loads(l)["tex"] for l in open(HERE / "paragraph_lines.jsonl")}
    out_corpus = Path(argv[2]) if len(argv) > 2 else HERE
    out_groups = Path(argv[2]) if len(argv) > 2 else REPO / "python/palladion/tex/tests"
    variants: dict[tuple, dict] = {}
    for v in sorted(p for p in REF.iterdir() if p.is_dir() and not p.name.startswith("_")):
        for dp, _, files in sorted(os.walk(v, followlinks=True)):
            if os.path.basename(dp) != "Tex":
                continue
            for name in sorted(files):
                if not name.endswith(".tex"):
                    continue
                f = Path(dp) / name
                got = parse(f.read_text(errors="replace"))
                if got is None or not f.with_suffix(".svg").exists():
                    continue
                env, src, markers, parts, isolated, packages = got
                key = (src, env, tuple(markers))
                if key not in variants:
                    variants[key] = {"parts": parts, "isolate": list(dict.fromkeys(isolated)),
                                     "ref": f"{v.name}/{name[:-4]}", "svg": f.with_suffix(".svg"),
                                     "packages": packages}
    chosen: dict[tuple, set] = {}
    by_source: dict[str, list] = {}
    for key in variants:
        by_source.setdefault(key[0], []).append(key)
    for src, keys in by_source.items():
        pick = min(keys, key=lambda k: (k[1] != "center", bool(variants[k]["packages"]), len(k[2]),
                                        variants[k]["ref"]))
        if src in before:
            chosen.setdefault(pick, set()).add("before300")
        if "\\parbox" in src or "\\begin{minipage}" in src:
            chosen.setdefault(pick, set()).add("boxes53")
        for k in keys:
            if variants[k]["isolate"] or in_word(src.encode(), [m for m in k[2]]):
                chosen.setdefault(k, set()).add("marker")
    rows = sorted(chosen.items(), key=lambda kv: (sorted(kv[1]), variants[kv[0]]["ref"]))
    groups, n = {}, {"before300": 0, "boxes53": 0, "marker": 0}
    with open(out_corpus / "tex-frozen.jsonl", "w") as fh:
        for i, ((src, env, markers), sets) in enumerate(rows):
            var = variants[(src, env, markers)]
            cid = f"f{i:04d}"
            for s in sets:
                n[s] += 1
            fh.write(json.dumps({"id": cid, "kind": "tex", "source": src, "environment": env,
                                 "markers": list(markers), "parts": var["parts"], "isolate": var["isolate"],
                                 "sets": sorted(sets), "packages": var["packages"], "ref": var["ref"]}, ensure_ascii=False) + "\n")
            groups[cid] = manim_groups(var["svg"])
    (out_groups / "manim_frozen_groups.json").write_text(
        "{\n" + ",\n".join(f"{json.dumps(k)}: {json.dumps(v, separators=(',', ':'))}" for k, v in groups.items())
        + "\n}\n")
    unboxed = sorted(boxes - {k[0] for k, s in chosen.items() if "boxes53" in s})
    if unboxed or n["boxes53"] != len(boxes):
        print(f"{n['boxes53']} box cases for paragraph_lines.jsonl's {len(boxes)}; missing: {unboxed}")
        return 1
    missing = sorted(before - {k[0] for k, s in chosen.items() if "before300" in s})
    print(f"{len(rows)} cases: {n}; before-table strings with no file under the pinned template: {len(missing)}")
    for m in missing:
        print("  missing:", json.dumps(m)[:120])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
