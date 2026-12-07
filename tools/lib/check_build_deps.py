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
SYSTEM = ("/usr/", "/Library/", "/Applications/", "/System/", "/opt/", "/Volumes/")


def allowed_roots() -> list[str]:
    deps = os.environ.get("PALLADION_DEPS") or str(Path.home() / ".local/share/palladion-deps")
    home = Path.home()
    return [str(Path(deps).resolve()) + "/", str(home / ".rustup") + "/", str(home / ".cargo") + "/", *SYSTEM]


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
            deps[target].append(line.strip())
    return deps


def dep_info(build: Path) -> dict[str, list[str]]:
    """rustc's make-syntax dep-info files under the Cargo target directory."""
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
            head, _, rest = line.partition(": ")
            items = rest.replace("\\ ", "\0").split()
            deps.setdefault(str(f), []).extend(i.replace("\0", " ") for i in items)
    return deps


def nested_checkout(path: Path, root: Path) -> bool:
    d = path.parent
    while d != root and root in d.parents:
        if (d / ".git").exists():
            return True
        d = d.parent
    return False


_dirs: dict[str, str] = {}


def real(p: Path) -> Path:
    """The path with its directory's links resolved (/var is /private/var on macOS)."""
    d, name = os.path.split(os.path.normpath(p))
    if d not in _dirs:
        _dirs[d] = os.path.realpath(d)
    return Path(_dirs[d]) / name


def foreign(root: Path, build: Path) -> list[tuple[str, str]]:
    root, build = root.resolve(), build.resolve()
    ok = allowed_roots()
    bad = []
    for target, paths in {**ninja_deps(build), **dep_info(build)}.items():
        for p in paths:
            q = real(Path(p) if os.path.isabs(p) else build / p)
            s = str(q)
            if q == root or root in q.parents:
                if not nested_checkout(q, root):
                    continue
            elif build in q.parents or any(s.startswith(a) for a in ok):
                continue
            bad.append((target, s))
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
    n = sum(len(v) for v in ninja_deps(build).values()) + sum(len(v) for v in dep_info(build).values())
    print(f"check_build_deps: {n} recorded dependencies in {build}, all in this checkout or the toolchain")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
