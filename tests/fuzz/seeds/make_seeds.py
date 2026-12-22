#!/usr/bin/env python3
"""Seeds of the package and typeset targets, written under --out: the wire package of every scene in
examples/, and the LaTeX those packages hold. With --tests also every package the SDK's own tests make,
thousands of small ones, for what no example uses (rigs, trails, external steps, dashes): the first run
over them should be `run_fuzz.sh --reduce`. Needs a built palladiond and pld-ir.

    tools/env python3 tests/fuzz/seeds/make_seeds.py [--tests] --out DIR
"""
import argparse
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--tests", action="store_true")
    args = ap.parse_args()
    out = args.out.resolve()
    packages, typeset = out / "package", out / "typeset"
    packages.mkdir(parents=True, exist_ok=True)
    typeset.mkdir(parents=True, exist_ok=True)

    def wire(scene: Path) -> str:
        to = packages / f"{scene.parent.name}.wire"
        env = os.environ | {"PLD_SEED_OUT": str(to), "PYTHONPATH": f"{Path(__file__).parent}:{os.environ['PYTHONPATH']}"}
        with tempfile.TemporaryDirectory() as tmp:
            r = subprocess.run([sys.executable, str(scene), "--build", "--out", tmp], env=env, capture_output=True, text=True)
        return "" if to.is_file() else f"{scene.parent.name}: no wire (exit {r.returncode}): {r.stderr.strip().splitlines()[-1:]}"

    # A daemon of its own, stopped at the end: the default one may be another checkout's too.
    with tempfile.TemporaryDirectory(prefix="pld-seeds-") as runtime:
        os.environ["PALLADION_RUNTIME_DIR"] = runtime
        try:
            with ThreadPoolExecutor(4) as pool:
                missing = [m for m in pool.map(wire, sorted((ROOT / "examples").glob("*/scene.py"))) if m]
            if args.tests:  # their verdict is not asked for: what they built is
                env = os.environ | {"PLD_SEED_DIR": str(packages), "PALLADION_REQUIRE_TYPESET_TOOL": "1",
                                    "PYTHONPATH": f"{Path(__file__).parent}:{os.environ['PYTHONPATH']}"}
                subprocess.run([sys.executable, "-m", "pytest", "-q", "-n", "8", "-p", "no:cacheprovider", "python/palladion",
                                "tests/parity"], cwd=ROOT, env=env, stdout=subprocess.DEVNULL)
        finally:
            subprocess.run([str(ROOT / "build/release/bin/palladion"), "daemon", "stop"], check=True)

    from palladion.ir.container import ir_span
    from palladion.ir import schema_fb as fb  # noqa: F401
    sources: set[tuple[int, str]] = set()
    for p in packages.glob("*.wire"):
        data = p.read_bytes()
        package = fb.ScenePackage.GetRootAs(data, ir_span(data)[0])
        comp = package.Composition()
        for i in range(comp.NodesLength()):
            n = comp.Nodes(i)
            if n.KindType() not in (fb.NodeKind.Equation, fb.NodeKind.Text):
                continue
            k = (fb.Equation if n.KindType() == fb.NodeKind.Equation else fb.Text)()
            k.Init(n.Kind().Bytes, n.Kind().Pos)
            kind = 1 if n.KindType() == fb.NodeKind.Text else 2 if k.Mode() == fb.EquationMode.TexParagraph else 0
            sources.add((kind, (k.Source() or b"").decode()))
    for i, (kind, s) in enumerate(sorted(sources)):
        (typeset / f"example-{i:03d}").write_bytes(bytes([kind]) + s.encode())
    (typeset / "layout-flex").write_bytes(b"\x040 display: flex; gap: 1em; align-items: baseline\n0 |x^2\n0 width: 2em; height: 1em\n0 flex-grow: 1|\\frac{a}{b}")
    (typeset / "layout-grid").write_bytes(b"\x040 display: grid; grid-template-columns: 1fr auto; width: 20em\n0 |a\n0 grid-column: 1 / 3|b\n0 display: flex\n3 |c")
    print(f"{len(list(packages.glob('*.wire')))} packages, {len(sources) + 2} typeset requests in {out}")
    for m in missing:
        print("missing:", m, file=sys.stderr)
    return 0 if sources else 1


if __name__ == "__main__":
    sys.exit(main())
