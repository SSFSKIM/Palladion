#!/usr/bin/env python3
"""Prove staticrun on one encoder's real stream (e.g. NVENC's): insert repeats after chosen frames, decode,
and check every output frame's MD5 against the original decode expanded by the repeat counts.

    prove_stream.py IN.mp4 hevc|av1 [--ffmpeg FF]
"""
import argparse, hashlib, json, os, random, subprocess, sys, tempfile, time

here = os.path.dirname(os.path.abspath(__file__))


def md5s(ff, path, fmt=None):
    cmd = [ff, "-v", "error"] + (["-f", fmt] if fmt else []) + ["-i", path, "-f", "framemd5", "-"]
    out = subprocess.run(cmd, capture_output=True, text=True, check=True).stdout
    return [l.rsplit(",", 1)[1].strip() for l in out.splitlines() if l and not l.startswith("#")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("input")
    ap.add_argument("codec")
    ap.add_argument("--ffmpeg", default="ffmpeg")
    a = ap.parse_args()
    td = tempfile.mkdtemp(prefix="encceil-prove-")
    raw = os.path.join(td, "in." + ("hevc" if a.codec == "hevc" else "obu"))
    bsf = ["-bsf:v", "hevc_mp4toannexb", "-f", "hevc"] if a.codec == "hevc" else ["-f", "obu"]
    subprocess.run([a.ffmpeg, "-v", "error", "-i", a.input, "-c", "copy"] + bsf + ["-y", raw], check=True)
    orig = md5s(a.ffmpeg, raw)
    rnd = random.Random(7)
    reps = [0] * len(orig)
    for i in range(len(orig)):
        reps[i] = rnd.choice([0, 0, 0, 1, 3, 9])
    reps[len(orig) // 2] = 300  # a long hold (POC wrap / uniform spacing)
    reps[-1] = 5
    out = os.path.join(td, "out." + ("hevc" if a.codec == "hevc" else "obu"))
    t0 = time.process_time()
    p = subprocess.run([sys.executable, os.path.join(here, "staticrun.py"), a.codec, raw, json.dumps(reps), out],
                       capture_output=True, text=True)
    cpu = time.process_time() - t0
    if p.returncode:
        print(json.dumps({"input": os.path.basename(a.input), "ok": False, "refused": p.stderr.strip()[-300:]}))
        return
    got = md5s(a.ffmpeg, out)
    want = [h for h, r in zip(orig, reps) for h in [h] * (1 + r)]
    bad = sum(1 for x, y in zip(got, want) if x != y) + abs(len(got) - len(want))
    print(json.dumps({"input": os.path.basename(a.input), "ok": bad == 0, "frames_in": len(orig),
                      "frames_out": len(got), "expected": len(want), "mismatches": bad,
                      "bytes_in": os.path.getsize(raw), "bytes_out": os.path.getsize(out),
                      "stderr": p.stderr.strip()[-200:]}))


if __name__ == "__main__":
    main()
