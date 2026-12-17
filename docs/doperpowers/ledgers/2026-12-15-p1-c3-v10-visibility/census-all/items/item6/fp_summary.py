"""Item 6's summary (M1 for V10, C3, 2026-12-17): the redraw fingerprint run over the always_redraw scenes at each
scene's own fps (fp_hooks.py), a run of the mirror. Streams fp.jsonl once.

Per site and per scene (median, p90, max): distinct member entries raw, float32, translation frame, similarity frame;
family entries; members per frame; CE points and verbs summed over the distinct entries (the inputs of the byte
figures, which fp_bytes.py turns into PathData resource bytes and Path node marginal bytes by the emitter's refit).
Structure stability, members with updaters, the become classes (a, alias, b, divergent), the revised (b)'s failing
conditions, the model checks and their differing attributes, calls refused unchecked, creation reads, hook cost.
The divergent samples (float64) and the failing-check samples, pruned to the top 50 sites by calls, written as JSON
lines and zstd-compressed beside OUT.md, with their sizes.

    python3 fp_summary.py fp.jsonl population.json OUT.md SAMPLES_PREFIX"""
import collections as C
import json
import os
import subprocess
import sys

RUN, POP, OUT, PFX = sys.argv[1:5]
pop = json.load(open(POP))
root_of = {"|".join(e[:3]): e[3] for e in pop["entries"]}
size = C.Counter(e[3] for e in pop["entries"])
V = ("raw", "float32", "translation", "similarity")


def fmt(keys):
    roots = {root_of.get(k, k) for k in keys}
    return f"{len(roots):,} [{sum(size.get(r, 1) for r in roots):,}]"


def q(v):
    v = sorted(v)
    if not v:
        return "-"
    return f"{v[len(v) // 2]:,} / {v[int(0.9 * (len(v) - 1))]:,} / {v[-1]:,}"


scene = {}           # key -> per-scene totals
site_rows = []       # (key, site, calls, frames, entries[4], fam[4], points[4], verbs[4], members q)
kinds, b_fails, checked, failed, diff_attrs = C.Counter(), C.Counter(), C.Counter(), C.Counter(), C.Counter()
struct = C.Counter()
samples, fsamples = [], []
crash, errs_h, other_become = [], C.Counter(), 0
t_hash = t_check = 0.0
n_hash = 0
cre = C.Counter()
buf = []
with open(RUN) as fh:
    for line in fh:
        try:
            d = json.loads(line)
        except ValueError:
            buf = []
            continue
        if d.get("t") != "unit":
            if d.get("t") == "fp":
                buf.append(d)
            continue
        k = "|".join((d["video"], d["unit"], d["only"][0]))
        fps = [x for x in buf if x.get("scene") == d["only"][0]]
        buf = []
        if not fps or fps[0].get("error"):
            crash.append((k, d.get("late"), d.get("code"), (fps[0].get("error") if fps else "no fp line")))
            continue
        f = fps[0]
        st = scene[k] = {"fps": f.get("fps"), "frames": f.get("frames_with_redraw", 0), "calls": 0,
                         "entries": [0, 0, 0, 0], "fam": [0, 0, 0, 0], "pts": [0, 0, 0, 0], "verbs": [0, 0, 0, 0],
                         "mpf": f.get("members_per_frame"), "sites": len(f["sites"]), "div": 0,
                         "upd": bool(f.get("any_upd_member")), "ar_stable": f.get("ar_struct_stable")}
        other_become += f.get("other_become", 0)
        t_hash += f.get("hash_s", 0)
        t_check += f.get("check_s", 0)
        n_hash += f.get("members_hashed", 0)
        errs_h.update(f.get("errors", {}))
        if f.get("n_creation_reads"):
            cre["scenes"] += 1
            cre["reads"] += f["n_creation_reads"]
            if any(x[-1] for x in f.get("creation_reads", [])):
                cre["scenes, tracker animated"] += 1
        for name, s in f["sites"].items():
            st["calls"] += s["calls"]
            for v in range(4):
                st["entries"][v] += s["member_entries"][v]
                st["fam"][v] += s["family_entries"][v]
                st["pts"][v] += s["points"][v]
                st["verbs"][v] += s["verbs"][v]
            site_rows.append((k, name, s["calls"], s["frames"], s["member_entries"], s["family_entries"], s["points"], s["verbs"],
                              s["members"]))
            struct["sites"] += 1
            struct["stable" if s["struct_stable"] else "changes"] += 1
            if s.get("struct_dir"):
                struct["changes, " + s["struct_dir"]] += 1
            if s.get("upd_member_calls"):
                struct["sites with a member carrying updaters"] += 1
            for kd, n in s.get("kinds", {}).items():
                kinds[kd] += n
            if s.get("kinds", {}).get("div"):
                st["div"] += 1
            b_fails.update(s.get("b_fails", {}))
            checked.update(s.get("checked", {}))
            failed.update(s.get("failed", {}))
            diff_attrs.update(s.get("diff_attrs", {}))
            kinds["unchecked (match_*/stretch, refused)"] += s.get("unchecked_refused", 0)
            if s.get("samples"):
                samples.append((s["calls"], k, name, s["samples"]))
            if s.get("fail_samples"):
                fsamples.append((s["calls"], k, name, s["fail_samples"]))

