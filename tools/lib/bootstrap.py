"""Stage 1 of tools/bootstrap: build packages, publish the install for this lock.

Layout under $PALLADION_DEPS/<platform>/:
  pkgs/<name>-<version>-<recipe hash>/   one package, immutable once `.complete`
  <lock hash>/                           one install (a view): env.sh, env.cmake,
                                         manifest.json, bin/ links; published by rename
  cache/                                 compiler cache, shared by every install
  tools/                                 the uv and Python that run this script

A package is built in place under the bootstrap lock and becomes usable when its
`.complete` marker exists; only a view refers to packages, and a view is published
by atomic rename after every package it names is complete. So a published install
never changes, and an interrupted bootstrap leaves nothing anyone uses.

A package marked `extra = "<name>"` belongs to that extra, not to the view: only
`--extra <name>` builds it (after the extra's apt packages), into pkgs/ like any other,
and the view carries only its env, in env.sh, whether or not this machine built it.
"""

from __future__ import annotations

import argparse
import contextlib
import fcntl
import fnmatch
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import tomllib
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parents[2]
PLATFORMS = ("macos-arm64", "linux-x86_64")
KNOWN_KEYS = {
    "name", "version", "kind", "platforms", "url", "sha256", "strip", "subdir", "exclude",
    "bin", "path", "prefix_path", "env", "env_prepend", "args", "extra_args", "source_subdir",
    "after", "python", "packages", "prefix_dirs", "patches", "native", "extra", *PLATFORMS,
}
SOURCE_KINDS = {"cmake", "configure", "make", "meson"}  # the kinds that build from a source tree
EXTRA_NAME_RE = re.compile(r"^[a-z0-9][a-z0-9-]*$")


def log(msg: str) -> None:
    print(f"bootstrap: {msg}", file=sys.stderr, flush=True)


def run(cmd, **kw) -> None:
    log("$ " + " ".join(str(c) for c in cmd))
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def env_tool(arg: str) -> str:
    return subprocess.run([str(ROOT / "tools" / "env"), arg], check=True,
                          capture_output=True, text=True).stdout.strip()


# ------------------------------------------------------------------ the lock

def lock_bytes(root: Path) -> list[tuple[str, bytes]]:
    """The lock as one snapshot: deps.lock, then deps.d/*.lock in byte order."""
    out = [("deps.lock", (root / "deps.lock").read_bytes())]
    d = root / "deps.d"
    if d.is_dir():
        for name in sorted((p.name for p in d.iterdir() if p.name.endswith(".lock")), key=str.encode):
            out.append((f"deps.d/{name}", (d / name).read_bytes()))
    return out


def lock_hash_of(files: list[tuple[str, bytes]]) -> str:
    """The same digest tools/env computes (its lock_hash), over this snapshot's bytes."""
    h = hashlib.sha256()
    for name, data in files:
        h.update(name.encode() + b"\0" + data)
    return h.hexdigest()[:16]


def load_lock(files: list[tuple[str, bytes]]) -> dict:
    """deps.lock plus deps.d/*.lock: system lists are unioned, deps concatenated. A Linux
    platform's `apt_extras` ({name: [apt package, ...]}) are unioned per name: packages only
    a machine that asks for them gets (`tools/bootstrap --extra <name>`)."""
    system: dict[str, dict[str, list]] = {}
    deps: list[dict] = []
    seen: dict[str, str] = {}
    for f, data in files:
        data = tomllib.loads(data.decode())
        if data.get("schema", 1) != 1:
            raise SystemExit(f"{f}: unknown schema {data.get('schema')}")
        for plat, tbl in data.get("system", {}).items():
            if plat not in PLATFORMS:
                raise SystemExit(f"{f}: unknown platform {plat!r} in [system]")
            dst = system.setdefault(plat, {})
            for k, v in tbl.items():
                if k == "apt_extras":
                    merge_extras(f, plat, v, dst.setdefault(k, {}))
                    continue
                dst.setdefault(k, [])
                dst[k] += [x for x in v if x not in dst[k]]
        for dep in data.get("dep", []):
            name = dep.get("name")
            if not name:
                raise SystemExit(f"{f}: a [[dep]] without a name")
            if name in seen:
                raise SystemExit(f"{f}: dependency {name!r} is already defined in {seen[name]}")
            unknown = set(dep) - KNOWN_KEYS
            for plat in PLATFORMS:
                unknown |= set(dep.get(plat, {})) - KNOWN_KEYS
            if unknown:
                raise SystemExit(f"{f}: dependency {name!r} has unknown keys {sorted(unknown)}")
            seen[name] = f
            deps.append(dep)
    return {"system": system, "deps": deps}


def merge_extras(f: str, plat: str, extras, dst: dict[str, list[str]]) -> None:
    if not plat.startswith("linux-"):
        raise SystemExit(f"{f}: apt_extras in [system.{plat}]: only a Linux platform's packages come from apt")
    if not isinstance(extras, dict):
        raise SystemExit(f"{f}: apt_extras is a table of {{ <name> = [<apt package>, ...] }}")
    for name, pkgs in extras.items():
        if not EXTRA_NAME_RE.match(name):
            raise SystemExit(f"{f}: apt_extras: {name!r} is not an extra's name (lower case, digits, '-')")
        if not isinstance(pkgs, list) or not pkgs or not all(isinstance(p, str) and p for p in pkgs):
            raise SystemExit(f"{f}: apt_extras.{name} is a list of apt package names, not {pkgs!r}")
        have = dst.setdefault(name, [])
        have += [p for p in pkgs if p not in have]


def extras_of(system: dict, platform: str, names: list[str]) -> dict[str, list[str]]:
    """The packages of each extra named, in the order named; a name the lock does not
    define for this platform stops here, listing the ones it does."""
    defined = system.get(platform, {}).get("apt_extras", {})
    out: dict[str, list[str]] = {}
    for n in names:
        if n not in defined:
            raise SystemExit(f"bootstrap: no extra {n!r} for {platform} "
                             f"(the lock defines: {', '.join(sorted(defined)) or 'none'})")
        out[n] = defined[n]
    return out


def resolve(dep: dict, platform: str) -> dict | None:
    if "platforms" in dep and platform not in dep["platforms"]:
        return None
    out = {k: v for k, v in dep.items() if k not in PLATFORMS}
    out.update(dep.get(platform, {}))
    out.pop("platforms", None)
    return out


