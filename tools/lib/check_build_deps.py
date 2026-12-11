"""Fail a build whose recorded dependencies name a file outside the places a build may
read (C1 FD1), or whose cache names a program from outside the dependency install.

  tools/lib/py tools/lib/check_build_deps.py <build dir>

Ninja decides what to recompile from the dependencies each compile recorded
(`ninja -t deps`); Cargo from rustc's dep-info files (`*.d` under the build's
Cargo target directory). A build may read:
- this checkout (not a checkout nested inside it, such as .claude/worktrees/*) and its
  build directory: anything else of ours would be another checkout, which a change here
  would not rebuild;
- the dependency install ($PALLADION_DEPS), and Cargo's registry and rustup's toolchains;
- the toolchain: the compiler's own installation (macOS: the active developer
  directory's toolchain; Linux: the compiler's prefix and the C++ standard library it
  names);
- the platform SDK: macOS's SDK; on Linux, the files of the C library's and the kernel's
  header packages (PLATFORM_PACKAGES), never /usr/include as a whole, which holds
  whatever a machine installed there;
- a file listed in OUTSIDE, by path, for the objects named there, with why.
Anything else (a header from /usr/local, Homebrew or another system prefix) is named with
the object that read it: a header the install provides read from elsewhere compiles
against one version and links against the lock's.

A program the build runs is cached in CMakeCache.txt by the path it resolved to.
One that the install provides (by name, a version suffix aside: python3.14 is a
python) but that the cache names outside the install's program directories was
picked by PATH order, as Homebrew's python3 without NumPy was. Programs the
install does not carry (Homebrew's ninja on macOS, cargo, clang) are not judged.
"""

from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# The Linux platform SDK: the C library's and the kernel's headers, and the C++ standard
# library and compiler runtime packages, by Debian package name (the gate's Linux hosts
# and the hosted runner are Ubuntu).
PLATFORM_PACKAGES = re.compile(r"(libc6-dev|linux-libc-dev|libstdc\+\+-[0-9]+-dev|libgcc-[0-9]+-dev"
                               r"|libclang-common-[0-9]+-dev|libclang-rt-[0-9]+-dev)")

# Files outside every place above that named objects legitimately read, by path: the
# objects (relative to the build directory) and why. Any other object reading one fails.
_ZLIB_READERS = ("perf/tools/pdl/CMakeFiles/pld-tier0-gpu.dir/tools/pld_tier0_gpu.cpp.o",
                 "tests/reference/CMakeFiles/pld_reference.dir/src/image.cpp.o",
                 "tests/reference/CMakeFiles/pld_reference_test.dir/tests/compare_test.cpp.o")
_ZLIB_WHY = ("Linux: zlib from the system (zlib1g-dev), whose libz these PNG writers and readers link; "
             "the lock carries no zlib (on macOS it is the SDK's)")
OUTSIDE: dict[str, tuple[tuple[str, ...], str]] = {
    "/usr/include/zlib.h": (_ZLIB_READERS, _ZLIB_WHY),
    "/usr/include/zconf.h": (_ZLIB_READERS, "zlib.h's configuration header: " + _ZLIB_WHY),
}


def allowed_roots(build: Path) -> list[str]:
    """The dependency install the build was configured against (its packages, by its
    manifest; never the whole store, which holds other locks' packages), and Cargo's and
    rustup's."""
    cargo = os.environ.get("CARGO_HOME") or str(Path.home() / ".cargo")
    rustup = os.environ.get("RUSTUP_HOME") or str(Path.home() / ".rustup")
    roots = [os.path.realpath(cargo) + "/registry/", os.path.realpath(cargo) + "/git/", os.path.realpath(rustup) + "/"]
    install = cache_value(build, "PALLADION_CONFIGURED_INSTALL")
    if not install:  # a build directory configured before the install was recorded: the store
        deps = os.environ.get("PALLADION_DEPS") or str(Path.home() / ".local/share/palladion-deps")
        return [os.path.realpath(deps) + "/", *roots]
    roots.append(os.path.realpath(install) + "/")
    try:
        manifest = json.loads((Path(install) / "manifest.json").read_text())
    except (OSError, ValueError):
        raise SystemExit(f"check_build_deps: no manifest in {install}, the install {build} was configured against")
    for pkg in manifest.get("packages", []):
        roots.append(os.path.realpath(pkg["dir"]) + "/")
        # a package's sources and build tree, where its own headers may be read from (googletest's)
        roots.append(os.path.realpath(os.path.join(os.path.dirname(pkg["dir"]), ".build",
                                                   os.path.basename(pkg["dir"]))) + "/")
    return roots


