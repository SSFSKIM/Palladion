"""Lint's false alarms, on every finished scene of the repository (C8; the job `lint-corpus`).

Builds each `scene.py` of examples/ and perf/c11/library with `--rehearse --lint --dump` (no device, no
audio) and holds what lint says to corpus.toml, both ways: a finding not listed there fails, and so
does a listed one no scene gives, one entry to a finding. Any error-level finding fails, listed
or not, and on a full run so does an entry whose scene is gone. Each scene's layout dump is held to
its published schema (../schema/layout-1.schema.json). A scene whose figure's files aren't on this machine
(PALLADION_FIGURES; they are not in the repository) is named and not judged.

    python3 cpp/daemon/lint/tests/corpus.py [--out DIR] [--jobs N] [SCENE_DIR ...]

--out keeps corpus.json: each scene's length, findings, and lint's and the build's seconds.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import tomllib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
LISTED = Path(__file__).with_name("corpus.toml")
SCHEMA = json.loads((ROOT / "cpp/daemon/lint/schema/layout-1.schema.json").read_text())
KINDS = {"object": dict, "array": list, "string": str, "boolean": bool, "null": type(None)}


def departs(v, schema: dict, at: str = "$") -> str | None:
    """Where `v` first departs from `schema`, or None. The keywords our schema uses, and no other:
    a new one is an error here, not a rule that is never checked."""
    for word, rule in schema.items():
        if word == "$ref":
            if bad := departs(v, SCHEMA["$defs"][rule.removeprefix("#/$defs/")], at):
                return bad
        elif word == "anyOf":
            if all(departs(v, s, at) for s in rule):
                return f"{at}: {v!r} is none of its forms"
        elif word == "type":
            number = isinstance(v, (int, float)) and not isinstance(v, bool)
            if not any(isinstance(v, KINDS[t]) if t in KINDS else number and (t == "number" or v == int(v))
                       for t in ([rule] if isinstance(rule, str) else rule)):
                return f"{at}: {v!r} is not {rule}"
        elif word == "const" and v != rule or word == "enum" and v not in rule:
            return f"{at}: {v!r} is not {rule!r}"
        elif word == "minimum" and v < rule:
            return f"{at}: {v!r} is below {rule}"
        elif word == "minItems" and len(v) < rule or word == "maxItems" and len(v) > rule:
            return f"{at}: {len(v)} items"
        elif word == "pattern" and not re.search(rule, v):
            return f"{at}: {v!r} does not match {rule}"
        elif word == "required" and (missing := set(rule) - set(v)):
            return f"{at}: no {', '.join(sorted(missing))}"
        elif word == "additionalProperties" and (more := set(v) - set(schema["properties"])):
            return f"{at}: {', '.join(sorted(more))} is not in the schema"
        elif word in ("properties", "items"):
            parts = [(k, v[k], s) for k, s in rule.items() if k in v] if word == "properties" else [
                (k, x, rule) for k, x in enumerate(v)]
            for k, x, s in parts:
                if bad := departs(x, s, f"{at}.{k}"):
                    return bad
        elif word not in ("$schema", "$defs", "title", "description", "const", "enum", "minimum", "minItems", "maxItems",
                          "pattern", "required", "additionalProperties"):
            raise ValueError(f"the schema's keyword {word!r} is not one this reads")
    return None


def run(scene: str, scratch: Path) -> dict:
    out = scratch / scene
    p = subprocess.run([sys.executable, f"{scene}/scene.py", "--rehearse", "--lint", "--dump", "--out", str(out)], cwd=ROOT,
                       capture_output=True, text=True, timeout=600)
    row = {"scene": scene, "status": p.returncode}
    lint = out / "scene.lint.json"
    if p.returncode and "FileNotFoundError: no figure is called" in p.stderr:
        return {**row, "absent": p.stderr[p.stderr.rindex("no figure is called"):].split(":")[0]}
    if p.returncode or not lint.is_file():
        return {**row, "failed": p.stderr[-2000:]}
    jobs = {j["job"]: j for j in json.loads((out / "report.json").read_text())["jobs"]}
    if bad := departs(json.loads((out / "scene.layout.json").read_text()), SCHEMA):
        return {**row, "failed": f"the layout dump is not its schema's: {bad}"}
    n, d = jobs["build"]["rate"]
    return {**row, "seconds": round(jobs["build"]["frames"] * d / n, 2), "build_s": jobs["build"]["job_seconds"],
            "lint_s": jobs["lint"]["job_seconds"],
            # Lint's own: what the builder warned of (`source`) is judged by its own tests.
            "findings": [f for f in json.loads(lint.read_text())["diagnostics"]
                         if "source" not in f or f["severity"] == "error"]}


def judge(rows: list[dict], listed: list[dict]) -> list[str]:
    """What is wrong with the scenes' `rows` beside the entries `listed`: each finding a script does
    not accept answers for one entry, and each entry for one finding."""
    bad: list[str] = []
    absent = {r["scene"] for r in rows if "absent" in r}
    left = [k for k in listed if k["scene"] not in absent]
    for r in rows:
        if "failed" in r:
            bad.append(f"{r['scene']}: exit {r['status']}\n{r['failed']}")
        for f in r.get("findings", ()):
            if "accepted" in f:
                continue
            hit = next((k for k in left if (k["scene"], k["code"]) == (r["scene"], f["code"]) and k["says"] in f["message"]), None)
            if hit:
                left.remove(hit)
            if f["severity"] == "error" or not hit:
                bad.append(f"{r['scene']}: not listed: {f['severity']} {f['code']} {f.get('file')}:{f.get('line')}: {f['message']}")
    return bad + [f"{k['scene']}: listed and not given: {k['code']} {k['says']!r}" for k in left]


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--out", type=Path)
    p.add_argument("--jobs", type=int, default=max(1, min(8, (os.cpu_count() or 2) // 2)))
    p.add_argument("scenes", nargs="*", help="scene directories (default: all of them)")
    a = p.parse_args()
    found = sorted(str(s.parent.relative_to(ROOT)) for d in ("examples", "perf/c11/library")
                   for s in (ROOT / d).glob("*/scene.py"))
    scenes = [str(Path(s)) for s in a.scenes] or found
    # A run over all of them holds the whole list, an entry whose scene is gone included.
    listed = [f for f in tomllib.loads(LISTED.read_text())["finding"] if not a.scenes or f["scene"] in scenes]
    with tempfile.TemporaryDirectory(prefix="lint-corpus-") as scratch, ThreadPoolExecutor(a.jobs) as pool:
        rows = list(pool.map(lambda s: run(s, Path(scratch)), scenes))
    bad = judge(rows, listed)
    ran = [r for r in rows if "failed" not in r and "absent" not in r]
    print(f"{len(ran)} of {len(rows)} scenes, {sum(r['seconds'] for r in ran):.0f} s of film: "
          f"{sum(len(r['findings']) for r in ran)} findings, {len(listed)} listed; lint took "
          f"{sum(r['lint_s'] for r in ran):.2f} s, at most {max((r['lint_s'] for r in ran), default=0):.2f} s")
    for x in rows:
        if "absent" in x:
            print(f"{x['scene']}: not run: {x['absent']} on this machine")
    for line in bad:
        print(line)
    if a.out:
        a.out.mkdir(parents=True, exist_ok=True)
        (a.out / "corpus.json").write_text(json.dumps(rows, indent=1) + "\n")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
