"""Which tests a gate job may leave out on this machine because nothing they read has changed since they
last passed here (ci/unchanged.toml says of which programs that is asked).

A test's *reading* is a digest over everything its verdict depends on:
- every file its program is made from, by content: what `ninja -t inputs` names for the program (sources,
  libraries, generated files) and what each of its compiles recorded reading (`ninja -t deps`: headers, this
  checkout's, the install's and the system's);
- the compile and link commands (`ninja -t commands`), so a flag counts as a source does;
- the compiler, the system's packages (Linux) or build (macOS), and the processor;
- the test's own command and properties, the test preset, and the environment's PALLADION_*, PLD_*, GTEST_*
  and sanitizer variables, but for those that name the run.
Paths inside the checkout count by their place in it, so another checkout of the same files reads the same.

That is all of it only for a program that opens no file and asks no other process, which is why the programs
are named one by one, each with the reason, and never inferred. The rule errs toward running: a test runs
unless this machine holds a record that the same reading passed here within KEEP_DAYS, and whatever cannot be
told (a program that does not build, no record of an object's headers, a stale one, a file that is gone, any
error at all) runs everything. The programs are built first, so that what is read is what they are made from:
ninja's second or two when they are. Nothing is left out on a hosted runner, in a shard, outside a gate
job, or in a run given `--all-tests`.

The records are ~/.local/share/palladion-gate/unchanged/<preset>/<program>.json, written by the gate job in
which the tests passed. A test that is about to run loses its record first (`forget`), so one that then fails,
or never ends, runs again next time, whatever it did before. tools/lib/shard.py asks before it starts ctest,
says what it leaves out and why, and tells `passed` of what ran.
"""

from __future__ import annotations

import contextlib
import fcntl
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
import time
import tomllib
from pathlib import Path

import check_build_deps

ROOT = Path(__file__).resolve().parents[2]
CONFIG = ROOT / "ci/unchanged.toml"
STORE = Path.home() / ".local/share/palladion-gate/unchanged"
KEEP_DAYS = 14
KEEP_READINGS = 40  # of one program: branches take turns on a machine
ENV_RE = re.compile(r"^(PALLADION|PLD|GTEST|ASAN|UBSAN|TSAN|LSAN)_")
# what names the run and not what it does
ENV_RUN_RE = re.compile(r"^PALLADION_(GATE_.*|ARTIFACTS|RUNTIME_DIR|ROOT|ALL_TESTS|BUILD_LOAD|MEASURE_.*|LAND.*|SCCACHE_NICE)$")


class CannotTell(Exception):
    """Why the tests of a program run whatever the records say."""


def kept_here(env=os.environ) -> bool:
    """Whether this run is a whole job of the gate on one of its machines: nothing else reads or makes a record."""
    return bool(env.get("PALLADION_GATE_RUN_ID")) and env.get("GITHUB_ACTIONS") != "true" and not env.get("PALLADION_GATE_SHARDS")


def programs() -> set[str]:
    return set(tomllib.loads(CONFIG.read_text()).get("programs", {})) if CONFIG.is_file() else set()


def ninja(build: Path, *args: str) -> str:
    exe = check_build_deps.cache_value(build, "CMAKE_MAKE_PROGRAM") or "ninja"
    r = subprocess.run([exe, "-C", str(build), *args], capture_output=True, text=True)
    if r.returncode:
        raise CannotTell(f"ninja {' '.join(args[:2])}: {(r.stderr or r.stdout).strip()[-200:]}")
    return "\n".join(x for x in r.stdout.splitlines() if not x.startswith("ninja: Entering directory"))


def said(*cmd: str) -> str:
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode or not r.stdout.strip():
        raise CannotTell(f"{cmd[0]} did not say what it is")
    return r.stdout.strip()


