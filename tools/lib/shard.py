"""A shard of a test suite: the slice one runner of a sharded hosted lane runs (ci/hosts.toml
`ci_lanes`), and the manifest that lets the check `premerge (linux)` prove the slices together
ran the whole suite.

  tools/lib/py tools/lib/shard.py ctest <ctest arguments>

runs `ctest <ctest arguments>`, limited to this shard's tests when the gate runs the node as a
shard ($PALLADION_GATE_SHARD of $PALLADION_GATE_SHARDS, which `tools/gate run --lane L --shard K/N`
sets for the lane's own nodes). Outside a shard it is plain ctest. In a shard it lists the tests
those arguments select (`-N --show-only=json-v1`), takes its slice, and runs them through
`--tests-from-file`, so every filter of the arguments (the preset's, -LE) still applies.

pytest takes its slice from the root conftest.py (`--shard K/N`), through this module.

A slice is a pure function of the whole list, K and N: every test lands in exactly one of the N
slices. ctest's slices balance the weights in ci/shards.toml (a test's seconds on the hosted
runner; one not listed weighs `default`), so a stale weight costs balance, never coverage.
pytest's, over thousands of tests, go by a hash of each test's id.

A ctest slice also seeds ctest's cost data (`Testing/Temporary/CTestCostData.txt` in the test
preset's build directory) from the same weights, so the slice starts its heaviest tests first: on a
fresh runner ctest has no cost data and starts tests by number, and a heavy test numbered late
started hundreds of seconds after its slice did. ctest takes a test's cost from that file only when
it runs tests in parallel and the test has no COST property (cmCTestMultiProcessHandler::ReadCostData,
CMake 4.5.1), so a test that sets COST sets it from these weights too (the loop model's shards do).

Each shard writes `shard-<suite id>.json` into $PALLADION_ARTIFACTS: the suite, K, N, the count
and digest of the whole list, and its own slice. `tools/gate ci-verify` reads every shard's and
fails unless the slices are disjoint and together are the whole list. A landing's gate run halves a
GPU job over two cards the same way, and holds its halves to the same (gate.py take_shares).

  tools/lib/py tools/lib/shard.py ctest --log <file> <ctest arguments>

writes ctest's output to that file and prints only the tests that did not pass, as each ends: for a
job that runs ctest beside something else.

Where the gate runs the whole suite on one of its own machines, the tests of the programs
ci/unchanged.toml names are left out when nothing they read has changed since they passed there
(tools/lib/unchanged.py). Before either, a run leaves out the tests that go with an area of ci/areas.toml in which its
change touches nothing (tools/lib/areas.py). What was left out is said first, and stands in $PALLADION_ARTIFACTS/left-out.json.
"""

from __future__ import annotations

import contextlib
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import tomllib
import zlib
from pathlib import Path
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[2]
WEIGHTS = ROOT / "ci/shards.toml"
MAX_SHARDS = 32


class ShardError(SystemExit):
    def __init__(self, msg: str):
        super().__init__(f"shard: {msg}")


def parse(spec: str) -> tuple[int, int]:
    """`K/N` -> (K, N), 1 <= K <= N <= MAX_SHARDS."""
    try:
        k, n = (int(x) for x in spec.split("/"))
    except ValueError:
        raise ShardError(f"a shard is K/N (say 2/3), not {spec!r}") from None
    if not 1 <= k <= n <= MAX_SHARDS:
        raise ShardError(f"a shard K/N has 1 <= K <= N <= {MAX_SHARDS}, not {spec!r}")
    return k, n


def from_env(env=os.environ) -> tuple[int, int] | None:
    """The shard the gate runs this node as, or None for the whole suite."""
    k, n = env.get("PALLADION_GATE_SHARD"), env.get("PALLADION_GATE_SHARDS")
    if not k and not n:
        return None
    shard = parse(f"{k}/{n}")
    return None if shard[1] == 1 else shard


