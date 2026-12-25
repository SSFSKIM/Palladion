"""What each finished 1080p video waits for: NVENC, the GPU's drawing or the processors.

  python3 spikes/engines/limits.py PACKAGES BINARIES [SHOT ...]     PACKAGES: a folder that shots.py filled; BINARIES: one with palladiond and palladion

Makes each video again and again for six seconds or more by a daemon that has made it once, on a machine that does nothing else, and says how busy
each part was meanwhile, in percent: both engines of NVENC, the GPU's drawing, the busiest thread of the daemon; and how many processors it kept."""
import json, os, shutil, statistics, subprocess, sys, tempfile, threading, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHOTS = "accumulation fourier vector_spaces ivt orbits kirchhoff forces rotation saddle hub_gear container_port reading_room cats".split()
SIZE = ["--size", os.environ["SIZE"]] if "SIZE" in os.environ else []
TICK = os.sysconf("SC_CLK_TCK")


def daemon(runtime):
    """The palladiond of this folder."""
    for p in Path("/proc").iterdir():
        try:
            if p.name.isdigit() and (p / "comm").read_text().startswith("palladiond") and f"PALLADION_RUNTIME_DIR={runtime}".encode() in (p / "environ").read_bytes():
                return p
        except OSError:
            pass
    sys.exit("no daemon")


def threads(p):
    """Each thread's name and its seconds on a processor."""
    out = {}
    for t in (p / "task").iterdir():
        try:
            name, rest = (t / "stat").read_text().split("(", 1)[1].rsplit(")", 1)
        except OSError:
            continue
        f = rest.split()
        out[t.name] = (name, (int(f[11]) + int(f[12])) / TICK)
    return out


def main(packages, binaries, shots):
    runtime = Path(tempfile.mkdtemp(prefix="pld-lim-", dir=packages))
    env = {**os.environ, "PALLADION_RUNTIME_DIR": str(runtime), "PALLADION_CACHE_DIR": str(runtime / "cache"), "PALLADION_DAEMON": str(binaries / "palladiond")}
    samples = []
    smi = subprocess.Popen(["nvidia-smi", "--query-gpu=utilization.gpu,utilization.encoder,clocks.sm,power.draw", "--format=csv,noheader,nounits", "-lms", "100"],
                           stdout=subprocess.PIPE, text=True)

    def read():
        for line in smi.stdout:
            samples.append((time.monotonic(), *(float(x) for x in line.split(","))))
    threading.Thread(target=read, daemon=True).start()

    def make(name):
        p = subprocess.run([binaries / "palladion", "master", packages / f"{name}.pldn", "--preset", "master-1080p", *SIZE, "--no-cache", "--out", runtime / "v.mp4", "--json"],
                           env=env, capture_output=True, text=True)
        if p.returncode:
            raise RuntimeError(p.stderr[-600:])
        return json.loads(p.stdout)["encode"]

    print("shot frames seconds plan | encoder drawing | busiest thread, processors | clock, watts", flush=True)
    rows = []
    try:
        for name in shots:
            try:
                make(name)
                p, jobs = daemon(runtime), []
                before, t0 = threads(p), time.monotonic()
                while not jobs or time.monotonic() - t0 < 6:
                    jobs.append(make(name))
                t1, after = time.monotonic(), threads(p)
            except RuntimeError as e:
                print(name, "FAILED", e, flush=True)
                continue
            # A reading looks back over up to a second.
            seen = [s[1:] for s in samples if t0 + min(1, (t1 - t0) / 4) <= s[0] <= t1]
            gpu, enc, clock, watts = (statistics.fmean(s[i] for s in seen) for i in range(4))
            spent = sorted(((s - before.get(k, ("", 0))[1], n) for k, (n, s) in after.items()), reverse=True)
            row = dict(name=name, frames=jobs[0]["frames"], seconds=statistics.median(j["job_seconds"] for j in jobs), plan=statistics.median(j["plan_seconds"] for j in jobs),
                       encoder=enc, drawing=gpu, clock=clock, watts=watts, processors=sum(s for s, _ in spent) / (t1 - t0), threads=[(n, round(s / (t1 - t0), 3)) for s, n in spent[:6]])
            rows.append(row)
            print(f"{name} {row['frames']} {row['seconds']:.2f} {row['plan']:.2f} | {enc:.0f} {gpu:.0f} | {100 * row['threads'][0][1]:.0f} {row['threads'][0][0]}, "
                  f"{row['processors']:.1f} | {clock:.0f} {watts:.0f}", flush=True)
    finally:
        smi.terminate()
        subprocess.run([binaries / "palladion", "daemon", "stop"], env=env, capture_output=True)
        shutil.rmtree(runtime, ignore_errors=True)
    (packages / "limits.json").write_text(json.dumps(rows))


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), sys.argv[3:] or SHOTS)
