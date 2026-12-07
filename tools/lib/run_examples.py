"""The `examples` gate job: run every scene listed in examples/SUPPORTED (C1 FD2).

Each non-comment line names a directory under examples/; its script runs as
`python3 examples/<dir>/scene.py --all --preset <preset> --out <out>/<dir>`.
"""

import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def scenes(listing: Path) -> list[str]:
    out = []
    for line in listing.read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            out.append(line)
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--preset", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    names = scenes(ROOT / "examples/SUPPORTED")
    failed = []
    for name in names:
        script = ROOT / "examples" / name / "scene.py"
        out = Path(a.out) / name
        out.mkdir(parents=True, exist_ok=True)
        cmd = [sys.executable, str(script), "--all", "--preset", a.preset, "--out", str(out)]
        print("examples: $ " + " ".join(cmd), flush=True)
        if not script.is_file() or subprocess.run(cmd, cwd=ROOT).returncode != 0:
            failed.append(name)
    print(f"examples: {len(names) - len(failed)} of {len(names)} scenes passed", flush=True)
    for n in failed:
        print(f"examples: FAILED {n}", flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