def cache_value(build: Path, name: str) -> str:
    cache = build / "CMakeCache.txt"
    if cache.is_file():
        for line in cache.read_text(errors="replace").splitlines():
            if line.startswith(name + ":"):
                return line.split("=", 1)[1].strip()
    return ""


def run(*cmd: str) -> str:
    try:
        return subprocess.run(list(cmd), capture_output=True, text=True).stdout.strip()
    except OSError:
        return ""


def platform_places(build: Path) -> tuple[list[str], set[str]]:
    """(directories, files) of the toolchain and the platform SDK the build was configured
    with: directories by real path; files as the platform lists them, never through a link."""
    dirs: list[str] = []
    files: set[str] = set()
    compiler = cache_value(build, "PALLADION_COMPILER") or cache_value(build, "CMAKE_CXX_COMPILER")
    if compiler:  # the compiler's own headers (its resource directory)
        res = run(compiler, "-print-resource-dir")
        if res:
            dirs.append(os.path.realpath(res) + "/")
    if sys.platform == "darwin":
        sdk = cache_value(build, "CMAKE_OSX_SYSROOT") or run("xcrun", "--show-sdk-path")
        if sdk:
            dirs.append(os.path.realpath(sdk) + "/")
        if compiler:  # .../<toolchain>/usr/bin/clang: the toolchain's usr (its libc++ and headers)
            dirs.append(os.path.dirname(os.path.dirname(os.path.realpath(compiler))) + "/")
        return dirs, files
    pkgs = [p for p in run("dpkg-query", "-W", "-f", "${Package}\n").splitlines()
            if PLATFORM_PACKAGES.fullmatch(p.split(":")[0])]
    if pkgs:
        files = {f for f in run("dpkg", "-L", *pkgs).splitlines() if f.startswith("/") and not os.path.islink(f)}
    return dirs, files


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
    """(object, file) per recorded dependency outside every place a build may read."""
    root, build = root.resolve(), build.resolve()
    platform_dirs, platform_files = platform_places(build)
    ok = allowed_roots(build) + platform_dirs
    outside = {p: set(objects) for p, (objects, _) in OUTSIDE.items()}  # the file itself, never through a link
    tree = Tree(root)
    crate_dirs = sorted({p.parent for p in root.rglob("Cargo.toml") if build not in p.parents
                         and "target" not in p.parts and "vendor" not in p.relative_to(root).parts})
    bad = []
    for target, paths in {**ninja_deps(build), **dep_info(build, crate_dirs)}.items():
        for p in paths:
            q = os.path.realpath(p)  # through any link, to the file itself
            if tree.where(os.path.dirname(q)) == "in" or any(q.startswith(a) for a in ok) \
                    or q in platform_files or target in outside.get(q, ()):
                continue
            bad.append((target, q))
    return bad


VERSION_SUFFIX = re.compile(r"[-.]?[0-9]+(\.[0-9]+)*$")
CACHE_ENTRY = re.compile(r"^([A-Za-z_][A-Za-z0-9_.+-]*):[A-Z]+=(/[^;]*)$")


def program_stem(name: str) -> str:
    return VERSION_SUFFIX.sub("", name) or name