def check_recipe(d: dict, root: Path) -> None:
    """A resolved recipe's source keys: `patches` (each `{ path, sha256 }`, a file of the checkout
    whose bytes match the hash the lock gives) on a kind that builds from source, `native` on meson."""
    name = d["name"]
    if "native" in d and d.get("kind") != "meson":
        raise SystemExit(f"bootstrap: {name}: native is for the meson kind (its native file's [binaries])")
    if "native" in d and not (isinstance(d["native"], dict) and all(isinstance(v, str) and v for v in d["native"].values())):
        raise SystemExit(f"bootstrap: {name}: native is a table of {{ <meson binary> = <program or path> }}")
    # a package a template names is an input: in the recipe's key and built before it
    templated = [(f"native {k}", v) for k, v in d.get("native", {}).items()]
    templated += [(key, a) for key in ("args", "extra_args") for a in d.get(key, []) if isinstance(a, str)]
    for where, value in templated:
        for ref in re.findall(r"\{dep:([^}]*)\}", value):
            if ref not in d.get("after", []):
                raise SystemExit(f"bootstrap: {name}: {where} names {{dep:{ref}}}, which is not in its after")
    if "patches" not in d:
        return
    if d.get("kind") not in SOURCE_KINDS:
        raise SystemExit(f"bootstrap: {name}: patches is for a recipe that builds from source "
                         f"({', '.join(sorted(SOURCE_KINDS))}), not {d.get('kind')!r}")
    if not isinstance(d["patches"], list):
        raise SystemExit(f"bootstrap: {name}: patches is a list of {{ path = <file>, sha256 = <hex> }}")
    for p in d["patches"]:
        if not isinstance(p, dict) or set(p) != {"path", "sha256"} or not all(isinstance(v, str) for v in p.values()):
            raise SystemExit(f"bootstrap: {name}: each patch is {{ path = <file>, sha256 = <hex> }}, not {p!r}")
        rel = PurePosixPath(p["path"])
        if rel.is_absolute() or ".." in rel.parts:
            raise SystemExit(f"bootstrap: {name}: a patch's path is relative, inside the checkout, not {p['path']!r}")
        verify_patch(name, p, root)


def verify_patch(name: str, p: dict, root: Path) -> bytes:
    """The patch's bytes, read once and checked against the lock's hash."""
    f = root / p["path"]
    if not f.is_file():
        raise SystemExit(f"bootstrap: {name}: the patch {p['path']} is missing")
    data = f.read_bytes()
    got = hashlib.sha256(data).hexdigest()
    if got != p["sha256"]:
        raise SystemExit(f"bootstrap: {name}: the patch {p['path']} has sha256 {got}, the lock says {p['sha256']}")
    return data


def recipe_hashes(deps: list[dict], platform: str, root: Path | None = None) -> dict[str, str]:
    """A recipe's hash covers its own table and the hashes of what it builds against. A patch is
    in its table by hash, checked here against the file's bytes: a recipe whose patch changed
    without its hash is refused, and one whose hash changed with it is another recipe."""
    root = root or ROOT
    by_name = {d["name"]: d for d in deps}
    hashes: dict[str, str] = {}
    for d in deps:  # lock order: a dependency precedes what builds against it
        check_recipe(d, root)
        inputs = [*d.get("after", [])] + ([d["python"]] if "python" in d else [])
        for i in inputs:
            if i not in hashes:
                raise SystemExit(f"dependency {d['name']!r} needs {i!r}, which must come earlier in the lock")
        blob = json.dumps({"platform": platform, "recipe": d,
                           "inputs": {i: hashes[i] for i in inputs}}, sort_keys=True)
        hashes[d["name"]] = hashlib.sha256(blob.encode()).hexdigest()[:16]
    assert set(hashes) == set(by_name)
    return hashes


def check_extras(deps: list[dict], system: dict, platform: str) -> None:
    """A dependency marked `extra = "<name>"` is a package of that extra (one of the platform's
    apt_extras): built only by `tools/bootstrap --extra <name>`, never part of the install view.
    So nothing outside the extra builds against it, and it gives the view only its `env`, which
    env.sh exports whether or not this machine built it (never a bin link, a PATH entry or a
    prefix, which would name a package that may not exist)."""
    defined = system.get(platform, {}).get("apt_extras", {})
    extra_of = {d["name"]: d.get("extra") for d in deps}
    env_of: dict[str, str] = {}
    # the view's own variables, which an export of an extra's would replace on every machine
    reserved = {"PATH", "CMAKE_PREFIX_PATH", "PKG_CONFIG_PATH", "PYTHONPATH",  # and tools/env's own:
                "PALLADION_ROOT", "PALLADION_DEPS", "PALLADION_PLATFORM", "PALLADION_INSTALL"} | {
        k for d in deps if "extra" not in d for k in d.get("env_prepend", {})}
    for d in deps:
        x = d.get("extra")
        for k, v in [*d.get("env", {}).items(), *d.get("env_prepend", {}).items()] if x is None else ():
            for ref in re.findall(r"\{dep:([^}]*)\}", v):
                if extra_of.get(ref) is not None:
                    raise SystemExit(f"bootstrap: {d['name']}: {k} names {{dep:{ref}}}, a package of the extra "
                                     f"{extra_of[ref]}, which the view does not hold; export it from that extra's package")
        for k, v in d.get("env", {}).items() if x is not None else ():
            if k in reserved:
                raise SystemExit(f"bootstrap: {d['name']}: {k} is the view's own (its search paths, tools/env's variables and the base "
                                 "packages' env_prepend); a package of an extra exports only a variable of its own")
            for ref in re.findall(r"\{dep:([^}]*)\}", v):
                if ref not in d.get("after", []):
                    raise SystemExit(f"bootstrap: {d['name']}: env {k} names {{dep:{ref}}}, which is not in its after")
        if x is not None and x not in defined:
            raise SystemExit(f"bootstrap: {d['name']}: extra {x!r} is not an extra of {platform} "
                             f"(the lock defines: {', '.join(sorted(defined)) or 'none'})")
        for key in ("bin", "path", "env_prepend"):
            if x is not None and key in d:
                raise SystemExit(f"bootstrap: {d['name']}: a package of an extra lends the view only its env, not {key}")
        for i in [*d.get("after", [])] + ([d["python"]] if "python" in d else []):
            if extra_of.get(i) is not None and extra_of[i] != x:
                raise SystemExit(f"bootstrap: {d['name']} builds against {i}, a package of the extra {extra_of[i]}, "
                                 f"and is not one itself")
        for k in d.get("env", {}):
            if k in env_of and (x is not None or extra_of[env_of[k]] is not None):
                raise SystemExit(f"bootstrap: {k} is set by both {env_of[k]} and {d['name']}, one of them a package of an extra")
            env_of[k] = d["name"]


def render(ctx: "Ctx", s: str, prefix: Path, dirs: dict[str, Path]) -> str:
    """A template ({prefix}, {cache}, {dep:NAME}) against the packages' planned directories."""
    s = s.replace("{prefix}", str(prefix)).replace("{cache}", str(ctx.cache))
    return re.sub(r"\{dep:([^}]*)\}", lambda m: str(dirs[m.group(1)]), s)


def pkg_dir(ctx: "Ctx", d: dict, hashes: dict) -> Path:
    return ctx.pkgs / f"{d['name']}-{d['version']}-{hashes[d['name']]}"