class Reader:
    """The readings of one build directory's tests; every file is hashed once."""

    def __init__(self, build: Path, preset: str, env=os.environ):
        self.build, self.preset, self.env = build.resolve(), preset, env
        self.hashes: dict[str, str] = {}
        self.of_program: dict[str, dict[str, str]] = {}
        self.common = self.machine()

    def placed(self, text: str) -> str:
        """`text` with this checkout's place taken out of it."""
        for root in sorted({str(ROOT), os.path.realpath(ROOT)}, key=len, reverse=True):
            text = text.replace(root, "<checkout>")
        return text

    def machine(self) -> dict[str, str]:
        compiler = check_build_deps.cache_value(self.build, "PALLADION_COMPILER") or \
            check_build_deps.cache_value(self.build, "CMAKE_CXX_COMPILER")
        if not compiler:
            raise CannotTell("the build does not name its compiler")
        presets = json.loads((ROOT / "CMakePresets.json").read_text())
        test = next((p for p in presets.get("testPresets", []) if p["name"] == self.preset), None)
        if test is None:
            raise CannotTell(f"no test preset {self.preset!r}")
        out = {"the compiler": said(compiler, "--version"), "the test preset": json.dumps(test, sort_keys=True),
               "the environment": json.dumps({k: self.placed(v) for k, v in sorted(self.env.items())
                                              if ENV_RE.match(k) and not ENV_RUN_RE.match(k)})}
        if sys.platform == "darwin":
            out["the system"] = said("sw_vers") + said("sysctl", "-n", "machdep.cpu.brand_string")
        else:
            cpu = next((x for x in Path("/proc/cpuinfo").read_text().splitlines() if x.startswith("model name")), "")
            out["the system"] = platform.release() + cpu
            out["the system's packages"] = self.content(Path("/var/lib/dpkg/status"))
        return out

    def content(self, p: Path) -> str:
        key = str(p)
        if key not in self.hashes:
            try:
                data = p.read_bytes()
                if key.startswith(f"{self.build}/"):  # a generated file may list the checkout's own by their full paths
                    data = data.replace(os.fsencode(os.path.realpath(ROOT)), b"<checkout>")
                self.hashes[key] = hashlib.sha256(data).hexdigest()
            except OSError as e:
                raise CannotTell(f"{self.placed(key)} cannot be read ({e.strerror})") from None
        return self.hashes[key]

    def program(self, exe: Path) -> dict[str, str]:
        """What the program at `exe` is made from: place -> content, and its commands."""
        name = str(exe.resolve().relative_to(self.build))
        if name not in self.of_program:
            files = [x for x in ninja(self.build, "-t", "inputs", name).splitlines() if x.strip()]
            objects = [x for x in files if x.endswith((".o", ".obj"))]
            if not objects:
                raise CannotTell(f"the build graph names no object of {name}")
            read: set[Path] = set()
            seen: set[str] = set()
            for line in ninja(self.build, "-t", "deps", *objects).splitlines():
                if line.startswith(" "):
                    read.add(self.build / line.strip())
                elif m := re.fullmatch(r"(.+): #deps \d+, deps mtime \d+ \((VALID|STALE)\)", line):
                    if m[2] != "VALID":
                        raise CannotTell(f"{m[1]}'s record of its headers is stale")
                    seen.add(m[1])
                elif line.strip():
                    raise CannotTell(f"ninja -t deps: {line.strip()[:120]}")
            if missing := [x for x in objects if x not in seen]:
                raise CannotTell(f"no record of the headers of {missing[0]}")
            commands = ninja(self.build, "-t", "commands", name)
            # Objects, and the archives the graph makes of them, stand for what they are made from, which is read
            # instead: their own bytes may name the checkout. Any other archive (Cargo's) is read itself.
            made = set(objects) | set(re.findall(r"/(?:llvm-)?ar(?:-\d+)? qc (\S+\.a) ", commands))
            out: dict[str, str] = {}
            for x in {*files, *map(str, read)} - made:
                p = Path(os.path.normpath(self.build / x))
                if p.is_dir() or not p.exists() and str(p).startswith(f"{self.build}/"):
                    continue  # a name in the graph that is no file (a target's)
                out[self.placed(str(p))] = self.content(p)
            out["its commands"] = hashlib.sha256(self.placed(commands).encode()).hexdigest()
            self.of_program[name] = out
        return self.of_program[name]

    def test(self, t: dict) -> tuple[str, dict[str, str]]:
        """(the digest of a ctest test's reading, its parts by name)."""
        parts = {**self.common, **self.program(Path(t["command"][0])),
                 "its test": self.placed(json.dumps([t["command"], sorted(t.get("properties", []), key=lambda p: p["name"])],
                                                    sort_keys=True))}
        return hashlib.sha256(json.dumps(parts, sort_keys=True).encode()).hexdigest(), parts


def record_path(preset: str, program: str) -> Path:
    return STORE / preset / f"{program}.json"


def load(path: Path) -> dict:
    with contextlib.suppress(OSError, ValueError):
        r = json.loads(path.read_text())
        if isinstance(r, dict) and isinstance(r.get("passed"), dict):
            return r
    return {"passed": {}}


def store(path: Path, rec: dict) -> None:
    tmp = path.with_name(f"{path.name}.{os.getpid()}.tmp")
    tmp.write_text(json.dumps(rec) + "\n")
    os.replace(tmp, path)