def digest(names) -> str:
    """The digest of a list of test names as a set (order and repeats aside)."""
    return hashlib.sha256("".join(f"{x}\n" for x in sorted(set(names))).encode()).hexdigest()


def by_hash(names: list[str], k: int, n: int) -> list[str]:
    """The K-th of N slices, by a hash of each name: for suites of many short tests."""
    return sorted(x for x in set(names) if zlib.crc32(x.encode()) % n == k - 1)


def by_weight(names: list[str], weights: dict[str, float], default: float, k: int, n: int) -> list[str]:
    """The K-th of N slices, balanced by weight: the heaviest test goes first, each to the slice
    with the least weight so far (the lowest-numbered on a tie)."""
    load = [0.0] * n
    slices: list[list[str]] = [[] for _ in range(n)]
    for x in sorted(set(names), key=lambda x: (-float(weights.get(x, default)), x)):
        i = min(range(n), key=lambda j: (load[j], j))
        load[i] += float(weights.get(x, default))
        slices[i].append(x)
    return sorted(slices[k - 1])


def suite_id(suite: str) -> str:
    return hashlib.sha256(suite.encode()).hexdigest()[:12]


def manifest(suite: str, k: int, n: int, names, mine) -> dict:
    return {"suite": suite, "shard": k, "shards": n, "count": len(set(names)), "digest": digest(names),
            "mine": sorted(set(mine))}


def write_manifest(out: Path | None, m: dict) -> None:
    if out is None:
        return
    out.mkdir(parents=True, exist_ok=True)
    p = out / f"shard-{suite_id(m['suite'])}.json"
    tmp = p.with_suffix(".tmp")
    tmp.write_text(json.dumps(m, indent=1) + "\n")
    os.replace(tmp, p)


def check(shards: int, found: dict[int, list[dict]]) -> list[str]:
    """Problems with one sharded node's manifests: `found` maps each shard K (1..shards) to the
    manifests it wrote. Every shard names the same suites; for each suite, each shard's view of
    the whole list agrees, and the slices are disjoint and together the whole list."""
    problems: list[str] = []
    missing = [k for k in range(1, shards + 1) if not found.get(k)]
    if missing:
        return [f"shard{'s' if len(missing) > 1 else ''} {', '.join(map(str, missing))} of {shards} wrote no "
                "manifest of what it ran (a sharded job runs its suites through tools/lib/shard.py or pytest "
                "--shard)"]
    suites = {k: {m["suite"]: m for m in ms} for k, ms in found.items()}
    names = set().union(*(set(s) for s in suites.values()))
    for suite in sorted(names):
        absent = [k for k in range(1, shards + 1) if suite not in suites[k]]
        if absent:
            problems.append(f"{suite}: shard{'s' if len(absent) > 1 else ''} {', '.join(map(str, absent))} "
                            f"of {shards} did not run it")
            continue
        ms = [suites[k][suite] for k in range(1, shards + 1)]
        if any((m["shard"], m["shards"]) != (k, shards) for k, m in enumerate(ms, 1)):
            problems.append(f"{suite}: a manifest names another shard than the one that wrote it")
            continue
        if len({(m["count"], m["digest"]) for m in ms}) != 1:
            problems.append(f"{suite}: the shards saw different lists of tests "
                            f"({', '.join(str(m['count']) for m in ms)} tests)")
            continue
        seen: dict[str, int] = {}
        twice = []
        for k, m in enumerate(ms, 1):
            for x in m["mine"]:
                if x in seen:
                    twice.append(f"{x} (shards {seen[x]} and {k})")
                seen.setdefault(x, k)
        if twice:
            problems.append(f"{suite}: run by two shards: {', '.join(twice[:5])}")
        if len(seen) != ms[0]["count"] or digest(seen) != ms[0]["digest"]:
            problems.append(f"{suite}: the shards ran {len(seen)} distinct tests, and the suite has "
                            f"{ms[0]['count']}")
    return problems