keys = set(scene)
L = [f"# Item 6: the redraw fingerprint run (a run of the mirror)", "",
     f"Scenes with a fingerprint line: {fmt(keys)}; crashed or no line: {len(crash)}. Sites: {len(site_rows):,}; redraw "
     f"calls: {sum(r[2] for r in site_rows):,}; members hashed: {n_hash:,}; hook time: hashing {t_hash:,.0f} s, checks "
     f"{t_check:,.0f} s.", "",
     "## Per scene (median / p90 / max)", "", "| measure | " + " | ".join(V) + " |", "|---|---|---|---|---|",
     "| distinct member entries | " + " | ".join(q([s["entries"][v] for s in scene.values()]) for v in range(4)) + " |",
     "| distinct family entries | " + " | ".join(q([s["fam"][v] for s in scene.values()]) for v in range(4)) + " |",
     "| CE points over the distinct entries | " + " | ".join(q([s["pts"][v] for s in scene.values()]) for v in range(4)) + " |", "",
     f"Frames with a redraw: {q([s['frames'] for s in scene.values()])}; redraw calls: "
     f"{q([s['calls'] for s in scene.values()])}; sites: {q([s['sites'] for s in scene.values()])}; members per frame "
     f"(each scene's median, then its max): {q([s['mpf'][0] for s in scene.values() if s['mpf']])}, "
     f"{q([s['mpf'][2] for s in scene.values() if s['mpf']])}.", "",
     "## Per site (median / p90 / max)", "", "| measure | " + " | ".join(V) + " |", "|---|---|---|---|---|",
     "| distinct member entries | " + " | ".join(q([r[4][v] for r in site_rows]) for v in range(4)) + " |",
     "| distinct family entries | " + " | ".join(q([r[5][v] for r in site_rows]) for v in range(4)) + " |",
     "| CE points over the distinct entries | " + " | ".join(q([r[6][v] for r in site_rows]) for v in range(4)) + " |", "",
     f"Calls a site: {q([r[2] for r in site_rows])}; frames a site: {q([r[3] for r in site_rows])}; members a call "
     f"(each site's median): {q([r[8][0] for r in site_rows if r[8]])}.", "",
     "Totals over all scenes: entries " + ", ".join(f"{V[v]} {sum(s['entries'][v] for s in scene.values()):,}"
                                                     for v in range(4)) +
     "; CE points over the distinct entries " + ", ".join(f"{V[v]} {sum(s['pts'][v] for s in scene.values()):,}" for v in range(4)) + ".", "",
     "## Entries against frames, the top 50 scenes by raw entries", "",
     "| scene | fps | frames | calls | raw | float32 | translation | similarity | CE points raw | CE points translation |",
     "|---|---|---|---|---|---|---|---|---|---|"]