@contextlib.contextmanager
def alone(path: Path):
    """Two jobs of the machine's slots change a record one after the other."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path.with_suffix(".lock"), "w") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        yield


def fresh(passed: dict, now: float) -> dict:
    return {k: v for k, v in passed.items() if 0 <= now - float(v["at"]) < KEEP_DAYS * 86400}


class Unchanged:
    """One ctest run's question: `left_out` is what it need not run, `lines` what it says of that."""

    def __init__(self, tests: list[dict], build: Path, preset: str, env=os.environ, now=time.time):
        self.build, self.preset, self.env, self.now = build, preset, env, now
        self.left_out: dict[str, dict] = {}
        self.lines: list[str] = []
        self.keys: dict[str, tuple[str, str, dict]] = {}  # test -> (program, digest, parts); none where one can't be told
        self.tests = [t for t in tests if t.get("command") and Path(t["command"][0]).name in programs()] if kept_here(env) else []
        if not self.tests:
            return
        try:
            self.keys = self.read()
        except Exception as e:  # noqa: BLE001  the rule errs toward running, whatever is wrong
            self.lines.append(f"runs {len(self.tests)} tests whatever passed here before: {e or type(e).__name__}")
            return
        if env.get("PALLADION_ALL_TESTS"):
            self.lines.append(f"runs {len(self.tests)} tests whatever passed here before: the run was asked for every test")
            return
        why: dict[str, list[str]] = {}
        for t, (program, key, parts) in self.keys.items():
            rec = load(record_path(preset, program))
            if was := fresh(rec["passed"], now()).get(key):
                self.left_out[t] = {"test": t, "program": program, "passed_at": was["commit"], "run": was["run"],
                                    "when": time.strftime("%Y-%m-%d %H:%MZ", time.gmtime(was["at"])),
                                    "files": sum("/" in p for p in parts)}
            else:
                why.setdefault(self.changed(rec.get("last"), parts), []).append(t)
        if self.left_out:
            one = next(iter(self.left_out.values()))
            where = sorted({f"{x['passed_at'][:12]} ({x['when']})" for x in self.left_out.values()})
            self.lines.append(f"leaves out {len(self.left_out)} tests of {', '.join(sorted({x['program'] for x in self.left_out.values()}))}: "
                              f"they passed on this machine at {', '.join(where)}, and nothing they read has changed since "
                              f"({one['files']} files, the commands that make them, the compiler, the system)")
        for reason, ts in why.items():
            self.lines.append(f"runs {len(ts)} tests that it may leave out when nothing they read has changed: {reason}")

    def read(self) -> dict[str, tuple[str, str, dict]]:
        self.built = ninja(self.build, *sorted({str(Path(t["command"][0]).resolve().relative_to(self.build.resolve())) for t in self.tests}))
        r = Reader(self.build, self.preset, self.env)
        return {t["name"]: (Path(t["command"][0]).name, *r.test(t)) for t in self.tests}

    @staticmethod
    def changed(last: dict | None, parts: dict[str, str]) -> str:
        if not last:
            return "no pass of theirs is recorded on this machine"
        names = sorted(k for k in {*last, *parts} if last.get(k) != parts.get(k))
        if names in ([], ["its test"]):
            return "they have not passed here as they are, or too long ago"
        names = [x for x in names if x != "its test"]
        return f"{', '.join(names[:4])}{f' and {len(names) - 4} more' if len(names) > 4 else ''} changed since they last passed here"

    def forget(self) -> None:
        """Before ctest starts: no record of what it is about to run stands, until it passes again. Of a test whose
        reading could not be told that is every record it has."""
        for program in {Path(t["command"][0]).name for t in self.tests}:
            runs = {t["name"] for t in self.tests if Path(t["command"][0]).name == program and t["name"] not in self.left_out}
            keys = {self.keys[t][1] for t in runs if t in self.keys}
            path = record_path(self.preset, program)
            with alone(path):
                rec = load(path)
                keep = {k: v for k, v in rec["passed"].items() if k not in keys and (self.keys or v["test"] not in runs)}
                if keep != rec["passed"]:
                    store(path, {**rec, "passed": keep})

    def passed(self, names: set[str]) -> None:
        """Record the tests of `names` (those ctest ran and passed), if what they read is still what it was."""
        mine = {t: k for t, k in self.keys.items() if t in names}
        if not mine or {t: k[1] for t, k in self.read().items() if t in mine} != {t: k[1] for t, k in mine.items()} \
                or "no work to do" not in self.built:  # it built them again: another program passed than this one
            return
        now, by_program = self.now(), {}
        for t, (program, key, parts) in mine.items():
            by_program.setdefault(program, []).append((key, parts, t))
        for program, found in by_program.items():
            path = record_path(self.preset, program)
            with alone(path):
                keep = fresh(load(path)["passed"], now)
                for key, _, t in found:
                    keep[key] = {"test": t, "at": now, "commit": commit(), "run": self.env.get("PALLADION_GATE_RUN_ID", "")}
                tests = len({v["test"] for v in keep.values()})
                newest = sorted(keep.items(), key=lambda kv: -kv[1]["at"])[:KEEP_READINGS * max(1, tests)]
                store(path, {"passed": dict(newest), "last": found[0][1]})


def commit() -> str:
    """The commit of this checkout's files: a synced checkout records it, a git one is asked."""
    with contextlib.suppress(OSError):
        return (ROOT / ".pld-sync-commit").read_text().strip() or "a worktree with changes"
    r = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else "an unnamed commit"
