#!/usr/bin/env python3
"""Runs a matrix of vtceil configurations and appends one JSON line per run to a results file (and to stdout, so a
gate hold's log carries them too).

    matrix.py MATRIX.txt RESULTS.jsonl [--rounds R] [--gap S] [--only REGEX] [--dry-run] [--no-build] [--no-lock]
              [--quality-only OUTROOT]

--quality-only OUTROOT: untimed and unlocked; every configuration (each member of a concurrent row on its own) runs
once with its first loop written to OUTROOT/TAG[.k]/ and joined by concat.sh into OUTROOT/TAG[.k]/joined.mp4|.mov
(--verify --min-psnr 0: also per-frame PSNR against the source in verify-frames.tsv), for VMAF. Timing options
(--duration, --loops, --write, --out) of the row are replaced.

Matrix file, one directive per line (# starts a comment; $NAME, ${NAME} and ~ are expanded from `set` lines and the
environment):
    set NAME=VALUE                  a variable for later lines
    testsrc PATH WxH N              make a synthetic I420 source with ffmpeg's testsrc2 if PATH does not exist (untimed)
    TAG: ARGS                       one vtceil run: `vtceil run ARGS --tag TAG`
    TAG: ARGS ;; ARGS [;; ...]      concurrent vtceil processes, each needs --duration; their timed loops start at one
                                    instant (--start-at), and a summary line adds their fps ("group")
Every row of the matrix runs once per round, rows in file order within a round (rounds interleave, so a drift over
the window spreads over every row instead of biasing the last ones).

Locking: the matrix holds this machine's measurement lock for its whole length; it re-runs itself under
`tools/measure` unless it already runs under it (PALLADION_MEASURE_LOCK_FILE set) or --no-lock is given. tools/measure
calls do not nest, so the rows call vtceil directly. On the mini wrap the whole command in
`tools/gate hold mac --timed --timeout MIN -- '...'`.
"""
import argparse
import json
import os
import re
import shlex
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def expand(text, env):
    text = re.sub(r"\$\{(\w+)\}|\$(\w+)", lambda m: env.get(m.group(1) or m.group(2), m.group(0)), text)
    return " ".join(os.path.expanduser(w) if w.startswith("~") else w for w in text.split(" "))


