#!/usr/bin/env python3
"""Coverage of the library over the owner's own strings, as the SDK sends them (local only).

    tools/env python3 rust/palladion_typeset/corpus/owner_coverage.py harvest OUT
    tools/env python3 rust/palladion_typeset/corpus/owner_coverage.py run BIN OUT [NAME]
    python3 rust/palladion_typeset/corpus/owner_coverage.py report OUT [NAME] [--top N]

`harvest` reads every Manim Tex cache file (`**/Tex/*.tex`) of the owner's reference set
(`~/.local/share/palladion-manim-ref/`, or `$PALLADION_MANIM_REF`): each is one `Tex` or
`MathTex` the pinned Manim compiled. The environment line names the class's mode (`align*`
and the other display environments: math; `center`, none, anything else: text) and
dvisvgm's group markers name the parts. Each record goes through the SDK's own `Source`
(`palladion.tex.source`), so the library sees what a translated scene sends it, and
`OUT/corpus.jsonl` holds one line per distinct library input with the videos it occurs in.
`run` typesets every line through `BIN worker` (restarted after a crash) into
`OUT/results-NAME.jsonl`. `report` groups the failures by cause (unknown command or
environment, else the message), counted in distinct strings, occurrences and videos, and
counts the videos whose every string typesets.

OUT must lie outside the repository: it holds the owner's strings. Only counts from it are
committed (the K3 report). Exits 77 (skipped) without the reference set.
"""
from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
REF = Path(os.environ.get("PALLADION_MANIM_REF", Path.home() / ".local/share/palladion-manim-ref"))
MATH_ENVS = {"align", "align*", "equation", "equation*", "gather", "gather*", "multline", "multline*", "eqnarray",
             "eqnarray*", "displaymath", "math", "flalign", "flalign*", "alignat", "alignat*"}
MARK = re.compile(r"(\\special\{dvisvgm:raw <g id='unique\d{3}(?:substring)?'>\}|\\special\{dvisvgm:raw </g>\})")


def out_dir(p: str) -> Path:
    out = Path(p).resolve()
    if out.is_relative_to(REPO):
        sys.exit("owner_coverage.py: OUT holds the owner's strings and must lie outside the repository")
    return out


def parts_of(expr: str) -> list[str]:
    """The author's parts (each with Manim's separator inside it), substring markers dropped."""
    parts, cur, depth = [], None, 0
    for t in MARK.split(expr):
        if t.startswith(r"\special{dvisvgm:raw <g"):
            depth += 1
            if depth == 1 and "substring" not in t:
                cur = ""
        elif t == r"\special{dvisvgm:raw </g>}":
            depth -= 1
            if depth == 0 and cur is not None:
                parts.append(cur)
                cur = None
        elif cur is not None:
            cur += t
    return parts or [expr]


def harvest(out: Path) -> None:
    from palladion.tex.source import Source

    recs: dict = defaultdict(lambda: {"videos": set(), "occ": 0})
    seen = set()
    videos = sorted(p for p in REF.iterdir() if p.is_dir() and not p.name.startswith("_"))
    for v in videos:
        for dp, _, files in os.walk(v, followlinks=True):
            if os.path.basename(dp) != "Tex":
                continue
            for name in files:
                # Manim names a cache file by its content's hash: one string per video
                if not name.endswith(".tex") or (v.name, name) in seen:
                    continue
                seen.add((v.name, name))
                text = (Path(dp) / name).read_text(errors="replace")
                if "\\begin{document}" not in text:
                    continue
                body = text.split("\\begin{document}", 1)[1].rsplit("\\end{document}", 1)[0].strip("\n")
                lines = body.split("\n")
                env = None
                m = re.fullmatch(r"\\begin\{([^}]*)\}(.*)", lines[0].strip())
                if m and len(lines) >= 3 and lines[-1].strip().startswith("\\end{" + m.group(1) + "}"):
                    env, body = m.group(1) + m.group(2), "\n".join(lines[1:-1])
                math = (env or "").split("}")[0] in MATH_ENVS
                src = Source(parts_of(body), "", text_mode=not math)
                r = recs[("math" if math else "text", src.source)]
                r["videos"].add(v.name)
                r["occ"] += 1
                r.setdefault("env", env)
    out.mkdir(parents=True, exist_ok=True)
    rows = sorted(recs.items(), key=lambda kv: (-kv[1]["occ"], kv[0]))
    with open(out / "corpus.jsonl", "w") as fh:
        for i, ((mode, tex), r) in enumerate(rows):
            fh.write(json.dumps({"id": f"o{i:05d}", "tex": tex, "mode": mode, "env": r["env"],
                                 "videos": sorted(r["videos"]), "occ": r["occ"]}) + "\n")
    print(f"{len(rows)} distinct strings from {len(seen)} cache files of {len(videos)} videos")


