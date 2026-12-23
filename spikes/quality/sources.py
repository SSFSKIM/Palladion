"""Two seconds of each shot as the frame loop's own surfaces, before any loss: the video coded without loss by the trial
build (PLD_LOSSLESS), in 8 and in 10 bits, cut to the 120 frames with the most change. NVENC only.
python3 spikes/quality/sources.py OUT [--size WxH] [SHOT ...]"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build/release/bin"
UNSEEN = "accumulation fourier vector_spaces orbits kirchhoff forces rotation saddle hub_gear reading_room container_port cats".split()
LIBRARY = "four_shapes gears physics illustration".split()
FRAMES = 120


def tool(name):
    install = os.getenv("PALLADION_INSTALL")
    return str(Path(install) / "bin" / name) if install else name


def run(*command, **keywords):
    done = subprocess.run([str(c) for c in command], capture_output=True, **keywords)
    if done.returncode:
        raise RuntimeError(done.stderr.decode(errors="replace")[-600:])
    return done.stdout


def hashes(video):
    out = run(tool("ffmpeg"), "-v", "error", "-i", video, "-map", "0:v:0", "-fps_mode", "passthrough", "-f", "framemd5", "-").decode()
    return [line.split(",")[-1].strip() for line in out.splitlines() if not line.startswith("#")]


def package(name, at, env):
    if name in UNSEEN:
        run(sys.executable, ROOT / "perf/c11/unseen/1" / name / "scene.py", "--build", "--out", at / "out", env=env, cwd=ROOT)
        return next(p for p in (at / "out/scene.film.json", at / "out/scene.pldn") if p.exists())
    sys.path[:0] = [str(ROOT / "python"), str(ROOT / "cpp/render/source/tests"), str(ROOT / "perf/c11")]
    import video
    return video.build_packages([name], at)[name]["path"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", type=Path)
    ap.add_argument("shots", nargs="*", default=LIBRARY + UNSEEN)
    ap.add_argument("--size", default="1920x1080")
    a = ap.parse_args()
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    runtime = tempfile.mkdtemp(prefix="pld-q-", dir="/tmp")
    env = {**os.environ, "PALLADION_RUNTIME_DIR": runtime, "PALLADION_CACHE_DIR": runtime + "/cache", "PALLADION_FRAME_PATH": "loop",
           "PALLADION_DAEMON": str(BIN / "palladiond"), "PLD_LOSSLESS": "1",
           "PYTHONPATH": str(ROOT / "python")}
    try:
        for name in a.shots:
            if (out / f"{name}.json").exists():
                continue
            at = Path(tempfile.mkdtemp(prefix=f"{name}-", dir=out))
            try:
                made, first, fps = package(name, at, env), None, None
                for bits in (10, 8):
                    whole = at / f"{bits}.mp4"
                    said = json.loads(run(BIN / "palladion", "master", made, "--preset", "master-1080p", "--size", a.size, "--no-cache", "--json", "--bits", bits,
                                          "--out", whole, env=env))["encode"]
                    if said["renderer"] != "loop" or said["bits"] != bits:
                        raise RuntimeError(f"not the frame loop's {bits} bits: {said}")
                    seen = hashes(whole)
                    if first is None:
                        fresh = [i == 0 or h != seen[i - 1] for i, h in enumerate(seen)]
                        starts = range(0, max(1, len(seen) - FRAMES + 1), 30)
                        first = max(starts, key=lambda s: (sum(fresh[s:s + FRAMES]), -abs(s + FRAMES / 2 - len(seen) / 2)))
                        rate = run(tool("ffprobe"), "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=r_frame_rate",
                                   "-of", "csv=p=0", whole).decode().strip().strip(",")
                        fps = int(rate.split("/")[0]) // int(rate.split("/")[1])
                    run(tool("ffmpeg"), "-v", "error", "-y", "-i", whole, "-map", "0:v:0", "-vf",
                        f"select=between(n\\,{first}\\,{first + FRAMES - 1})", "-fps_mode", "passthrough", "-c:v", "ffv1", "-level", "3",
                        "-slices", "16", out / f"{name}.{bits}.mkv")
                cut = hashes(out / f"{name}.10.mkv")
                (out / f"{name}.json").write_text(json.dumps(dict(name=name, size=a.size, fps=fps, first=first, frames=len(seen), cut=len(cut),
                                                                  changed=sum(i == 0 or h != cut[i - 1] for i, h in enumerate(cut)))))
                print((out / f"{name}.json").read_text(), flush=True)
            except Exception as e:  # noqa: BLE001 - the other shots go on
                print(name, "FAILED", e, flush=True)
            finally:
                shutil.rmtree(at, ignore_errors=True)
    finally:
        subprocess.run([BIN / "palladion", "daemon", "stop"], env=env, capture_output=True)
        shutil.rmtree(runtime, ignore_errors=True)


if __name__ == "__main__":
    main()