for k, s in sorted(scene.items(), key=lambda x: -x[1]["entries"][0])[:50]:
    L.append(f"| `{k}` | {s['fps']} | {s['frames']:,} | {s['calls']:,} | " + " | ".join(f"{x:,}" for x in s["entries"])
             + f" | {s['pts'][0]:,} | {s['pts'][2]:,} |")
stable = {k for k, s in scene.items() if s["ar_stable"]}
ar_any = {k for k, s in scene.items() if s["ar_stable"] is not None}
L += ["", "## Structure and updaters", "",
      f"- Sites with a stable structure (tree, classes, child and curve counts unchanged over every call): "
      f"{struct['stable']:,} of {struct['sites']:,}; changing {struct['changes']:,} (grows {struct['changes, grows']:,}, "
      f"shrinks {struct['changes, shrinks']:,}, both {struct['changes, both']:,}).",
      f"- Scenes whose always_redraw sites are all stable: {fmt(stable)} of {fmt(ar_any)}.",
      f"- Sites where a redrawn member carries updaters of its own: {struct['sites with a member carrying updaters']:,};"
      f" scenes: {fmt({k for k, s in scene.items() if s['upd']})}.",
      f"- become calls outside an attributed site: {other_become:,}.", "",
      "## become classes (calls)", "",
      "- " + ", ".join(f"{kd} {n:,}" for kd, n in kinds.most_common()) + ".",
      f"- Sites with any divergent call: {sum(1 for r in samples):,}; scenes: {fmt({k for k, s in scene.items() if s['div']})}.",
      "- The revised (b)'s failing conditions (calls): " + (", ".join(f"{w} {n:,}" for w, n in b_fails.most_common())
                                                           or "none") + ".",
      "- Model checks: " + ", ".join(f"{kd} {checked[kd]:,} checked, {failed[kd]:,} failed" for kd in sorted(checked))
      + ". Differing attributes: " + (", ".join(f"{a} {n:,}" for a, n in diff_attrs.most_common()) or "none") + ".",
      f"- Creation reads (a tracker read as a number inside always_redraw's first func() call): {cre['scenes']:,} scenes, "
      f"{cre['reads']:,} reads; scenes where that tracker is animated: {cre['scenes, tracker animated']:,}.", ""]

path = f"{PFX}-sites.jsonl"
with open(path, "w") as fh:
    for k, name, calls, frames, ent, fam, pts, verbs, mem in site_rows:
        fh.write(json.dumps({"scene": k, "site": name, "fps": scene[k]["fps"], "calls": calls, "frames": frames,
                             "entries": ent, "family_entries": fam, "points": pts, "verbs": verbs, "members": mem}) + "\n")
subprocess.run(["zstd", "-19", "-q", "-f", path, "-o", path + ".zst"], check=True)
L.append(f"- Per-site table (every site, its counts): `{os.path.basename(path)}.zst`, "
         f"{os.path.getsize(path + '.zst'):,} bytes zstd.")
for name, rows in (("divergent", samples), ("failing-check", fsamples)):
    top = sorted(rows, key=lambda x: -x[0])[:50]
    path = f"{PFX}-{name}.jsonl"
    with open(path, "w") as fh:
        for calls, k, site, sm in top:
            fh.write(json.dumps({"scene": k, "site": site, "calls": calls, "samples": sm}) + "\n")
    raw = os.path.getsize(path)
    subprocess.run(["zstd", "-19", "-q", "-f", path, "-o", path + ".zst"], check=True)
    L.append(f"- {name} samples: {len(rows):,} sites kept samples; the top {len(top)} by calls written, "
             f"{raw:,} bytes as JSON, {os.path.getsize(path + '.zst'):,} zstd (`{os.path.basename(path)}.zst`).")
L += ["", f"Hook errors (counted, never raised): {dict(errs_h) or 'none'}."]
if crash:
    L += ["", "Crashed or no line: " + "; ".join(f"{c[0]} (late {c[1]}, exit {c[2]}, {str(c[3])[:80]})"
                                                for c in crash[:30])]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