# ------------------------------------------------------------------ helpers

class Ctx:
    def __init__(self, deps_root: Path, platform: str, jobs: int):
        self.deps_root = deps_root
        self.platform = platform
        self.base = deps_root / platform
        self.pkgs = self.base / "pkgs"
        self.cache = self.base / "cache"
        self.downloads = deps_root / "downloads"
        self.jobs = jobs
        self.pkg_dirs: dict[str, Path] = {}
        self.specs: dict[str, dict] = {}

    def template(self, s: str, prefix: Path) -> str:
        s = s.replace("{prefix}", str(prefix)).replace("{cache}", str(self.cache))
        for name, p in self.pkg_dirs.items():
            s = s.replace("{dep:%s}" % name, str(p))
        return s

    def lent_bins(self, dep: dict) -> list[str]:
        """The program directories the packages built so far lend to `dep`'s build: those of
        build tools (prefix_path = false) and of its declared inputs only (CMake also searches
        <dir>/.. of every PATH entry for packages)."""
        bins = []
        for name, p in self.pkg_dirs.items():
            spec = self.specs[name]
            if spec.get("prefix_path", True) and name not in dep.get("after", []):
                continue
            dirs = {p / "bin"} | {(p / b).parent for b in spec.get("bin", [])}
            bins += [str(x) for x in sorted(dirs) if x.is_dir()]
        return bins

    def build_env(self, dep: dict) -> dict:
        """Environment for building `dep`. Every package built so far lends its programs
        (build tools); only the packages `dep` names in `after` are visible as libraries,
        so a recipe's hash covers everything its output can link."""
        env = dict(os.environ)
        bins = self.lent_bins(dep)
        pcs, prefixes = [], []
        for name in dep.get("after", []):
            p = self.pkg_dirs[name]
            for pd in self.specs[name].get("prefix_dirs", ["."]):
                q = p / pd
                prefixes.append(str(q))
                for sub in ("lib/pkgconfig", "share/pkgconfig"):
                    if (q / sub).is_dir():
                        pcs.append(str(q / sub))
        if self.platform == "macos-arm64":
            bins.append("/opt/homebrew/bin")
        env["PATH"] = os.pathsep.join(bins + [env.get("PATH", "")])
        env["PKG_CONFIG_PATH"] = os.pathsep.join(pcs)
        env["CMAKE_PREFIX_PATH"] = os.pathsep.join(prefixes)
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        if self.platform == "linux-x86_64":
            env["CC"], env["CXX"] = "clang-20", "clang++-20"
        else:
            env["CC"], env["CXX"] = "clang", "clang++"
        return env


# What an extra's packages are built with, whatever the caller's environment: these variables by
# name and a fixed system PATH, then what each recipe adds (Ctx.build_env). A machine where
# tools/env sourced a published view (any dependency root's) builds them as a cold one does.
EXTRA_BUILD_NAMES = {
    "HOME", "USER", "LOGNAME", "LANG", "TZ", "TMPDIR",                        # the host's identity and locale
    "PALLADION_DEPS", "PALLADION_UV", "UV_PYTHON_INSTALL_DIR",               # tools/bootstrap's own
    "PALLADION_BUILD_LOAD", "MAKEFLAGS",                                     # how hard the machine may be loaded
    "http_proxy", "https_proxy", "no_proxy", "HTTP_PROXY", "HTTPS_PROXY", "NO_PROXY",  # how downloads leave it
}
SYSTEM_PATH = "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin"


def extra_build_environ(environ, deps_root: Path) -> dict[str, str]:
    """PALLADION_DEPS is the root this run resolved, set or defaulted: tools/env exports it even
    at the default, which tools/bootstrap leaves unset."""
    env = {k: v for k, v in environ.items() if k in EXTRA_BUILD_NAMES or k.startswith("LC_")}
    env["PATH"] = SYSTEM_PATH
    env["PALLADION_DEPS"] = str(deps_root)
    return env


@contextlib.contextmanager
def process_environ(env: dict[str, str]):
    """Run the block with exactly `env` as this process's environment (every subprocess it
    starts inherits it), and the caller's back afterwards."""
    saved = dict(os.environ)
    os.environ.clear()
    os.environ.update(env)
    try:
        yield
    finally:
        os.environ.clear()
        os.environ.update(saved)


def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def download(ctx: Ctx, url: str, sha: str) -> Path:
    ctx.downloads.mkdir(parents=True, exist_ok=True)
    dst = ctx.downloads / f"{sha[:16]}-{url.rsplit('/', 1)[-1]}"
    if dst.exists() and sha256_file(dst) == sha:
        return dst
    tmp = dst.with_name(dst.name + f".part{os.getpid()}")
    run(["curl", "-fsSL", "--retry", "3", "-o", tmp, url])
    got = sha256_file(tmp)
    if got != sha:
        tmp.unlink()
        raise SystemExit(f"{url}: sha256 {got}, lock says {sha}")
    os.replace(tmp, dst)
    return dst


def extract(archive: Path, dest: Path, strip: int = 0, subdir: str = "") -> Path:
    """Unpack into a scratch directory next to dest; return the tree's root."""
    scratch = Path(tempfile.mkdtemp(prefix=".x-", dir=dest.parent))
    if archive.name.endswith(".zip") and shutil.which("unzip"):
        run(["unzip", "-q", archive, "-d", scratch])
    else:
        run(["tar", "-xf", archive, "-C", scratch])
    root = scratch
    for _ in range(strip):
        entries = [e for e in root.iterdir() if e.name not in (".", "..")]
        if len(entries) != 1 or not entries[0].is_dir():
            raise SystemExit(f"{archive}: cannot strip a level from {root}")
        root = entries[0]
    if subdir:
        root = root / subdir
    return root


def excluder(patterns: list[str], top: Path):
    def ignore(d, names):
        rel = os.path.relpath(d, top)
        out = []
        for n in names:
            r = n if rel == "." else f"{rel}/{n}"
            if any(fnmatch.fnmatch(r, pat) for pat in patterns):
                out.append(n)
        return out
    return ignore


def place(tree: Path, prefix: Path, exclude: list[str]) -> None:
    shutil.copytree(tree, prefix, symlinks=True, ignore=excluder(exclude, tree), dirs_exist_ok=True)


# Each recipe builds in a scratch directory of its own (`work`, unique per attempt)
# and returns the finished tree, which main() publishes by renaming it to the
# package's final path. Recipes that bake absolute paths configure for the final
# path and install with DESTDIR into the scratch directory.

def staged(work: Path, prefix: Path) -> Path:
    """Where `DESTDIR=<work>/dest` puts files installed for `prefix`."""
    return work / "dest" / prefix.relative_to(prefix.anchor)


def build_archive(ctx: Ctx, dep: dict, prefix: Path, work: Path) -> Path:
    arc = download(ctx, dep["url"], dep["sha256"])
    src = extract(arc, work / "src", dep.get("strip", 0), dep.get("subdir", ""))
    tree = work / "tree"
    place(src, tree, dep.get("exclude", []))
    return tree


