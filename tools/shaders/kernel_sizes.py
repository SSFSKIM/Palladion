#!/usr/bin/env python3
"""No shader module over LIMIT bytes of SPIR-V gets into the build but those that large_kernels.toml names: a driver compiles all
of a module for each pipeline it makes of it, and an L4 that has kept nothing took over ten minutes for those of 24 modules, which
were 244 of the 410 MB of all 454 (2026-12-27).

    kernel_sizes.py <build directory>        # after a build of everything, as ctest does

What is in the build is what compile_commands.json compiles, so a .spv that an earlier build left there counts for nothing.
"""
from __future__ import annotations

import json
import sys
import tomllib
from pathlib import Path

LIMIT = 3_000_000
LIST = Path(__file__).resolve().parent / "large_kernels.toml"
CAUSE = ("What usually makes one so large is a big function inlined at many call sites, in each of several entry points, or in "
         "a loop that is unrolled: call it once in a loop that stays one, or give the entry points modules of their own")


def cost(spv: Path) -> int:
    """The bytes a driver is handed for a pipeline of this module: today all of it, whichever entry the pipeline is of."""
    return spv.stat().st_size


def kernels(build: Path) -> dict[str, Path]:
    """Every shader module this build compiles, as <library>/<module>, with its SPIR-V."""
    of = {}
    for entry in json.loads((build / "compile_commands.json").read_text()):
        gen = Path(entry["file"])
        if gen.name.endswith(".gen.cpp") and gen.is_file() and "pld_shaderc.py" in gen.open().readline():
            of[f"{gen.parent.name}/{gen.name.removesuffix('.gen.cpp')}"] = gen.with_name(gen.name.removesuffix(".gen.cpp") + ".spv")
    return of


def stated(text: str) -> dict[str, float]:
    """The list: each large module and the megabytes stated for it."""
    of: dict[str, float] = {}
    for group in tomllib.loads(text)["group"]:
        if set(group) != {"why", "mb"} or not group["why"].strip():
            raise ValueError(f"{LIST.name}: a group has `why`, a reason, and `mb`, its modules' sizes")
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
                out.append(f"{name}: {mb}, and the limit is {LIMIT / 1e6:g}. {CAUSE}")
        elif size <= LIMIT:
            out.append(f"{name}: {mb}, under the limit of {LIMIT / 1e6:g}: strike it out of {LIST.name}")
        elif size > large[name] * 1e6:
            out.append(f"{name}: {mb}, grown past the {large[name]:.2f} that {LIST.name} states, which may only shrink. {CAUSE}")
    return out + [f"{name}: no module of this build: strike it out of {LIST.name}" for name in sorted(large.keys() - sizes.keys())]


def main() -> int:
    found = kernels(Path(sys.argv[1]))
    if not found:
        print(f"no shader module is built in {sys.argv[1]}")
        return 1
    sizes = {name: cost(spv) for name, spv in found.items()}
    bad = faults(sizes, stated(LIST.read_text()))
    print("\n".join(bad) or f"{len(sizes)} modules, {sum(sizes.values()) / 1e6:.0f} MB; "
                             f"{sum(s > LIMIT for s in sizes.values())} over {LIMIT / 1e6:g} MB, each as {LIST.name} has it")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
