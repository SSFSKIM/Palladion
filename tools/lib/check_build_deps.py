"""Fail a build whose recorded dependencies name a file in another checkout (C1 FD1).

  tools/lib/py tools/lib/check_build_deps.py <build dir>

Ninja decides what to recompile from the dependencies each compile recorded
(`ninja -t deps`); Cargo from rustc's dep-info files (`*.d` under the build's
Cargo target directory). A dependency outside this checkout means a change here
would not rebuild what includes it. Allowed: this checkout (not a checkout nested
inside it, such as .claude/worktrees/*), the build directory, the dependency
install ($PALLADION_DEPS), and the toolchain and system locations.
"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# Toolchain and SDK locations; anything else outside the checkout is foreign.
SYSTEM = ("/usr/", "/System/", "/Library/Developer/", "/Applications/Xcode", "/opt/homebrew/")


def allowed_roots() -> list[str]:
    deps = os.environ.get("PALLADION_DEPS") or str(Path.home() / ".local/share/palladion-deps")
    cargo = os.environ.get("CARGO_HOME") or str(Path.home() / ".cargo")
    rustup = os.environ.get("RUSTUP_HOME") or str(Path.home() / ".rustup")
    return [os.path.realpath(deps) + "/", os.path.realpath(cargo) + "/registry/", os.path.realpath(cargo) + "/git/",
            os.path.realpath(rustup) + "/", *SYSTEM]


def ninja_deps(build: Path) -> dict[str, list[str]]:
    if not (build / ".ninja_deps").exists():
        return {}
    ninja = "ninja"
    cache = build / "CMakeCache.txt"
    if cache.is_file():  # the ninja that wrote the log reads it
        for line in cache.read_text(errors="replace").splitlines():
            if line.startswith("CMAKE_MAKE_PROGRAM:"):
                ninja = line.split("=", 1)[1]
    out = subprocess.run([ninja, "-C", str(build), "-t", "deps"], capture_output=True, text=True, check=True).stdout
    deps: dict[str, list[str]] = {}
    target = None
    for line in out.splitlines():
        if not line.strip():
            continue
        if not line.startswith(" "):
            target = line.split(":", 1)[0]
            deps[target] = []
        elif target is not None:
            p = line.strip()
            deps[target].append(p if os.path.isabs(p) else str(build / p))
    return deps


def dep_info(build: Path, crate_dirs: list[Path]) -> dict[str, list[str]]:
    """rustc's make-syntax dep-info files under the Cargo target directory. rustc
    writes a path as Cargo passed it: relative ones are relative to the crate's
    directory, which this file cannot tell, so each is resolved against every
    crate directory of the checkout and kept as its worst case."""
    deps: dict[str, list[str]] = {}
    cargo = build / "cargo"
    if not cargo.is_dir():
        return deps
    for f in cargo.rglob("*.d"):
        if ".fingerprint" in f.parts or not f.is_file():
            continue
        for line in f.read_text(errors="replace").splitlines():
            if ":" not in line or line.startswith("#"):
                continue
            _, _, rest = line.partition(": ")
            for item in rest.replace("\\ ", "\0").split():
                item = item.replace("\0", " ")
                if os.path.isabs(item):
                    deps.setdefault(str(f), []).append(item)
                else:
                    deps.setdefault(str(f), []).extend(str(c / item) for c in crate_dirs or [build])
    return deps


class Tree:
    """Containment by filesystem identity: an ancestor is the root when it is the
    same directory (device and inode), whatever its spelling (case on APFS, links)."""

    def __init__(self, root: Path):
        st = os.stat(root)
        self.root = (st.st_dev, st.st_ino)
        self.cache: dict[str, str] = {}  # directory -> "in" | "out" | "nested"

    def where(self, d: str) -> str:
        if d in self.cache:
            return self.cache[d]
        try:
            st = os.stat(d)
            ident = (st.st_dev, st.st_ino)
        except OSError:
            ident = None
        parent = os.path.dirname(d)
        if ident == self.root:
            r = "in"
        elif parent == d:
            r = "out"
        else:
            r = self.where(parent)
            if r == "in" and os.path.exists(os.path.join(d, ".git")):
                r = "nested"  # a checkout inside this one (.claude/worktrees/*)
        self.cache[d] = r
        return r


def foreign(root: Path, build: Path) -> list[tuple[str, str]]:
    root, build = root.resolve(), build.resolve()
    ok = allowed_roots()
    tree = Tree(root)
    crate_dirs = sorted({p.parent for p in root.rglob("Cargo.toml") if build not in p.parents
                         and "target" not in p.parts and "vendor" not in p.relative_to(root).parts})
    bad = []
    for target, paths in {**ninja_deps(build), **dep_info(build, crate_dirs)}.items():
        for p in paths:
            q = os.path.realpath(p)  # through any link, to the file itself
            if tree.where(os.path.dirname(q)) == "in" or any(q.startswith(a) for a in ok):
                continue
            bad.append((target, q))
    return bad


def main(argv: list[str]) -> int:
    if len(argv) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    build = Path(argv[0])
    bad = foreign(ROOT, build)
    if bad:
        targets = sorted({t for t, _ in bad})
        print(f"check_build_deps: {len(bad)} recorded dependencies of {len(targets)} targets in {build} are outside "
              f"this checkout, so a change here would not rebuild them:", file=sys.stderr)
        for t, p in bad[:20]:
            print(f"  {t}: {p}", file=sys.stderr)
        print("Remove the build directory and build again.", file=sys.stderr)
        return 1
    print(f"check_build_deps: every recorded dependency in {build} is in this checkout or the toolchain")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
