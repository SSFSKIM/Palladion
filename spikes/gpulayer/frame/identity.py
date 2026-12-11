#!/usr/bin/env python3
"""identity.py: spike B's identity runs on one host (rule 1's proof on real frames; notes/harness.md).

  identity.py --bin PGL_FRAMES --out DIR (--pdl FILE [--scales 1,2] | --package FILE... [--size WxH])
              [--sections reference,matrix,mutations,fusion,paint] [--backend metal|vulkan] [--frames LIST]

Per input and size, with every run's per-frame BLAKE3 (pgl-frames --delivery hash --hashes):
  reference  the production reference (--path prod); for a package also FrameRenderer (--path renderer), which must
             equal it frame for frame: the chain FrameRenderer == reference.
  matrix     the layer path over a pairwise-covering set of switch combinations (threads 1..cores, pack 1..32, shuffled
             order, serialize, wait, fused, target, upload, binding, sync derived/oracle), each frame against the
             reference: the chain reference == layer.
  mutations  drop-pass and drop-join (negative controls) at a stressing configuration: how many frames each changed
             (a mutation that changes nothing is a finding, not a failure).
  fusion     fused vs unfused, RGBA8 and NV12 (the unfused chain: resolve, composite, production's conversion; the
             fused: one dispatch), each as emitted and with contraction off (--no-contract), and NV12 with the device's
             unorm table; per pair the frames that differ and, for the first, the first differing pixel and its values.
  paint      package-paint forms 1 vs 2 at every=1 and 16, as emitted and --no-contract, and fused vs unfused per form.
Inputs are named by their file stem; no path is printed (the repository is public). Prints one JSON line per check and a
summary line; exits 1 if a check that must hold failed (reference chain, matrix), else 0.
"""
import argparse
import json
import os
import random
import subprocess
import sys
from pathlib import Path


def run(binary, args, out, tag):
    """One pgl-frames run; returns (json, {frame: hash})."""
    hashes = out / f"{tag}.tsv"
    cmd = [binary] + args + ["--delivery", "hash", "--hashes", str(hashes)]
    p = subprocess.run(cmd, capture_output=True, text=True)
    line = next((l for l in p.stdout.splitlines() if l.startswith("{")), None)
    if p.returncode not in (0, 1) or line is None:
        err = p.stderr.strip().splitlines()[-1] if p.stderr.strip() else f"exit {p.returncode}"
        return {"error": err}, {}
    h = {}
    if hashes.exists():
        for l in hashes.read_text().splitlines():
            f, x = l.split("\t")
            h[int(f)] = x
    return json.loads(line), h


def compare(a, b):
    common = sorted(set(a) & set(b))
    diff = [f for f in common if a[f] != b[f]]
    return len(common), diff


def pair_possible(a, va, b, vb):
    """Whether some valid combination holds both values (--binding groups runs production's unfused texture path)."""
    d = {a: va, b: vb}
    if d.get("binding") == "groups" and (d.get("fused") is True or d.get("target") not in (None, "texture")):
        return False
    return True


def pairwise(params, seed=7, extra=()):
    """A greedy pairwise-covering set over `params` (name -> values) of valid combinations: every pair of values of two
    switches that a valid combination can hold is present in at least one, plus `extra` combinations."""
    names = list(params)
    uncovered = set()
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            for va in params[a]:
                for vb in params[b]:
                    if pair_possible(a, va, b, vb):
                        uncovered.add((a, va, b, vb))
    rng = random.Random(seed)
    combos = [dict(e) for e in extra]
    for c in combos:
        for i, a in enumerate(names):
            for b in names[i + 1:]:
                uncovered.discard((a, c[a], b, c[b]))
    while uncovered:
        best, gain = None, -1
        target = sorted(uncovered, key=str)[0]
        for _ in range(256):
            c = {n: rng.choice(params[n]) for n in names}
            a, va, b, vb = target
            c[a], c[b] = va, vb
            if c["binding"] == "groups" and a != "binding" and b != "binding":
                c["fused"], c["target"] = False, "texture"
            if not valid(c):
                continue
            g = sum(1 for i, x in enumerate(names) for y in names[i + 1:] if (x, c[x], y, c[y]) in uncovered)
            if g > gain:
                best, gain = c, g
        if best is None:
            uncovered.discard(target)
            continue
        combos.append(best)
        for i, a in enumerate(names):
            for b in names[i + 1:]:
                uncovered.discard((a, best[a], b, best[b]))
    return combos