def install_programs(root: Path, install: str | None = None) -> tuple[dict[str, str], set[tuple[int, int]]]:
    """The install's programs by name and by stem (the first of each in tools/env's
    order), and its program directories by identity."""
    r = subprocess.run([str(root / "tools/env"), "--program-path", *([install] if install else [])],
                       capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"check_build_deps: {r.stderr.strip()}")
    found: dict[str, str] = {}
    dirs: set[tuple[int, int]] = set()
    for d in r.stdout.splitlines():
        if os.path.isdir(d):
            st = os.stat(d)
            dirs.add((st.st_dev, st.st_ino))
            for n in sorted(os.listdir(d)):
                f = os.path.join(d, n)
                if os.path.isfile(f) and os.access(f, os.X_OK) and "." not in program_stem(n):
                    found.setdefault(n, f)
                    found.setdefault("stem:" + program_stem(n), f)
    return found, dirs


def foreign_programs(root: Path, build: Path) -> list[tuple[str, str, str]]:
    """(cache variable, cached path, the install's program of that name) for each program
    the cache names outside the install's program directories while the install provides it.
    CMake's own CMAKE_COMMAND and its siblings are the launcher, which the toolchain checks."""
    cache = build / "CMakeCache.txt"
    if not cache.is_file():
        return []
    lines = cache.read_text(errors="replace").splitlines()
    configured = next((ln.split("=", 1)[1] for ln in lines if ln.startswith("PALLADION_CONFIGURED_INSTALL:")), None)
    provided, dirs = install_programs(root, configured)  # the install the build was configured against
    bad = []
    for line in lines:
        m = CACHE_ENTRY.match(line)
        if not m or re.match(r"CMAKE_([A-Z]+_)?COMMAND$", m.group(1)):
            continue
        var, value = m.groups()
        if os.path.isdir(value):
            continue
        name = os.path.basename(value)
        ours = provided.get(name) or provided.get("stem:" + program_stem(name))
        if ours is None:
            continue
        try:  # the directory by identity; the name itself unresolved (a venv's python3 links out of it)
            st = os.stat(os.path.dirname(value))
            if (st.st_dev, st.st_ino) in dirs:
                continue
        except OSError:
            pass
        bad.append((var, value, ours))
    return bad


def main(argv: list[str]) -> int:
    if len(argv) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    build = Path(argv[0])
    rc = 0
    progs = foreign_programs(ROOT, build)
    if progs:
        print(f"check_build_deps: {build}/CMakeCache.txt names programs from outside the dependency install, "
              f"which provides them:", file=sys.stderr)
        for var, value, ours in progs:
            print(f"  {var} = {value} (the install's: {ours})", file=sys.stderr)
        print("A configure resolved them by PATH order. Configure again (tools/env cmake --preset <preset>): "
              "cmake/toolchain.cmake looks them up in the install.", file=sys.stderr)
        rc = 1
    bad = foreign(ROOT, build)
    if bad:
        targets = sorted({t for t, _ in bad})
        print(f"check_build_deps: {len(bad)} recorded dependencies of {len(targets)} objects in {build} are outside "
              f"this checkout, the dependency install, the toolchain and the platform SDK:", file=sys.stderr)
        for t, p in bad[:40]:
            print(f"  {t}: {p}", file=sys.stderr)
        if len(bad) > 40:
            print(f"  ... and {len(bad) - 40} more", file=sys.stderr)
        print("A file in another checkout: remove the build directory and build again. A header from a system "
              "prefix (/usr/local, Homebrew): the compile read it ahead of, or instead of, the install's; the "
              "include search order is wrong (cmake/toolchain.cmake). A file a build must read from there: list "
              "it in tools/lib/check_build_deps.py OUTSIDE with the objects that read it, and why.", file=sys.stderr)
        return 1
    if rc:
        return rc
    print(f"check_build_deps: every recorded dependency in {build} is in this checkout, the install, the "
          f"toolchain or the platform SDK, "
          f"and every program the install provides is the install's")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