def run(binary: str, out: Path, name: str) -> None:
    def start():
        p = subprocess.Popen([binary, "worker"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        assert json.loads(p.stdout.readline()).get("ready")
        return p

    p = start()
    with open(out / "corpus.jsonl") as src, open(out / f"results-{name}.jsonl", "w") as fh:
        for line in src:
            r = json.loads(line)
            p.stdin.write(json.dumps({"id": r["id"], "tex": r["tex"]}) + "\n")
            p.stdin.flush()
            got = p.stdout.readline()
            if not got:
                rec, p = {"id": r["id"], "status": "crash", "message": "worker died"}, start()
            else:
                rec = json.loads(got)
            fh.write(json.dumps(rec) + "\n")
    p.stdin.close()
    p.wait()


def cause(status: str, message: str) -> str:
    m = re.search(r"unknown (command|environment): (\\\S+)", message)
    if m:
        return f"{status}: unknown {m.group(1)} {m.group(2)}"
    return f"{status}: " + re.sub(r"\d+", "N", message.removeprefix("error: "))[:90]


def report(out: Path, name: str, top: int) -> None:
    corpus = [json.loads(l) for l in open(out / "corpus.jsonl")]
    res = [json.loads(l) for l in open(out / f"results-{name}.jsonl")]
    assert len(res) == len(corpus)
    by: dict = defaultdict(lambda: [0, 0, set()])
    ok = occ = occ_ok = 0
    every, bad = set(), set()
    for c, r in zip(corpus, res, strict=True):
        occ += c["occ"]
        every.update(c["videos"])
        if r["status"] == "ok":
            ok += 1
            occ_ok += c["occ"]
            continue
        b = by[cause(r["status"], r.get("message", ""))]
        b[0] += 1
        b[1] += c["occ"]
        b[2].update(c["videos"])
        bad.update(c["videos"])
    n = len(corpus)
    print(f"{n} strings, {ok} typeset ({100 * ok / n:.2f}%); {occ} occurrences, {occ_ok} typeset "
          f"({100 * occ_ok / occ:.2f}%); {len(every)} videos, {len(every - bad)} with every string typeset")
    print("strings  occurrences  videos  cause")
    for k, (d, o, v) in sorted(by.items(), key=lambda kv: (-kv[1][0], kv[0]))[:top]:
        print(f"{d:7d}  {o:11d}  {len(v):6d}  {k}")


def main(argv: list[str]) -> int:
    if not REF.is_dir():
        print(f"owner_coverage.py: no reference set at {REF}; skipped")
        return 77
    if len(argv) >= 2 and argv[0] == "harvest":
        harvest(out_dir(argv[1]))
    elif len(argv) >= 3 and argv[0] == "run":
        run(argv[1], out_dir(argv[2]), argv[3] if len(argv) > 3 else "run")
    elif len(argv) >= 2 and argv[0] == "report":
        top = int(argv[argv.index("--top") + 1]) if "--top" in argv else 40
        rest = [a for a in argv[2:] if not a.startswith("--") and not a.isdigit()]
        report(out_dir(argv[1]), rest[0] if rest else "run", top)
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
