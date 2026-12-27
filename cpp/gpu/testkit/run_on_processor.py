#!/usr/bin/env python3
"""Every GPU test of a build on Mesa's processor driver, each test case a process of its own.

A machine without a card so finds what a kernel does wrong: a read by a bad address, which a card answers with a hang or
with whatever lies there, ends the process here. Slots share memory by their lives, as frames' do. From a checkout's root:

    tools/env python3 cpp/gpu/testkit/run_on_processor.py [-R SUITES] [-T CASES] [--each SECONDS] [--guard | --fill [PATTERN]] [--out DIR]

-R picks suites by a regular expression over ctest's names, -T cases by one over theirs. A line for each case that
failed, died or took too long, one for each suite, and the exit code says whether all is well; a case that took too long
isn't well, and says so. What this driver can't show right is in KNOWN, and is no failure. The validation layer crashes
under --guard where a kernel traces rays: those cases need a card. Under --fill each slot of a frame holds rubbish before its
first declared use and after its last, so what reaches one through an address that its pass doesn't declare finds that.
"""
import argparse
import collections
import concurrent.futures
import glob
import json
import os
import re
import subprocess
import sys
import time

THREADS = 4  # the driver's, for each case

# Cases that fail here and pass on cards, by a regular expression over their names, and why. Dying is never known.
KNOWN = {
    r"ShutterGpu\.(WiresThatCrossThePictureLeaveNoComb|WhatAppearsDoesNotGrowOutOfAPoint|AFenceKeepsItsBars|WhatComesOutFromUnderAThingIsNotThatThing)/Given": "a store of more than the 2 GB that the driver gives as one",
    r"ShutterGpu\.WhatComesOutFromBehindAPaneLeavesItsColour/Given": "a bound that was taken on cards",
    r"ShutterCodesGpu\.AreTheSamplesOfThePassesTheyReplace/": "two kernels round apart by more than one code",
    r"FormulaPlaceGpu\.BothEvaluatorsAnswerWithTheFormulasPlaceAndSlopes": "the driver's own arcsine",
}


def driver_environment(guard: bool, fill: str | None) -> dict[str, str]:
    """What makes the tests open the processor's driver and no other; those that need a card's are counted as skipped."""
    icd = os.environ.get("PALLADION_LAVAPIPE_ICD", "")
    if not os.path.isfile(icd):
        sys.exit("run_on_processor: no processor driver (PALLADION_LAVAPIPE_ICD): run it in tools/env, after tools/bootstrap --require-extra cpu-vulkan")
    deps = os.environ.get("PALLADION_DEPS", os.path.expanduser("~/.local/share/palladion-deps"))
    sdk = sorted(glob.glob(f"{deps}/linux-x86_64/pkgs/vulkan-sdk-*"))
    if not sdk:
        sys.exit(f"run_on_processor: no Vulkan SDK under {deps}")
    out = {
        "LD_LIBRARY_PATH": f"{sdk[-1]}/lib/VulkanLoader/lib:{sdk[-1]}/lib",
        "VK_ADD_LAYER_PATH": f"{sdk[-1]}/share/vulkan/explicit_layer.d",
        "VK_LOADER_LAYERS_DISABLE": "~implicit~",
        "VK_DRIVER_FILES": icd,
        "PALLADION_GPU_EXECUTOR": "lavapipe",
        "PALLADION_GPU_ADAPTER": "llvmpipe",
        "PALLADION_GPU_SHARE_MEMORY": "0" if guard else "1",
        "LP_NUM_THREADS": str(THREADS),
    }
    if guard:
        out["PALLADION_GPU_GUARD"] = "1"
    if fill:
        out["PALLADION_GPU_FILL_LIVES"] = fill
    return out


def suites(build: str, pattern: str) -> list[dict]:
    """The build's tests labelled gpu: name, command, environment and directory."""
    listed = subprocess.run(["ctest", "--test-dir", build, "-L", "gpu", "-R", pattern, "--show-only=json-v1"], capture_output=True, text=True, check=True)
    out = []
    for t in json.loads(listed.stdout)["tests"]:
        if not t.get("command"):
            continue
        said = {p["name"]: p["value"] for p in t.get("properties", [])}
        env = dict(kv.split("=", 1) for kv in said.get("ENVIRONMENT", []))
        out.append({"name": t["name"], "command": t["command"], "env": env, "cwd": said.get("WORKING_DIRECTORY")})
    return out