def ctest_weights(preset: str | None) -> tuple[dict[str, float], float]:
    if not WEIGHTS.is_file():
        return {}, 1.0
    table = tomllib.loads(WEIGHTS.read_text())
    return dict(table.get("ctest", {}).get(preset or "", {})), float(table.get("default", 1.0))


def build_dir(preset: str | None) -> Path | None:
    """The build directory of a test preset's configure preset in CMakePresets.json (following
    `inherits` to the `binaryDir` that names it), or None when the presets do not say."""
    if not preset:
        return None
    try:
        presets = json.loads((ROOT / "CMakePresets.json").read_text())
    except (OSError, ValueError):
        return None
    tests = {p["name"]: p for p in presets.get("testPresets", [])}
    configs = {p["name"]: p for p in presets.get("configurePresets", [])}
    config = tests.get(preset, {}).get("configurePreset")
    name, seen = config, set()
    while name in configs and name not in seen:
        seen.add(name)
        if "binaryDir" in configs[name]:
            return Path(configs[name]["binaryDir"].replace("${sourceDir}", str(ROOT))
                        .replace("${presetName}", config))
        inherits = configs[name].get("inherits")
        name = inherits[0] if isinstance(inherits, list) and inherits else inherits
    return None


def seed_costs(path: Path, mine: list[str], weights: dict[str, float], default: float) -> None:
    """Writes ctest's cost data at `path` so the tests `mine` start heaviest first, each costing its
    weight. The file is `<name> <previous runs> <cost>` lines, `---`, then the tests that failed last
    (which ctest starts first). A file already there is merged, not overwritten: its line for a test
    this slice does not run is kept as it was, and so is its list of failed tests."""
    ours, kept, failed = set(mine), [], []
    if path.is_file():
        lines = path.read_text().splitlines()
        cut = lines.index("---") if "---" in lines else len(lines)
        kept = [x for x in lines[:cut] if len(x.rsplit(" ", 2)) == 3 and x.rsplit(" ", 2)[0] not in ours]
        failed = [x for x in lines[cut + 1:] if x]
    out = kept + [f"{x} 0 {float(weights.get(x, default)):g}" for x in sorted(ours)] + ["---"] + failed
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_text("\n".join(out) + "\n")
    os.replace(tmp, path)


def preset_of(args: list[str]) -> str | None:
    for i, x in enumerate(args):
        if x == "--preset" and i + 1 < len(args):
            return args[i + 1]
        if x.startswith("--preset="):
            return x.split("=", 1)[1]
    return None


def tests_of(args: list[str]) -> list[dict]:
    r = subprocess.run(["ctest", *args, "-N", "--show-only=json-v1"], capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stdout + r.stderr)
        raise ShardError(f"ctest could not list the tests of `ctest {' '.join(args)}` (exit {r.returncode})")
    return json.loads(r.stdout).get("tests", [])


def names_file(names: list[str], stem: str) -> str:
    fd, path = tempfile.mkstemp(prefix=f"{stem}-", suffix=".tests")
    with os.fdopen(fd, "w") as f:
        f.write("".join(f"{x}\n" for x in names))
    return path


