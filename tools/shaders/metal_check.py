#!/usr/bin/env python3
"""Compiles every Metal text of a build and names the modules that Apple's compiler refuses.

    tools/shaders/metal_check.py [BUILD_DIRECTORY] [--jobs N]

A build writes the Metal text of each shader module, on Linux too, but nothing there reads it, and a Mac compiles a module
only when a picture first asks for it. So a module that Metal refuses is found here and not by a film on a Mac.

Needs a Mac with `xcrun metal` (`xcodebuild -downloadComponent MetalToolchain`), and no GPU. The build may be another machine's:
its *.metal files are all that is read (`find build/release -name '*.metal' -print0 | tar cz --null -T -`). 530 modules take
half a minute of six cores, each one's code included, of which none is kept.

Prints a refused module as `REFUSED <path>` with its first errors under it, then the count. Exit code: 0 none is refused, 1 some are,
2 nothing could be checked. A module for Vulkan alone says so (`//! targets spirv`) and has no text.
"""
import argparse
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

# As cpp/gpu/metal/device_mtl.mm has a library made.
OPTIONS = ["-std=metal3.0", "-fmetal-math-mode=safe", "-fpreserve-invariance", "-w"]


def refusal(text: Path) -> str:
    made = subprocess.run(["xcrun", "metal", *OPTIONS, "-c", "-o", "/dev/null", str(text)], capture_output=True, text=True)
    if made.returncode == 0:
        return ""
    said = (made.stderr + made.stdout).splitlines()
    return "\n".join([line for line in said if "error:" in line][:3] or said[:3] or [f"exit {made.returncode}"])


def main() -> int:
    ask = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ask.add_argument("build", nargs="?", type=Path, default=Path("build/release"))
    ask.add_argument("--jobs", type=int, default=min(6, os.cpu_count() or 1))
    asked = ask.parse_args()
    if not shutil.which("xcrun") or subprocess.run(["xcrun", "metal", "--version"], capture_output=True).returncode:
        print("not checked: this machine has no `xcrun metal`", file=sys.stderr)
        return 2
    # The others are pieces that a module's text has at its end (`//! metal <file>`).
    texts = sorted(t for t in asked.build.rglob("*.metal") if b"#include <metal_stdlib>" in t.read_bytes())
    if not texts:
        print(f"not checked: no Metal text of a module under {asked.build}", file=sys.stderr)
        return 2
    with ThreadPoolExecutor(asked.jobs) as pool:
        said = list(pool.map(refusal, texts))
    refused = [(t, why) for t, why in zip(texts, said) if why]
    for t, why in refused:
        print(f"REFUSED {t.relative_to(asked.build)}")
        print("\n".join("  " + line for line in why.splitlines()))
    print(f"{len(texts)} modules, {len(refused)} refused")
    return 1 if refused else 0


if __name__ == "__main__":
    sys.exit(main())