def build_lunarg_macos(ctx: Ctx, dep: dict, prefix: Path, work: Path) -> Path:
    arc = download(ctx, dep["url"], dep["sha256"])
    unz = work / "zip"
    unz.mkdir(parents=True)
    run(["ditto", "-x", "-k", arc, unz])
    apps = list(unz.glob("*.app"))
    if len(apps) != 1:
        raise SystemExit(f"{arc}: expected one installer app, found {apps}")
    exe = next((apps[0] / "Contents" / "MacOS").iterdir())
    sdk = work / "sdk"
    run([exe, "--root", sdk, "--accept-licenses", "--default-answer",
         "--confirm-command", "install", "com.lunarg.vulkan.core"])
    tree = work / "tree"
    place(sdk / "macOS", tree, dep.get("exclude", []))
    return tree


def apply_patches(dep: dict, src: Path) -> None:
    """Apply the recipe's patches in order (`patch -p1`, no fuzz), each read now, checked against
    its hash, and applied from the bytes checked (on stdin), not from the file read again."""
    for p in dep.get("patches", []):
        data = verify_patch(dep["name"], p, ROOT)
        cmd = ["patch", "-p1", "--forward", "--batch", "--fuzz=0", "-d", str(src)]
        log("$ " + " ".join(cmd) + f" < {p['path']}")
        r = subprocess.run(cmd, input=data, capture_output=True)
        if r.returncode:
            raise SystemExit(f"bootstrap: {dep['name']}: the patch {p['path']} does not apply:\n"
                             f"{r.stdout.decode(errors='replace')}{r.stderr.decode(errors='replace')}")


def source(ctx: Ctx, dep: dict, work: Path) -> Path:
    """The recipe's source tree, unpacked under work/src and patched."""
    arc = download(ctx, dep["url"], dep["sha256"])
    src = extract(arc, work / "src", dep.get("strip", 1))
    apply_patches(dep, src)
    return src


def build_cmake(ctx: Ctx, dep: dict, prefix: Path, work: Path) -> Path:
    src = source(ctx, dep, work)
    if dep.get("source_subdir"):
        src = src / dep["source_subdir"]
    env = ctx.build_env(dep)
    b = work / "build"
    run(["cmake", "-S", src, "-B", b, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         f"-DCMAKE_INSTALL_PREFIX={prefix}", "-DCMAKE_INSTALL_LIBDIR=lib",
         f"-DCMAKE_C_COMPILER={env['CC']}", f"-DCMAKE_CXX_COMPILER={env['CXX']}",
         *[ctx.template(a, prefix) for a in dep.get("args", [])]], env=env)
    run(["cmake", "--build", b, "--parallel", str(ctx.jobs)], env=env)
    run(["cmake", "--install", b], env={**env, "DESTDIR": str(work / "dest")})
    return staged(work, prefix)


def build_configure(ctx: Ctx, dep: dict, prefix: Path, work: Path) -> Path:
    src = source(ctx, dep, work)
    env = ctx.build_env(dep)
    b = work / "build"
    b.mkdir(parents=True)
    args = [ctx.template(a, prefix) for a in dep.get("args", []) + dep.get("extra_args", [])]
    run([src / "configure", *args], cwd=b, env=env)
    run(["make", f"-j{ctx.jobs}"], cwd=b, env=env)
    run(["make", "install", f"DESTDIR={work / 'dest'}"], cwd=b, env=env)
    return staged(work, prefix)


def build_make(ctx: Ctx, dep: dict, prefix: Path, work: Path) -> Path:
    src = source(ctx, dep, work)
    run(["make", *[ctx.template(a, prefix) for a in dep.get("args", [])], f"DESTDIR={work / 'dest'}"],
        cwd=src, env=ctx.build_env(dep))
    return staged(work, prefix)


def build_meson(ctx: Ctx, dep: dict, prefix: Path, work: Path) -> Path:
    """Meson and ninja come from the lock's build tools (a package with prefix_path = false lends
    its programs). Subprojects are never downloaded: every byte comes from the lock. `native`
    names the programs the build takes from elsewhere (a meson native file's [binaries]), each
    found before anything runs and the recipe refused by name on a machine without one."""
    env = ctx.build_env(dep)
    meson = shutil.which("meson", path=os.pathsep.join(ctx.lent_bins(dep)))  # never the machine's own
    if not meson:
        raise SystemExit(f"bootstrap: {dep['name']} is built with meson, which no package of the lock lends "
                         "(a venv holding meson, with prefix_path = false, earlier in the lock)")
    binaries = []
    for key, value in dep.get("native", {}).items():
        v = ctx.template(value, prefix)
        found = (v if os.access(v, os.X_OK) else None) if "/" in v else shutil.which(v, path=env["PATH"])
        if not found:
            raise SystemExit(f"bootstrap: {dep['name']} needs the program {v} ({key} in its native file), "
                             "which this machine does not have")
        binaries.append(f"{key} = '{found}'")
    native = work / "native.ini"
    native.write_text("\n".join(["[binaries]", *binaries]) + "\n")
    src = source(ctx, dep, work)
    b = work / "build"
    run([meson, "setup", b, src, f"--prefix={prefix}", "--libdir=lib", "--buildtype=release",
         "--wrap-mode=nodownload", f"--native-file={native}",
         *[ctx.template(a, prefix) for a in dep.get("args", [])]], env=env)
    load = os.environ.get("PALLADION_BUILD_LOAD", "")
    run(["ninja", "-C", b, "-j", str(ctx.jobs), *(["-l", load] if load.isdigit() and int(load) > 0 else [])], env=env)
    run([meson, "install", "-C", b, "--no-rebuild", "--destdir", work / "dest"], env=env)
    return staged(work, prefix)


def build_python(ctx: Ctx, dep: dict, prefix: Path, work: Path) -> Path:
    uv = os.environ["PALLADION_UV"]
    tree = work / "tree"
    inst = tree / "inst"
    run([uv, "python", "install", "--no-bin", "--install-dir", inst, dep["version"]],
        env={**os.environ, "UV_PYTHON_INSTALL_DIR": str(inst)})
    exes = sorted(inst.glob(f"cpython-{dep['version']}-*/bin/python3"))
    if len(exes) != 1:
        raise SystemExit(f"python: expected one interpreter under {inst}, found {exes}")
    (tree / "bin").mkdir()
    (tree / "bin" / "python3").symlink_to(os.path.relpath(exes[0], tree / "bin"))  # relocatable
    return tree


def build_venv(ctx: Ctx, dep: dict, prefix: Path, work: Path) -> Path:
    uv = os.environ["PALLADION_UV"]
    py = ctx.pkg_dirs[dep["python"]] / "bin" / "python3"
    tree = work / "tree"
    run([uv, "venv", "--quiet", "--relocatable", "--python", py.resolve(), tree])
    run([uv, "pip", "install", "--quiet", "--python", tree / "bin" / "python3", *dep.get("packages", [])])
    return tree