def run_ctest(args: list[str], log: Path | None) -> int:
    if log is None:
        return subprocess.run(["ctest", *args]).returncode
    p = subprocess.Popen(["ctest", *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    with open(log, "ab") as f:
        for line in p.stdout:
            f.write(line)
            f.flush()
            if b"***" in line:  # on a line of its own, whatever the job's other suite has written of one
                sys.stdout.buffer.write(b"\n" + line)
                sys.stdout.flush()
    return p.wait()


def ran_and_passed(junit: Path) -> set[str]:
    return {c.get("name") for c in ElementTree.parse(junit).getroot().iter("testcase")
            if c.get("status") == "run" and c.find("failure") is None}


def say(line: str, log: Path | None) -> None:
    print(f"{chr(10) if log else ''}=== notice: {os.environ.get('PALLADION_GATE_JOB', 'ctest')} {line}", flush=True)


def record(left: list[dict]) -> None:
    if left and os.environ.get("PALLADION_ARTIFACTS"):
        out = Path(os.environ["PALLADION_ARTIFACTS"]) / "left-out.json"
        were = json.loads(out.read_text()) if out.is_file() else []
        out.write_text(json.dumps(were + left, indent=1) + "\n")


def by_area(args: list[str], log: Path | None) -> tuple[list[dict], bool]:
    """(the tests of `args` that this run's change leaves to run, whether that is fewer than all)."""
    import areas  # here, as `unchanged` below: the root conftest.py loads this module alone, by path

    tests = tests_of(args)
    out = areas.left_out(tests, preset_of(args))
    for why in sorted(set(out.values())):
        n = sum(x == why for x in out.values())
        say(f"leaves out {n} test{'s' if n > 1 else ''}: {why}", log)
    record([{"test": t, "why": why} for t, why in out.items()])
    return [t for t in tests if t["name"] not in out], bool(out)


def whole_suite(args: list[str], log: Path | None) -> int:
    """The suite on one machine: all of it, but for what `areas` and `unchanged` leave out here."""
    import unchanged

    tests, fewer = by_area(args, log)
    build = build_dir(preset_of(args))
    if not fewer and (not unchanged.kept_here() or build is None or not unchanged.programs()):
        if log is None:
            os.execvp("ctest", ["ctest", *args])
        return run_ctest(args, log)
    un = unchanged.Unchanged(tests if build else [], build, preset_of(args))
    for x in un.lines:
        say(x, log)
    record(list(un.left_out.values()))
    mine = [t["name"] for t in tests if t["name"] not in un.left_out]
    if (tests or fewer) and not mine:
        return 0
    with tempfile.TemporaryDirectory(prefix="ctest-") as tmp:
        junit = Path(tmp) / "ran.xml"
        only = ["--tests-from-file", names_file(mine, f"{tmp}/run")] if un.left_out or fewer else []
        un.forget()
        rc = run_ctest([*args, *only, "--output-junit", str(junit)], log)
        with contextlib.suppress(Exception):  # a record not made costs a later run its time, and nothing else
            un.passed(ran_and_passed(junit))
    return rc


def cmd_ctest(args: list[str]) -> int:
    log = None
    if args[:1] == ["--log"]:
        log, args = Path(args[1]), args[2:]
        log.write_text("")
    shard = from_env()
    if shard is None:
        return whole_suite(args, log)
    k, n = shard
    names = [t["name"] for t in by_area(args, log)[0]]
    weights, default = ctest_weights(preset_of(args))
    mine = by_weight(names, weights, default, k, n)
    suite = "ctest " + " ".join(args)
    art = Path(os.environ["PALLADION_ARTIFACTS"]) if os.environ.get("PALLADION_ARTIFACTS") else None
    write_manifest(art, manifest(suite, k, n, names, mine))
    if (b := build_dir(preset_of(args))) is not None:
        seed_costs(b / "Testing/Temporary/CTestCostData.txt", mine, weights, default)
    path = names_file(mine, f"shard-{suite_id(suite)}")
    load = sum(float(weights.get(x, default)) for x in mine)
    print(f"shard {k}/{n}: {len(mine)} of {len(names)} tests ({load:.0f} of "
          f"{sum(float(weights.get(x, default)) for x in names):.0f} s by ci/shards.toml): {' '.join(mine)}",
          flush=True)
    if log is not None:
        return run_ctest([*args, "--tests-from-file", path], log)
    os.execvp("ctest", ["ctest", *args, "--tests-from-file", path])


def main(argv: list[str]) -> int:
    if len(argv) < 2 or argv[1] != "ctest":
        print(__doc__, file=sys.stderr)
        return 2
    return cmd_ctest(argv[2:])


if __name__ == "__main__":
    sys.exit(main(sys.argv))