def parse(path):
    env = dict(os.environ)
    rows, prep = [], []
    for n, raw in enumerate(Path(path).read_text().splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if line.startswith("set "):
            k, _, v = line[4:].partition("=")
            env[k.strip()] = expand(v.strip(), env)
        elif line.startswith("testsrc "):
            prep.append(shlex.split(expand(line[8:], env)))
        else:
            tag, sep, args = line.partition(":")
            if not sep or not re.fullmatch(r"[\w.+-]+", tag.strip()):
                sys.exit(f"{path}:{n}: expected `TAG: ARGS`")
            members = [shlex.split(expand(m.strip(), env)) for m in args.split(";;")]
            if len(members) > 1 and not all("--duration" in m for m in members):
                sys.exit(f"{path}:{n}: concurrent members each need --duration")
            rows.append((tag.strip(), members))
    return rows, prep


def make_testsrc(path, size, frames):
    p = Path(path)
    if p.exists():
        return
    p.parent.mkdir(parents=True, exist_ok=True)
    ff = subprocess.run(["bash", "-c", "command -v ffmpeg || echo /opt/homebrew/bin/ffmpeg"], capture_output=True, text=True).stdout.strip()
    print(f"matrix: making {p} ({size}, {frames} frames)", flush=True)
    subprocess.run([ff, "-v", "error", "-f", "lavfi", "-i", f"testsrc2=size={size}:rate=60", "-frames:v", str(frames),
                    "-pix_fmt", "yuv420p", "-f", "rawvideo", str(p)], check=True)


def emit(results, rec):
    line = json.dumps(rec, sort_keys=True)
    with open(results, "a") as f:
        f.write(line + "\n")
    print(line, flush=True)


def run_row(vtceil, tag, members, results, extra):
    cmds = [[str(vtceil), "run", *args, "--tag", tag] for args in members]
    if len(members) > 1:
        # Every member's warm-up finishes before this instant on any sane configuration; a late one is recorded
        # (start_late_ms) rather than hidden.
        start_at = time.time() + float(extra.get("start_delay", 20))
        cmds = [c + ["--start-at", f"{start_at:.3f}"] for c in cmds]
    procs = [subprocess.Popen(c, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) for c in cmds]
    recs = []
    for k, (c, p) in enumerate(zip(cmds, procs)):
        out, err = p.communicate()
        sys.stderr.write(err)
        rec = None
        for line in reversed(out.strip().splitlines()):
            try:
                rec = json.loads(line)
                break
            except ValueError:
                continue
        if rec is None:
            rec = {"tool": "vtceil", "tag": tag, "error": f"exit {p.returncode}, no JSON",
                   "stderr_tail": err.strip().splitlines()[-5:], "args": [homeless(a) for a in c[1:]]}
        rec["exit"] = p.returncode
        rec["matrix"] = {**extra, "member": k, "members": len(members)}
        recs.append(rec)
        emit(results, rec)
    if len(members) > 1:
        emit(results, {"tool": "matrix", "group": tag, "matrix": extra, "fps_sum": round(sum(r.get("fps", 0) for r in recs), 3),
                       "fps": [r.get("fps") for r in recs], "codecs": [r.get("config", {}).get("codec") for r in recs],
                       "start_late_ms": [r.get("start_late_ms") for r in recs],
                       "ok": all(r.get("ok") for r in recs)})
    return all(r.get("ok") for r in recs)


def homeless(s):
    h = os.path.expanduser("~")
    return s.replace(h, "~")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("matrix")
    ap.add_argument("results")
    ap.add_argument("--rounds", type=int, default=1)
    ap.add_argument("--gap", type=float, default=2.0, help="seconds of idle between rows (default 2)")
    ap.add_argument("--start-delay", type=float, default=20.0, help="seconds from launching concurrent members to their timed start")
    ap.add_argument("--only", help="run only rows whose tag matches this regular expression")
    ap.add_argument("--vtceil", default=str(HERE / "build" / "vtceil"))
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--no-build", action="store_true")
    ap.add_argument("--no-lock", action="store_true")
    ap.add_argument("--quality-only", metavar="OUTROOT")
    a = ap.parse_args()

    rows, prep = parse(a.matrix)
    if a.only:
        rows = [r for r in rows if re.search(a.only, r[0])]
    if a.quality_only:
        a.no_lock, a.gap = True, 0
        drop = {"--duration": 1, "--loops": 1, "--write": 1, "--out": 1, "--no-write": 0, "--keep": 0, "--start-at": 1}
        q = []
        for tag, members in rows:
            for k, m in enumerate(members):
                args, i = [], 0
                while i < len(m):
                    if m[i] in drop:
                        i += 1 + drop[m[i]]
                        continue
                    args.append(m[i])
                    i += 1
                t = tag if len(members) == 1 else f"{tag}.{k}"
                q.append((t, [args + ["--loops", "1", "--out", str(Path(a.quality_only) / t), "--verify", "--min-psnr", "0"]]))
        rows = q
    if a.dry_run:
        for tag, members in rows:
            print(tag + ": " + " ;; ".join(shlex.join([a.vtceil, "run", *m, "--tag", tag]) for m in members))
        return 0
    if not a.no_build and not os.environ.get("PALLADION_MEASURE_LOCK_FILE"):
        subprocess.run([str(HERE / "build.sh")], check=True)
    if not a.no_lock and not os.environ.get("PALLADION_MEASURE_LOCK_FILE"):
        # Re-run under the measurement lock (the build stays outside it).
        os.execv(str(ROOT / "tools" / "measure"), [str(ROOT / "tools" / "measure"), sys.executable, *sys.argv, "--no-build"])
    for p in prep:
        make_testsrc(*p)
    Path(a.results).parent.mkdir(parents=True, exist_ok=True)
    t0 = time.time()
    emit(a.results, {"tool": "matrix", "start_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "matrix": homeless(os.path.abspath(a.matrix)),
                     "rows": len(rows), "rounds": a.rounds, "lock": homeless(os.environ.get("PALLADION_MEASURE_LOCK_FILE", "none")),
                     "load": list(os.getloadavg())})
    bad = 0
    for rnd in range(a.rounds):
        for i, (tag, members) in enumerate(rows):
            print(f"matrix: round {rnd + 1}/{a.rounds} row {i + 1}/{len(rows)} {tag}", file=sys.stderr, flush=True)
            if not run_row(a.vtceil, tag, members, a.results, {"round": rnd, "row": i, "start_delay": a.start_delay}):
                bad += 1
            time.sleep(a.gap)
    emit(a.results, {"tool": "matrix", "end_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "seconds": round(time.time() - t0, 1),
                     "rows_not_ok": bad, "load": list(os.getloadavg())})
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