RECIPES = {
    "archive": build_archive, "lunarg-macos": build_lunarg_macos, "cmake": build_cmake,
    "configure": build_configure, "make": build_make, "meson": build_meson, "python": build_python,
    "venv": build_venv,
}


# ------------------------------------------------------------------ system prerequisites

def missing_prerequisites(root: Path, which=shutil.which, run=subprocess.run) -> list[str]:
    """What a machine must have before the bootstrap can build anything, and it installs
    neither: a C toolchain (`cc`) and rustup with the Rust that rust-toolchain.toml pins."""
    out = []
    if not which("cc"):
        out.append("a C toolchain (`cc`: Xcode's command line tools on macOS, build-essential on Ubuntu)")
    channel = tomllib.loads((root / "rust-toolchain.toml").read_text())["toolchain"]["channel"]
    rustup = which("rustup") or which("rustup", path=str(Path.home() / ".cargo/bin"))
    if not rustup:
        out.append(f"rustup with Rust {channel} (https://rustup.rs, then `rustup toolchain install {channel}`)")
    else:
        # from outside the checkout and with auto-install off: rustup would otherwise install
        # the pinned toolchain itself, which this check leaves to whoever runs it
        listed = run([rustup, "toolchain", "list"], capture_output=True, text=True, cwd="/",
                     env={**os.environ, "RUSTUP_AUTO_INSTALL": "0"}).stdout.split("\n")
        if not any(line.split()[:1] and line.split()[0].startswith(f"{channel}-") for line in listed):
            out.append(f"Rust {channel}, which rust-toolchain.toml pins (`rustup toolchain install {channel}`)")
    return out


RETRY_WAITS = (10, 20, 30, 40, 0)  # seconds after each failed attempt: five over about two minutes


def retrying(step, service: str, waits=RETRY_WAITS, sleep=time.sleep) -> None:
    """Run `step` until it succeeds, waiting `waits` between attempts; the last failure
    names the outside service it needs."""
    for i, wait in enumerate(waits):
        try:
            return step()
        except subprocess.CalledProcessError as e:
            if i == len(waits) - 1:
                raise SystemExit(f"bootstrap: {service} did not answer after {len(waits)} attempts "
                                 f"(last: {' '.join(map(str, e.cmd))} exited {e.returncode}); run again later")
            log(f"{service} failed (attempt {i + 1} of {len(waits)}); retrying in {wait} s")
            sleep(wait)


def candidate(policy: str, pkg: str) -> str | None:
    """The candidate version `apt-cache policy` gives for exactly `pkg`. apt reads a name
    with a regular-expression character (`g++-14`) as a pattern when no package has that
    name, and then reports the packages it matches instead: only `pkg`'s own block counts."""
    block = None
    for ln in policy.splitlines():
        if ln and not ln[0].isspace():
            block = ln.rstrip(":")
        elif block == pkg and ln.strip().startswith("Candidate:"):
            v = ln.split(":", 1)[1].strip()
            return None if v == "(none)" else v
    return None


def uninstallable(pkgs: list[str]) -> list[str]:
    """The packages apt has no candidate for from the sources configured now (names
    only: the lock states no versions)."""
    out = []
    for p in pkgs:
        r = subprocess.run(["apt-cache", "policy", p], capture_output=True, text=True, check=True,
                           env={**os.environ, "LC_ALL": "C"})
        if candidate(r.stdout, p) is None:
            out.append(p)
    return out


def active_apt_entries(etc: Path = Path("/etc/apt")) -> str:
    """The text of the source entries apt reads: sources.list, and *.list and *.sources
    under sources.list.d (apt ignores other names, such as *.save)."""
    files = [etc / "sources.list", *sorted((etc / "sources.list.d").glob("*.list")),
             *sorted((etc / "sources.list.d").glob("*.sources"))]
    lines = []
    for f in files:
        if f.is_file():
            lines += [ln for ln in f.read_text(errors="replace").splitlines() if not ln.lstrip().startswith("#")]
    return "\n".join(lines)


def source_configured(src: dict, etc: Path = Path("/etc/apt")) -> bool:
    entries = active_apt_entries(etc)
    if "ppa" in src:
        return any(f"{host}/{src['ppa']}/" in entries for host in ("ppa.launchpadcontent.net", "ppa.launchpad.net"))
    url, suite = src["list"].split()[1:3]
    return any(url.rstrip("/") in ln and suite in ln for ln in entries.splitlines())


def add_source(src: dict, sudo: list[str]) -> None:
    if "ppa" in src:
        retrying(lambda: run([*sudo, "add-apt-repository", "-y", "-n", f"ppa:{src['ppa']}"]),
                 f"Launchpad (ppa:{src['ppa']})")
        return
    host = src["key"].split("/")[2]
    key = []
    retrying(lambda: key.append(subprocess.run(["curl", "-fsSL", "--connect-timeout", "20", "--max-time", "120",
                                                src["key"]], check=True, capture_output=True).stdout), host)
    run([*sudo, "tee", f"/etc/apt/trusted.gpg.d/{src['name']}.asc"], input=key[-1], stdout=subprocess.DEVNULL)
    run([*sudo, "tee", f"/etc/apt/sources.list.d/{src['name']}.list"],
        input=(src["list"] + "\n").encode(), stdout=subprocess.DEVNULL)


def ensure_system(ctx: Ctx, system: dict, dry: bool) -> list[tuple[str, str]]:
    req = system.get(ctx.platform, {})
    found: list[tuple[str, str]] = []
    if ctx.platform == "macos-arm64":
        if subprocess.run(["xcrun", "--find", "clang++"], capture_output=True).returncode:
            raise SystemExit("Xcode (or its command line tools) is required: xcode-select --install")
        for f in req.get("brew", []):
            r = subprocess.run(["brew", "list", "--versions", f], capture_output=True, text=True)
            if r.returncode and not dry:
                run(["brew", "install", f])
                r = subprocess.run(["brew", "list", "--versions", f], capture_output=True, text=True)
            found.append((f"brew:{f}", r.stdout.split()[-1] if r.stdout.strip() else "missing"))
        return found
    return ensure_apt(req.get("apt", []), req.get("apt_sources", []), dry)


def missing_apt(pkgs: list[str]) -> list[str]:
    """The packages not installed on this machine now (dpkg's own record)."""
    out = []
    for p in pkgs:
        r = subprocess.run(["dpkg-query", "-W", "-f=${Status} ${Version}", p], capture_output=True, text=True)
        if " ok installed" not in r.stdout:  # "hold ok installed" is installed too
            out.append(p)
    return out


