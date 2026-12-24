"""How many of our scenes the frame loop draws: every C11 shot and every supported example, whole, at one shutter step
unless told otherwise, each frame beside today's renderer. A scene the loop refuses, or draws otherwise than today's
renderer, is named with the reason. Needs a GPU, and times nothing. See README.md."""
import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

import rate
import video

ROOT = rate.ROOT
# Two renderers round differently, and hair-thin edges fall on either side of a sample. This much is that; more is a
# picture that differs: the share of a scene's pixels whose largest channel difference is 17 of 255 or more.
VISIBLE, ALLOWED = "pixels_by_17_or_more", 1e-5


def catalog():
    """Scene name: how its package is built. A C11 shot has its native variant where there is one."""
    sys.path.insert(0, str(ROOT / "perf/c11"))
    import suite
    native = {name: variant for variant, name in suite.NATIVE_CUTS.items()}
    scenes = {name: ("shot", native.get(name, name)) for name in suite.SHOTS}
    for line in (ROOT / "examples/SUPPORTED").read_text().splitlines():
        if words := shlex.split(line.split("#", 1)[0]):
            scenes.setdefault(words[0], ("example", words[0]))
    return scenes


def build(name, how, out):
    kind, source = how
    if kind == "shot":
        return video.build_packages([source], out)[source]["path"]
    root = out / name
    env = dict(os.environ, PALLADION_RUNTIME_DIR=str(out / "rt"), PALLADION_CACHE_DIR=str(out / "cache"))
    (out / "rt").mkdir(mode=0o700, exist_ok=True)
    run = subprocess.run([sys.executable, ROOT / "examples" / source / "scene.py", "--build", "--no-cache", "--out", root],
                         cwd=ROOT, env=env, capture_output=True, text=True, timeout=600)
    # The daemon this build started, in a runtime directory of its own.
    subprocess.run([video.BUILD / "bin/palladion", "daemon", "stop", "--wait", "30"], cwd=ROOT, env=env, capture_output=True, timeout=60)
    if run.returncode:
        raise ValueError(f"build exit {run.returncode}: {(run.stderr or run.stdout)[-300:]}")
    package = out / f"{name}.pldn"
    shutil.copyfile(root / "scene.pldn", package)
    return package


def frames_of(package):
    out = subprocess.check_output([video.BUILD / "cpp/ir/pld-ir", "keys", package, "--steps", "1"])
    return len(out.splitlines())


def verdict(row):
    """'' where the loop's picture is today's."""
    off = row["difference"]
    share = off[VISIBLE] / (off["compared"] * row["width"] * row["height"])
    return "" if share <= ALLOWED else f"differs: {share:.2e} of the pixels by 17 or more, worst in frame {off['worst_frame']}"


def draw(name, package, count, width, height, steps, overlay, out):
    """Both renderers side by side, joined by a pipe."""
    ends = os.pipe()
    env = rate.environment(True, out)
    log = {which: out / f"{name}-{steps}-{which}.log" for which in ("today", "loop")}
    result = {which: out / f"{name}-{steps}-{which}.json" for which in log}
    commands = {
        "today": [video.BUILD / "bin/pld-source-legacy", package, result["today"], "0", str(count), str(width), str(height),
                  str(steps), "verify", "draw", f"write:{ends[1]}"],
        "loop": [video.BUILD / "bin/pld-source-2d", package, result["loop"], str(count), str(width), str(height), "verify",
                 "hardware", "4", "8", str(rate.QUEUE_MS), "1", overlay, "frames", f"compare:{ends[0]}"]}
    env["PLD_SHUTTER_STEPS"] = str(steps)
    running = {}
    for which, end in (("today", ends[1]), ("loop", ends[0])):
        with log[which].open("w") as to:
            running[which] = subprocess.Popen(commands[which], env=env, stdout=to, stderr=subprocess.STDOUT, pass_fds=(end,))
    for end in ends:
        os.close(end)
    try:
        code = running["loop"].wait(timeout=3600)
        if code:
            running["today"].kill()  # nobody reads its frames any more
            return None, "refused: " + (log["loop"].read_text().strip().splitlines() or [f"exit {code}"])[-1]
        if running["today"].wait(timeout=600):
            return None, "today's renderer: " + log["today"].read_text().strip()[-300:]
    finally:
        for process in running.values():
            process.kill()
            process.wait()
    row = json.loads(result["loop"].read_text())
    return row, verdict(row)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="fresh directory")
    parser.add_argument("--scenes", nargs="+", help="only these")
    parser.add_argument("--size", default="640x360")
    parser.add_argument("--steps", type=int, nargs="+", default=[1])
    parser.add_argument("--frames", type=int, help="only the first frames of each")
    parser.add_argument("--overlay", default="tier0", help="the loop's 2D function: today's, or coverage2d")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True)
    width, height = map(int, args.size.split("x"))
    scenes = catalog()
    if args.scenes:
        scenes = {name: scenes[name] for name in args.scenes}
    report, packages = {}, {}
    for name, how in scenes.items():
        try:
            packages[name] = build(name, how, out)
        except (ValueError, subprocess.SubprocessError) as error:
            report[name] = {"built": str(error)}
            print(f"{name}: not built: {error}", flush=True)
    for name, package in packages.items():
        count = min(frames_of(package), args.frames or 1 << 30)
        report[name] = {"frames": count, "steps": {}}
        for steps in args.steps:
            row, why = draw(name, package, count, width, height, steps, args.overlay, out)
            off = (row or {}).get("difference")
            report[name]["steps"][steps] = dict(drawn=not why, why=why, difference=off)
            print(f"{name}, {count} frames, {steps} step{'s' * (steps > 1)}: {why or 'drawn'}; {json.dumps(off)}", flush=True)
        (out / "draws.json").write_text(json.dumps(report, indent=2) + "\n")
    for steps in args.steps:
        drawn = [name for name in packages if report[name]["steps"][steps]["drawn"]]
        print(f"{steps} step{'s' * (steps > 1)}: the loop draws {len(drawn)} of {len(packages)} scenes built, "
              f"{len(scenes) - len(packages)} not built", flush=True)


if __name__ == "__main__":
    main()