def cases_of(listing: str) -> list[str]:
    """The cases of `--gtest_list_tests`, those that are switched off left out."""
    out, suite = [], ""
    for line in listing.splitlines():
        name = line.split("#")[0].rstrip()
        if re.fullmatch(r"\S+\.", name):
            suite = name
        elif suite and re.fullmatch(r"  \S+", name) and "DISABLED_" not in suite + name:
            out.append(suite + name.strip())
    return out


def ended(code: int | None, log: str) -> str:
    """What became of a case, from its exit code (None: it was stopped for taking too long) and what it printed."""
    if code is None:
        return "too long"
    if code < 0:
        return "stalled" if "watchdog:" in log else f"died of signal {-code}"
    if code:
        return "failed"
    return "skipped" if re.search(r"^\[  SKIPPED \] 1 test", log, re.M) else "ok"


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("-R", dest="suites", default=".", metavar="SUITES")
    p.add_argument("-T", dest="cases", default=".", metavar="CASES")
    p.add_argument("--each", type=int, default=1200, metavar="SECONDS")
    how = p.add_mutually_exclusive_group()
    how.add_argument("--guard", action="store_true", help="every read and write by address checked by the validation layer")
    how.add_argument("--fill", nargs="?", const="0xDEADBEEF", metavar="PATTERN", help="rubbish in each slot before and after its uses")
    p.add_argument("--build", default="build/release")
    p.add_argument("--out", default="build/on-processor")
    p.add_argument("--jobs", type=int, default=max(1, int(os.environ.get("DEVCLOUD_CORES", os.cpu_count() or 1)) // THREADS))
    asked = p.parse_args()
    driver = driver_environment(asked.guard, asked.fill)
    os.makedirs(asked.out, exist_ok=True)

    def run(suite: dict, case: str | None) -> tuple[str, str | None, str, float]:
        env = {**os.environ, **suite["env"], **driver}
        command = suite["command"] + ([f"--gtest_filter={case}"] if case else [])
        path = os.path.join(asked.out, re.sub(r"[^\w.-]", "_", f"{suite['name']}.{case or 'whole'}") + ".log")
        begun = time.monotonic()
        with open(path, "w") as f:
            try:
                code = subprocess.run(command, env=env, cwd=suite["cwd"], stdout=f, stderr=subprocess.STDOUT, timeout=asked.each).returncode
            except subprocess.TimeoutExpired:
                code = None
        with open(path, errors="replace") as f:
            log = f.read()
        return suite["name"], case, ended(code, log), time.monotonic() - begun

    work = []
    for s in suites(asked.build, asked.suites):
        listed = subprocess.run([*s["command"], "--gtest_list_tests"], env={**os.environ, **s["env"], **driver}, cwd=s["cwd"], capture_output=True, text=True)
        cases = cases_of(listed.stdout) if listed.returncode == 0 else []
        work += [(s, c) for c in cases if re.search(asked.cases, c)] if cases else [(s, None)]
    if not work:
        sys.exit("run_on_processor: no such test")
    print(f"{len(work)} cases, {asked.jobs} at once", flush=True)
    tally: dict[str, collections.Counter] = collections.defaultdict(collections.Counter)
    took: collections.Counter = collections.Counter()
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(asked.jobs) as pool:
        for done in concurrent.futures.as_completed([pool.submit(run, *w) for w in work]):
            name, case, what, seconds = done.result()
            if what == "failed" and any(re.search(k, case or "") for k in KNOWN):
                what = "known to fail"
            tally[name][what] += 1
            took[name] += seconds
            if what not in ("ok", "skipped", "known to fail"):
                bad += 1
                print(f"{what}: {name} {case or ''} after {seconds:.0f} s", flush=True)
    for name in sorted(tally):
        print(f"{name}: " + ", ".join(f"{n} {what}" for what, n in sorted(tally[name].items())) + f"; {took[name]:.0f} s", flush=True)
    print(f"{len(work) - bad} of {len(work)} well; the logs: {asked.out}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