def apt_versions(pkgs: list[str]) -> list[tuple[str, str]]:
    out = []
    for p in pkgs:
        r = subprocess.run(["dpkg-query", "-W", "-f=${Version}", p], capture_output=True, text=True)
        out.append((f"apt:{p}", r.stdout.strip() or "missing"))
    return out


def ensure_apt(pkgs: list[str], sources: list[dict], dry: bool) -> list[tuple[str, str]]:
    """Install the packages of `pkgs` this machine lacks, with `sudo -n` (never a prompt),
    adding `sources` only for a package without a candidate; return each one's version."""
    miss = missing_apt(pkgs)
    if miss and not dry:
        sudo = [] if os.geteuid() == 0 else ["sudo", "-n"]
        retrying(lambda: run([*sudo, "apt-get", "update", "-q", "--error-on=any"]), "the Ubuntu package index")
        # A source is added only while a package is still without a candidate of its own,
        # one source at a time in the lock's order, and never twice. Asked before installing,
        # not after a failed install: apt-get exits 0 having installed what a name such as
        # `g++-14` matched as a pattern.
        for src in sources:
            if not uninstallable(miss) or source_configured(src):
                continue
            add_source(src, sudo)
            retrying(lambda: run([*sudo, "apt-get", "update", "-q", "--error-on=any"]), "the Ubuntu package index")
        # stop before apt installs what a name without a package of its own matches
        if none := uninstallable(miss):
            raise SystemExit("bootstrap: no configured source offers " + ", ".join(none) +
                             " (see apt_sources in deps.lock)")
        retrying(lambda: run([*sudo, "apt-get", "install", "-y", "-q", *miss]), "the Ubuntu package archive")
        if still := missing_apt(pkgs):
            raise SystemExit("bootstrap: these packages are still not installed: " + ", ".join(still))
    return apt_versions(pkgs)


def refuse_without_sudo(extras: dict[str, list[str]]) -> None:
    """Stop, naming them, when the extras' apt packages are missing and cannot be installed here."""
    miss = missing_apt([p for ps in extras.values() for p in ps])
    if miss and os.geteuid() != 0 and not passwordless_sudo():
        raise SystemExit(f"bootstrap: the extra {', '.join(extras)} needs {', '.join(miss)}, and this machine has "
                         "no passwordless sudo (`sudo -n`), so nothing was installed; have someone with sudo run "
                         f"`sudo apt-get install {' '.join(miss)}`, then run this again")


def ensure_extras(ctx: Ctx, system: dict, extras: dict[str, list[str]], dry: bool) -> list[tuple[str, str, str]]:
    """Install the extras' packages this machine lacks, as the base list's are; return
    (extra, package, version) for each. Without passwordless sudo, stop before apt, naming
    them: the base install is published already and stays as it is."""
    req = system.get(ctx.platform, {})
    pkgs = [p for ps in extras.values() for p in ps]
    if not dry:
        refuse_without_sudo(extras)
    ensure_apt(pkgs, req.get("apt_sources", []), dry)
    return [(name, *pv) for name, ps in extras.items() for pv in apt_versions(ps)]


def passwordless_sudo() -> bool:
    try:
        return subprocess.run(["sudo", "-n", "true"], capture_output=True).returncode == 0
    except OSError:  # no sudo at all
        return False


def print_extras(found: list[tuple[str, str, str]]) -> None:
    for name, pkg, version in found:
        print(f"extra {name}: {pkg} {version}")


def require_extras(system: dict, platform: str, names: list[str], environ=os.environ,
                   built: list[tuple[dict, Path, str]] = ()) -> None:
    """`tools/bootstrap --require-extra`: pass only where every package of each extra is
    installed on this machine now, its apt packages and the packages of the lock it builds
    (`built`: (dependency, its directory, recipe hash)), printing their versions; otherwise
    fail, naming the extra, what is missing, the machine and the command that fixes it."""
    extras = extras_of(system, platform, names)
    for name, pkgs in extras.items():
        miss = missing_apt(pkgs) + [f"the package {d['name']} {d['version']} (not built)"
                                    for d, p, _ in built if d["extra"] == name and not is_complete(p)]
        if miss:
            machine = environ.get("PALLADION_GATE_MACHINE", "")
            if environ.get("GITHUB_ACTIONS") == "true":
                where = "this hosted runner"
                fix = (f"name it in the role's bootstrap_extras in ci/hosts.toml, so the workflow runs "
                       f"`tools/bootstrap --extra {name}`")
            elif machine and machine != "local":
                where, fix = machine, f"run `tools/on {machine} tools/bootstrap --extra {name}`"
            else:
                where, fix = "this machine", f"run `tools/bootstrap --extra {name}` there"
            raise SystemExit(f"bootstrap: the extra {name!r} is not installed on {where}: "
                             f"{', '.join(miss)} missing; {fix}")
    print_extras([(name, *pv) for name, ps in extras.items() for pv in apt_versions(ps)])
    print_extra_packages([(d, h) for d, _, h in built if d["extra"] in extras])


def is_complete(prefix: Path) -> bool:
    """A package exists only once published, complete: recipe.json is written before the rename."""
    return prefix.is_dir() and (prefix / "recipe.json").is_file()


def print_extra_packages(built: list[tuple[dict, str]]) -> None:
    for d, h in built:
        print(f"extra {d['extra']}: {d['name']} {d['version']} ({d['kind']}) {h}")


# ------------------------------------------------------------------ the install view