def fit(c, max_slots):
    """The configuration within the frame-memory budget: depth 1 from pack 4 up, and fewer workers when
    workers x pack x depth slots would not fit (the run records what it ran)."""
    c = dict(c)
    c["depth"] = 1 if c["pack"] >= 4 else 2
    c["threads"] = max(1, min(c["threads"], max_slots // (c["pack"] * c["depth"])))
    return c


def layer_args(c):
    a = ["--path", "layer", "--threads", str(c["threads"]), "--pack", str(c["pack"]), "--wait", c["wait"],
         "--depth", str(c.get("depth", 2)),
         "--target", c["target"], "--upload", c["upload"], "--binding", c["binding"], "--sync", c["sync"]]
    if c["shuffle"]:
        a += ["--shuffle", "11"]
    if c["serialize"]:
        a += ["--serialize"]
    if c["fused"]:
        a += ["--fused"]
    return a


def valid(c):
    if c["binding"] == "groups" and (c["fused"] or c["target"] != "texture"):
        return False
    return True


def first_diff(binary, base_args, a_args, b_args, frame, out, tag, nv12):
    """Dumps one frame from both runs and finds the first differing pixel (raw tight bytes)."""
    da, db = out / f"{tag}.a", out / f"{tag}.b"
    for d, extra in ((da, a_args), (db, b_args)):
        d.mkdir(parents=True, exist_ok=True)
        subprocess.run([binary] + base_args + extra + ["--frames", str(frame), "--dump", str(d), "--delivery", "hash"],
                       capture_output=True, text=True)
    fa, fb = da / f"{frame}.raw", db / f"{frame}.raw"
    if not fa.exists() or not fb.exists():
        return {"frame": frame, "dump": "missing"}
    ba, bb = fa.read_bytes(), fb.read_bytes()
    n = sum(1 for x, y in zip(ba, bb) if x != y)
    i = next((k for k, (x, y) in enumerate(zip(ba, bb)) if x != y), None)
    r = {"frame": frame, "bytes_differing": n}
    if i is not None:
        if nv12:
            r.update({"first_byte": i, "a": ba[i], "b": bb[i]})
        else:
            px = i // 4
            r.update({"first_pixel": px, "a_rgba": list(ba[px * 4:px * 4 + 4]), "b_rgba": list(bb[px * 4:px * 4 + 4])})
    for p in (fa, fb):
        p.unlink()
    return r


def nv12_sanity(binary, base, out, tag, frame):
    """The NV12 chain against the RGBA8 frame on the CPU: luma by BT.709 limited range from the frame's codes, within
    one code of the GPU's, and how many luma bytes differ (a check that the chain converts the frame it should)."""
    d = out / f"{tag}.san"
    d.mkdir(parents=True, exist_ok=True)
    on = ["--path", "layer", "--frames", str(frame), "--dump", str(d), "--delivery", "hash"]
    subprocess.run([binary] + base + on + ["--target", "buffer-readback"], capture_output=True)
    rgba = (d / f"{frame}.raw").read_bytes()
    (d / f"{frame}.raw").rename(d / "rgba.raw")
    subprocess.run([binary] + base + on + ["--output", "nv12"], capture_output=True)
    nv = (d / f"{frame}.raw").read_bytes()
    n = len(rgba) // 4
    kr, kb = 0.2126, 0.0722
    worst, over = 0, 0
    for i in range(0, n, 97):  # a sample of pixels
        r, g, b = rgba[4 * i] / 255, rgba[4 * i + 1] / 255, rgba[4 * i + 2] / 255
        y = 16 + 219 * (kr * r + (1 - kr - kb) * g + kb * b)
        e = abs(round(y) - nv[i])
        worst = max(worst, e)
        over += e > 1
    for f in d.iterdir():
        f.unlink()
    return {"luma_max_code_diff": worst, "luma_over_one_code": over, "sampled": len(range(0, n, 97)),
            "luma_mean": sum(nv[:n]) / n, "chroma_mean": sum(nv[n:]) / max(1, len(nv) - n)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--pdl")
    ap.add_argument("--scales", default="1")
    ap.add_argument("--package", action="append", default=[])
    ap.add_argument("--size", default="1920x1080")
    ap.add_argument("--sections", default="reference,matrix,mutations,fusion,paint")
    ap.add_argument("--backend", default=None)
    ap.add_argument("--frames", default=None)
    ap.add_argument("--max-threads", type=int, default=os.cpu_count() or 8)
    ap.add_argument("--allow-gpu-hang", action="store_true", help="run drop-pass on Metal too (it hangs the GPU)")
    ap.add_argument("--matrix", choices=("pairwise", "extremes"), default="pairwise",
                    help="extremes: only today's shape and the all-on shape (long inputs)")
    a = ap.parse_args()
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    sections = set(a.sections.split(","))
    common = []
    if a.backend:
        common += ["--backend", a.backend]
    if a.frames:
        common += ["--frames", a.frames]
    inputs = []
    if a.pdl:
        for s in a.scales.split(","):
            inputs.append((f"{Path(a.pdl).stem}@{s}", ["--pdl", a.pdl, "--scale", s], 1920 * 1080 * float(s) ** 2))
    for p in a.package:
        w, h = (int(x) for x in a.size.split("x"))
        stem = Path(p).parent.name if Path(p).stem == "scene" else Path(p).stem
        inputs.append((f"{stem}@{a.size}", ["--package", p, "--size", a.size], w * h))
    failed = 0
    summary = []

    def say(d):
        print(json.dumps(d), flush=True)

    for name, inp, pixels in inputs:
        base = common + inp
        max_slots = max(1, int(12e9 // (pixels * 26)))  # a slot: Y5 (16 B), the frame and its readback (4 + 4 B), ~2 B spare
        tag0 = name.replace("@", "_").replace("x", "_")
        ref_j, ref = run(a.bin, base + ["--path", "prod"], out, f"{tag0}.prod")
        say({"input": name, "check": "reference", "frames": len(ref), "errors": ref_j.get("errors"),
             "empty_overlay_frames": ref_j.get("empty_overlay_frames"), "tier1_left_out": ref_j.get("tier1_frames_left_out"),
             "backend": ref_j.get("backend"), "error": ref_j.get("error")})
        if not ref:
            failed += 1
            continue
        if "reference" in sections and inp[0] == "--package":
            rj, rh = run(a.bin, base + ["--path", "renderer"], out, f"{tag0}.renderer")
            n, diff = compare(ref, rh)
            ok = n == len(ref) and not diff and not rj.get("errors")
            failed += not ok
            say({"input": name, "check": "FrameRenderer == reference", "frames_compared": n, "differing": diff[:20],
                 "ok": ok, "error": rj.get("error")})
            summary.append((name, "renderer==reference", ok, n))
        if "matrix" in sections:
            cores = a.max_threads
            params = {"threads": sorted({1, max(1, cores // 2), cores}), "pack": [1, 4, 32], "shuffle": [False, True],
                      "serialize": [False, True], "wait": ["none", "frame"], "fused": [False, True],
                      "target": ["texture", "buffer", "buffer-readback"], "upload": ["direct", "copy"],
                      "binding": ["root", "groups"], "sync": ["derived", "oracle"]}
            extra = [dict(threads=1, pack=1, shuffle=False, serialize=True, wait="frame", fused=False, target="texture",
                          upload="copy", binding="groups", sync="derived"),
                     dict(threads=cores, pack=32, shuffle=True, serialize=False, wait="none", fused=True,
                          target="buffer-readback", upload="direct", binding="root", sync="derived")]
            combos = pairwise(params, extra=extra) if a.matrix == "pairwise" else [dict(e) for e in extra]
            bad = 0
            for k, c in enumerate(combos):
                c = fit(c, max_slots)
                j, h = run(a.bin, base + layer_args(c) + ["--mem-gb", "14"], out, f"{tag0}.m{k}")
                n, diff = compare(ref, h)
                ok = n == len(ref) and not diff and not j.get("errors") and not j.get("repeat_mismatches")
                bad += not ok
                say({"input": name, "check": "layer == reference", "config": c, "frames_compared": n,
                     "differing": diff[:20], "errors": j.get("errors"), "ok": ok, "error": j.get("error")})
            failed += bad
            summary.append((name, f"matrix ({len(combos)} configs)", bad == 0, len(combos)))
        if "mutations" in sections:
            stress = dict(threads=a.max_threads, pack=32, shuffle=True, serialize=False, wait="none", fused=False,
                          target="texture", upload="copy", binding="root", sync="derived")
            # pack 1 puts each frame's resolve right before its composite (the race drop-pass opens); pack 32 records
            # a list's resolves first, so its first composite comes 32 resolves later (phase order hides the race).
            # On Metal, drop-pass hangs the GPU (the backend's watchdog aborts the process, which then cannot exit while
            # the command buffer is stuck): only with --allow-gpu-hang (notes/harness.md).
            modes = ("drop-pass", "drop-join") if ref_j.get("backend") != "metal" or a.allow_gpu_hang else ("drop-join",)
            for m in modes:
                for fused, pack, ser in ((False, 1, False), (False, 32, False), (True, 1, False), (False, 1, True)):
                    c = fit(dict(stress, sync=m, fused=fused, pack=pack, serialize=ser), max_slots)
                    j, h = run(a.bin, base + layer_args(c) + ["--mem-gb", "14", "--repeat", "3"], out, f"{tag0}.{m}{int(fused)}{pack}{int(ser)}")
                    n, diff = compare(ref, h)
                    say({"input": name, "check": f"mutation {m}", "config": c, "frames_compared": n,
                         "frames_changed": len(diff), "repeat_mismatches": j.get("repeat_mismatches"),
                         "errors": j.get("errors"), "error": j.get("error")})
        if "fusion" in sections:
            on = ["--path", "layer", "--threads", "2", "--pack", "4", "--target", "buffer-readback"]
            for nc in ([], ["--no-contract"]):
                uj, uh = run(a.bin, base + on + nc, out, f"{tag0}.unfused{len(nc)}")
                fj, fh = run(a.bin, base + on + nc + ["--fused"], out, f"{tag0}.fused{len(nc)}")
                n, diff = compare(uh, fh)
                d = {"input": name, "check": "fused == unfused (RGBA8)", "no_contract": bool(nc), "frames_compared": n,
                     "differing": len(diff), "unfused_equals_reference": compare(ref, uh)[1] == [] if not nc else None}
                if diff:
                    d["first"] = first_diff(a.bin, base + on + nc, [], ["--fused"], diff[0], out, f"{tag0}.fd", False)
                say(d)
                nv = ["--path", "layer", "--threads", "2", "--pack", "4", "--output", "nv12", "--target", "texture"]
                cj, ch = run(a.bin, base + nv + nc, out, f"{tag0}.nv12u{len(nc)}")
                if not nc and ch:
                    say({"input": name, "check": "NV12 chain converts the frame", "distinct_frames": len(set(ch.values())),
                         **nv12_sanity(a.bin, base, out, tag0, min(ch))})
                for table in ([], ["--nv12-table"]):
                    gj, gh = run(a.bin, base + nv + nc + ["--fused"] + table, out, f"{tag0}.nv12f{len(nc)}{len(table)}")
                    n, diff = compare(ch, gh)
                    d = {"input": name, "check": "fused == unfused (NV12)", "no_contract": bool(nc), "table": bool(table),
                         "frames_compared": n, "differing": len(diff),
                         "unorm_table_is_division": cj.get("unorm_table_is_division"), "error": gj.get("error") or cj.get("error")}
                    if diff:
                        d["first"] = first_diff(a.bin, base + nv + nc, [], ["--fused"] + table, diff[0], out, f"{tag0}.nd", True)
                    say(d)
        if "paint" in sections:
            on = ["--path", "layer", "--threads", "2", "--pack", "4", "--target", "buffer-readback"]
            for k in (1, 16):
                for nc in ([], ["--no-contract"]):
                    res = {}
                    for form in (1, 2):
                        for fused in ([], ["--fused"]):
                            pa = ["--package-paint", f"form={form}", f"every={k}"]
                            _, h = run(a.bin, base + on + nc + pa + fused, out, f"{tag0}.p{form}{k}{len(nc)}{len(fused)}")
                            res[(form, bool(fused))] = (h, pa + fused)
                    say({"input": name, "check": "the package paint changes frames (form 1 vs reference)", "every": k,
                         "no_contract": bool(nc), "frames_changed": len(compare(ref, res[(1, False)][0])[1]),
                         "frames_compared": compare(ref, res[(1, False)][0])[0]})
                    for x, y, what in (((1, False), (2, False), "form 1 == form 2 (unfused)"),
                                       ((1, True), (2, True), "form 1 == form 2 (fused)"),
                                       ((1, False), (1, True), "form 1 fused == unfused"),
                                       ((2, False), (2, True), "form 2 fused == unfused")):
                        n, diff = compare(res[x][0], res[y][0])
                        d = {"input": name, "check": what, "every": k, "no_contract": bool(nc), "frames_compared": n,
                             "differing": len(diff)}
                        if diff:
                            d["first"] = first_diff(a.bin, base + on + nc, res[x][1], res[y][1], diff[0], out,
                                                    f"{tag0}.pd", False)
                        say(d)
    say({"summary": [{"input": n, "check": c, "ok": ok, "count": k} for n, c, ok, k in summary], "failed": failed})
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
