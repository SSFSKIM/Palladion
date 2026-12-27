#!/usr/bin/env python3
"""No entry point over LIMIT bytes of SPIR-V gets into the build but those that large_kernels.toml names: that is what a driver
compiles for each pipeline (cpp/gpu/src/one_entry.h), and an L4 that has kept nothing took over ten minutes for a landing's
pipelines when 24 modules were 244 of the 410 MB of all (2026-12-27).

    kernel_sizes.py <build directory>        # after a build of everything, as ctest does

What is in the build is what compile_commands.json compiles, so a .spv that an earlier build left there counts for nothing.
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import tomllib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

LIMIT = 2_500_000
LIST = Path(__file__).resolve().parent / "large_kernels.toml"
CAUSE = ("What usually makes one so large is a big function inlined at many call sites, or in a loop that is unrolled: call it once, "
         "in a loop that stays one")


def cost(build: Path, spv: Path) -> dict[str, int]:
    """The bytes that a driver is handed for a pipeline of each entry of this module. The GPU layer's modules (they alone
    have a .push.json) go to it by the entry, with all that this reads; the older RHI's whole."""
    if not spv.with_name(spv.stem + ".push.json").exists():
        return {"whole": spv.stat().st_size}
    said = subprocess.run([build / "bin/pld-gpu-entries", spv], capture_output=True, text=True)
    if not said.stdout:
        raise RuntimeError(f"pld-gpu-entries {spv}: {said.stderr or said.returncode}")
    return {entry: int(own) or int(whole) for _, entry, whole, own in (line.rsplit(" ", 3) for line in said.stdout.splitlines())}


def kernels(build: Path) -> dict[str, Path]:
    """Every shader module this build compiles, as <library>/<module>, with its SPIR-V."""
    of = {}
    for entry in json.loads((build / "compile_commands.json").read_text()):
        gen = Path(entry["file"])
        if gen.name.endswith(".gen.cpp") and gen.is_file() and "pld_shaderc.py" in gen.open().readline():
            of[f"{gen.parent.name}/{gen.name.removesuffix('.gen.cpp')}"] = gen.with_name(gen.name.removesuffix(".gen.cpp") + ".spv")
    return of


def stated(text: str) -> dict[str, float]:
    """The list: each large kernel, as "<library>/<module> <entry>", and the megabytes stated for it."""
    of: dict[str, float] = {}
    for group in tomllib.loads(text).get("group", []):
        if set(group) != {"why", "mb"} or not group["why"].strip():
            raise ValueError(f"{LIST.name}: a group has `why`, a reason, and `mb`, its kernels' sizes")
        if twice := of.keys() & group["mb"].keys():
            raise ValueError(f"{LIST.name}: {', '.join(sorted(twice))} twice")
        of |= group["mb"]
    return of


def faults(sizes: dict[str, int], large: dict[str, float]) -> list[str]:
    out = []
    for name, size in sorted(sizes.items(), key=lambda x: -x[1]):
        mb = f"{size / 1e6:.2f} MB of SPIR-V"
        if name not in large:
            if size > LIMIT:
                out.append(f"{name}: {mb}, and the limit is {LIMIT / 1e6:g}")
        elif size <= LIMIT:
            out.append(f"{name}: {mb}, under the limit of {LIMIT / 1e6:g}: strike it out of {LIST.name}")
        elif size > large[name] * 1e6:
            out.append(f"{name}: {mb}, grown past the {large[name]:.2f} that {LIST.name} states, which may only shrink")
    if any("strike" not in x for x in out):
        out.append(CAUSE)
    return out + [f"{name}: no kernel of this build: strike it out of {LIST.name}" for name in sorted(large.keys() - sizes.keys())]


def main() -> int:
    found = kernels(Path(sys.argv[1]))
    if not found:
        print(f"no shader module is built in {sys.argv[1]}")
        return 1
    with ThreadPoolExecutor(min(8, os.cpu_count() or 1)) as pool:
        costs = pool.map(lambda spv: cost(Path(sys.argv[1]), spv), found.values())
        sizes = {f"{name} {entry}": size for name, of in zip(found, costs) for entry, size in of.items()}
    bad = faults(sizes, stated(LIST.read_text()))
    top = ", ".join(f"{name} {sizes[name] / 1e6:.2f}" for name in sorted(sizes, key=sizes.get, reverse=True)[:5])
    print("\n".join(bad) or f"{len(sizes)} kernels of {len(found)} modules; the largest, in MB: {top}")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