def write_view(ctx: Ctx, deps: list[dict], hashes: dict, lock_hash: str, dest: Path,
               extra_env: dict[str, str] | None = None) -> None:
    """The view of the base packages `deps`. `extra_env` (the env of the extras' packages) is
    exported by env.sh alone: those packages may be absent here, so no build reads them."""
    stage = Path(tempfile.mkdtemp(prefix=f".staging-{lock_hash}-", dir=ctx.base))
    (stage / "bin").mkdir()
    path_dirs, prefixes, pcs = [str(dest / "bin")], [], []
    env: dict[str, str] = {}
    prepend: dict[str, list[str]] = {}
    for d in deps:
        p = ctx.pkg_dirs[d["name"]]
        for b in d.get("bin", []):
            link = stage / "bin" / Path(b).name
            if link.exists() or link.is_symlink():
                raise SystemExit(f"two dependencies provide bin/{link.name}")
            if not (p / b).exists():
                raise SystemExit(f"{d['name']}: bin entry {b} does not exist in {p}")
            link.symlink_to(p / b)
        path_dirs += [str(p / x) for x in d.get("path", [])]
        for pd in d.get("prefix_dirs", ["."]):
            q = (p / pd).resolve() if pd != "." else p
            if d.get("prefix_path", True):
                prefixes.append(str(q))
            for sub in ("lib/pkgconfig", "share/pkgconfig"):
                if (q / sub).is_dir():
                    pcs.append(str(q / sub))
        for k, v in d.get("env", {}).items():
            env[k] = ctx.template(v, p)
        for k, v in d.get("env_prepend", {}).items():
            prepend.setdefault(k, []).append(ctx.template(v, p))

    def q(s: str) -> str:
        return "'" + s.replace("'", "'\\''") + "'"

    sh = ["# Generated by tools/bootstrap; immutable. Sourced by tools/env.",
          f"export PATH={q(':'.join(path_dirs))}\":$PATH\"",
          f"export CMAKE_PREFIX_PATH={q(':'.join(prefixes))}",
          f"export PKG_CONFIG_PATH={q(':'.join(pcs))}"]
    sh += [f"export {k}={q(v)}" for k, v in sorted({**env, **(extra_env or {})}.items())]
    sh += [f"export {k}={q(':'.join(v))}\"${{{k}:+:${k}}}\"" for k, v in sorted(prepend.items())]
    (stage / "env.sh").write_text("\n".join(sh) + "\n")

    def cq(s: str) -> str:
        return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'

    cm = ["# Generated by tools/bootstrap; immutable. Included by cmake/toolchain.cmake.",
          f"set(PALLADION_PREFIXES {cq(';'.join(prefixes))})",
          f"set(ENV{{PKG_CONFIG_PATH}} {cq(':'.join(pcs))})",
          f"set(PALLADION_INSTALL_BIN {cq(str(dest / 'bin'))})"]
    cm += [f"set(ENV{{{k}}} {cq(v)})" for k, v in sorted(env.items())]
    cm += [f"set(PALLADION_ENV_{k} {cq(v)})" for k, v in sorted(env.items())]
    (stage / "env.cmake").write_text("\n".join(cm) + "\n")

    manifest = {"lock_hash": lock_hash, "platform": ctx.platform, "created": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
                "packages": [{"name": d["name"], "version": d["version"], "kind": d["kind"],
                              "recipe": hashes[d["name"]], "dir": str(ctx.pkg_dirs[d["name"]])} for d in deps]}
    (stage / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    os.rename(stage, dest)


# ------------------------------------------------------------------ inventory and gc

def dir_size(p: Path) -> int:
    total = 0
    for dp, dns, fns in os.walk(p):
        for n in fns:
            try:
                st = os.lstat(os.path.join(dp, n))
                total += st.st_blocks * 512
            except OSError:
                pass
    return total


def gb(n: int) -> str:
    return f"{n / 1e9:.2f} GB"


def live_roots() -> set[Path]:
    """Every checkout on this machine that a build may use."""
    roots: set[Path] = set()
    r = subprocess.run(["git", "-C", str(ROOT), "worktree", "list", "--porcelain"], capture_output=True, text=True)
    for line in r.stdout.splitlines():
        if line.startswith("worktree "):
            roots.add(Path(line[9:]))
    home = Path.home()
    for pat in ("c1/*", "actions-runner-work/*/*/*"):  # tools/on checkouts, CI runner checkouts
        roots |= {p for p in home.glob(pat) if p.is_dir()}
    roots |= {Path(p) for p in os.environ.get("PALLADION_GC_EXTRA_ROOTS", "").split(":") if p}
    return {r for r in roots if (r / "tools" / "env").is_file() and (r / "deps.lock").is_file()}


def lock_hash_at(root: Path) -> str | None:
    r = subprocess.run([str(root / "tools" / "env"), "--lock-hash"], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


def live_extra_packages(ctx: Ctx, roots: set[Path]) -> set[str] | None:
    """The package directories the extras of these checkouts' locks name (no view lists them);
    None when a lock cannot be read here, so that gc cannot tell what that checkout needs."""
    out: set[str] = set()
    for root in sorted(roots):
        try:
            deps = [r for r in (resolve(d, ctx.platform) for d in load_lock(lock_bytes(root))["deps"]) if r]
            hashes = recipe_hashes(deps, ctx.platform, root)
        except (SystemExit, OSError, ValueError) as e:
            log(f"cannot read the lock of {root} ({e}); keeping every package")
            return None
        out |= {pkg_dir(ctx, d, hashes).name for d in deps if "extra" in d}
    return out


def inventory(ctx: Ctx, gc: bool) -> None:
    roots = live_roots()
    live = {h for h in map(lock_hash_at, roots) if h}
    extra_pkgs = live_extra_packages(ctx, roots)
    views = sorted(p for p in ctx.base.iterdir() if p.is_dir() and (p / "manifest.json").is_file()) if ctx.base.is_dir() else []
    keep_pkgs: set[str] = set()
    print(f"installs under {ctx.base}:")
    for v in views:
        m = json.loads((v / "manifest.json").read_text())
        pk = [Path(p["dir"]) for p in m["packages"]]
        size = sum(dir_size(p) for p in pk if p.exists())
        state = "live" if v.name in live else "unreferenced"
        print(f"  {v.name}  {state:12}  {len(pk)} packages, {gb(size)}  ({m['created']})")
        if v.name in live:
            keep_pkgs |= {p.name for p in pk}
    print(f"packages under {ctx.pkgs}:")
    pkgs = sorted(p for p in ctx.pkgs.iterdir() if p.is_dir() and not p.name.startswith(".")) if ctx.pkgs.is_dir() else []
    removable = []
    for p in pkgs:
        s = dir_size(p)
        state = "live" if p.name in keep_pkgs or extra_pkgs is None or p.name in extra_pkgs else "unreferenced"
        print(f"  {p.name:55} {state:12} {gb(s)}")
        if state != "live":
            removable.append(p)
    if not gc:
        return
    for v in views:
        if v.name not in live:
            log(f"removing install {v}")
            shutil.rmtree(v)
    for p in removable:
        log(f"removing package {p}")
        shutil.rmtree(p)


# ------------------------------------------------------------------ main

def main() -> int:
    ap = argparse.ArgumentParser(prog="tools/bootstrap", description=__doc__.splitlines()[0])
    ap.add_argument("--dry-run", action="store_true", help="print what would be built and stop")
    ap.add_argument("--jobs", type=int, default=0, help="build parallelism (default: half the CPUs on macOS, all on Linux)")
    ap.add_argument("--list", action="store_true", help="list installs and packages with sizes and whether a current checkout uses them")
    ap.add_argument("--gc", action="store_true", help="remove installs and packages no current checkout's lock refers to")
    ap.add_argument("--extra", action="append", default=[], metavar="NAME",
                    help="also install the lock's apt_extras NAME on this machine, then build the lock's "
                         "packages marked extra = NAME (repeatable)")
    ap.add_argument("--require-extra", action="append", default=[], metavar="NAME",
                    help="install nothing: fail unless every package of extra NAME, apt's and the lock's, is "
                         "installed here now (repeatable)")
    a = ap.parse_args()
    if a.require_extra and (a.extra or a.dry_run or a.list or a.gc):
        ap.error("--require-extra only checks this machine; run it on its own")

    platform = env_tool("--platform")
    deps_root = Path(os.environ.get("PALLADION_DEPS") or Path.home() / ".local/share/palladion-deps")
    ncpu = os.cpu_count() or 4
    jobs = a.jobs or (max(2, ncpu // 2) if platform == "macos-arm64" else ncpu)
    ctx = Ctx(deps_root, platform, jobs)

    if a.list or a.gc:
        ctx.base.mkdir(parents=True, exist_ok=True)
        with open(ctx.base / ".bootstrap.lock", "w") as lk:
            fcntl.flock(lk, fcntl.LOCK_EX)
            inventory(ctx, a.gc)
        return 0
    if a.require_extra:
        lock = load_lock(lock_bytes(ROOT))
        deps = [r for r in (resolve(d, platform) for d in lock["deps"]) if r is not None]
        hashes = recipe_hashes(deps, platform)
        check_extras(deps, lock["system"], platform)
        require_extras(lock["system"], platform, a.require_extra,
                       built=[(d, pkg_dir(ctx, d, hashes), hashes[d["name"]]) for d in deps if "extra" in d])
        return 0

    if missing := missing_prerequisites(ROOT):
        raise SystemExit("bootstrap: this machine needs, before anything is built:\n" +
                         "".join(f"  - {m}\n" for m in missing))
    snapshot = lock_bytes(ROOT)
    lock = load_lock(snapshot)
    lock_hash = lock_hash_of(snapshot)
    if env_tool("--lock-hash") != lock_hash:
        raise SystemExit("bootstrap: the lock changed while it was read, or tools/env hashes it differently; run again")
    dest = ctx.base / lock_hash
    deps = [r for r in (resolve(d, platform) for d in lock["deps"]) if r is not None]
    hashes = recipe_hashes(deps, platform)
    check_extras(deps, lock["system"], platform)
    extras = extras_of(lock["system"], platform, a.extra)
    base = [d for d in deps if "extra" not in d]
    wanted = [d for d in deps if d.get("extra") in extras]  # the packages of the extras asked for

    def plan(ds: list[dict]) -> None:
        for d in ds:
            p = pkg_dir(ctx, d, hashes)
            print(f"{d['name']:18} {d['version']:12} {'reuse' if is_complete(p) else 'build'}  {p}")

    if dest.is_dir() and (a.dry_run or not extras):
        print_versions(dest, "present")
        print_extras(ensure_extras(ctx, lock["system"], extras, dry=True))
        plan(wanted)
        return 0
    if a.dry_run:
        plan(base + wanted)
        print_extras(ensure_extras(ctx, lock["system"], extras, dry=True))
        return 0

    packaged = {x: extras[x] for x in extras if any(d["extra"] == x for d in wanted)}

    ctx.base.mkdir(parents=True, exist_ok=True)
    with open(ctx.base / ".bootstrap.lock", "w") as lk:
        try:
            fcntl.flock(lk, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            log("waiting for another bootstrap on this machine")
            fcntl.flock(lk, fcntl.LOCK_EX)
        # The apt packages of an extra that builds packages come first: a machine that cannot get
        # them is refused by name before anything is built. An extra of apt packages alone comes
        # after the base install, which stands if it fails.
        found = ensure_extras(ctx, lock["system"], packaged, dry=False)
        if dest.is_dir():
            print_versions(dest, "present")
        else:
            # the extras' exports name their packages where they will be, whether built here or not
            planned = {d["name"]: pkg_dir(ctx, d, hashes) for d in deps}
            extra_env = {k: render(ctx, v, planned[d["name"]], planned) for d in deps if "extra" in d
                         for k, v in d.get("env", {}).items()}
            publish(ctx, lock, base, hashes, lock_hash, dest, extra_env)
        # after the view, which never records them: an extra that fails leaves the base install whole.
        # Its apt packages first, then the packages of the lock it builds, which may need them; each
        # extra's packages build beside the base packages and its own only, as when asked for alone.
        found += ensure_extras(ctx, lock["system"], {x: extras[x] for x in extras if x not in packaged}, dry=False)
        print_extras(sorted(found, key=lambda f: list(extras).index(f[0])))
        # every program an extra's recipes run (downloads, unpacking, patch, uv, the build) gets the
        # environment constructed by name, so a warm machine builds them as a cold one does
        with process_environ(extra_build_environ(os.environ, deps_root)):
            for x in extras:
                ctx.specs = {d["name"]: d for d in base}
                ctx.pkg_dirs = {d["name"]: pkg_dir(ctx, d, hashes) for d in base}
                for name, secs in build_packages(ctx, [d for d in wanted if d["extra"] == x], hashes).items():
                    log(f"built {name} in {secs:.0f} s")
        print_extra_packages([(d, hashes[d["name"]]) for d in wanted])
    return 0


def publish(ctx: Ctx, lock: dict, deps: list[dict], hashes: dict, lock_hash: str, dest: Path,
            extra_env: dict[str, str] | None = None) -> None:
    """Build what the lock's base packages lack and publish the view, by rename."""
    system = ensure_system(ctx, lock["system"], dry=False)
    built = build_packages(ctx, deps, hashes)
    write_view(ctx, deps, hashes, lock_hash, dest, extra_env)
    for name, secs in built.items():
        log(f"built {name} in {secs:.0f} s")
    for k, v in system:
        print(f"{k:24} {v}")
    print_versions(dest, "published")


def build_packages(ctx: Ctx, deps: list[dict], hashes: dict) -> dict[str, float]:
    """Build, in lock order, the packages of `deps` this machine lacks; each is published under
    pkgs/ by rename once complete. Returns the seconds each build took."""
    (ctx.pkgs / ".build").mkdir(parents=True, exist_ok=True)
    built = {}
    for d in deps:
        prefix = pkg_dir(ctx, d, hashes)
        ctx.specs[d["name"]] = d
        if prefix.is_dir() and not (prefix / "recipe.json").is_file():
            shutil.rmtree(prefix)  # left half-built by a bootstrap that built in place
        if not prefix.is_dir():  # a package exists only once published, complete
            t0 = time.time()
            log(f"building {d['name']} {d['version']} ({d['kind']}) for {prefix}")
            work = Path(tempfile.mkdtemp(prefix=f"{prefix.name}.", dir=ctx.pkgs / ".build"))
            try:
                tree = RECIPES[d["kind"]](ctx, d, prefix, work)
                (tree / "recipe.json").write_text(json.dumps(d, indent=2, sort_keys=True) + "\n")
                os.rename(tree, prefix)
            finally:
                shutil.rmtree(work, ignore_errors=True)
            built[d["name"]] = time.time() - t0
        ctx.pkg_dirs[d["name"]] = prefix
    return built


def print_versions(dest: Path, state: str) -> None:
    m = json.loads((dest / "manifest.json").read_text())
    print(f"install {dest} ({state})")
    for p in m["packages"]:
        print(f"  {p['name']:18} {p['version']:12} {p['kind']:13} {p['recipe']}")


if __name__ == "__main__":
    sys.exit(main())
