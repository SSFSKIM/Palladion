"""summarize.py TALLY.json ADMIT.jsonl OUT_DIR: the class table and per-case results (json + md)."""
from __future__ import annotations

import collections
import json
import sys
from pathlib import Path

STYLE_TOL = 1 / 255


def case_verdict(r):
    if not r.get("admitted"):
        st = r.get("stands")
        return "not admitted", (st if isinstance(st, str) else f"{st.get('family')} at {st.get('cls')}: "
                                f"{(st.get('msg') or '')[:120]}")
    m = r["measure"]
    if m.get("release_status"):
        return ("release refuses too" if m["release_status"] == "refused" else "release record unusable"), \
            f"release {m['release_status']}: {m.get('release_error', '')[:100]}"
    readable = any(m.get(k) is not None for k in ("max_px", "presence_frames_differ", "presence_boundaries_differ"))
    if not readable:
        why = m.get("read", "")
        sdk = m.get("sdk")
        if isinstance(sdk, dict):
            why = sdk.get("why") or sdk.get("msg") or why
        return "unreadable", str(why)[:120]
    vis = []
    if (m.get("max_px") or 0) > 1:
        vis.append(f"{m['max_px']:.2f} px")
    timing = [f"frame count {m.get('frames')}"] if m.get("frame_count_differs") else []
    if m.get("presence_frames_differ") or m.get("presence_boundaries_differ"):
        vis.append("presence on {} {}".format(m.get("presence_frames_differ") or m.get("presence_boundaries_differ"),
                                              "frames" if "presence_frames_differ" in m else "boundaries"))
    if m.get("order_frames_differ") or m.get("order_boundaries_differ"):
        vis.append("paint order on {}".format(m.get("order_frames_differ") or m.get("order_boundaries_differ")))
    style = []
    if (m.get("style_max_diff") or 0) > STYLE_TOL:
        style.append(f"style {m['style_max_diff']:.4g}")
    if (m.get("style_max_stroke_width_diff") or 0) > 1e-9:
        style.append(f"stroke width {m['style_max_stroke_width_diff']:.4g}")
    return ("visibly different" if vis else "within tolerance"), "; ".join(vis + timing + style) or "-"


def main(tally_p, admit_p, out_dir):
    tally = json.loads(Path(tally_p).read_text())
    rows = [json.loads(l) for l in Path(admit_p).read_text().splitlines() if l.strip()] if Path(admit_p).exists() else []
    out = Path(out_dir)
    by_fam = collections.defaultdict(list)
    for r in rows:
        if "verdict" not in r:  # a record summarised before (results/*sample.json) keeps its verdict and scrubbed note
            v, why = case_verdict(r)
            if v == "visibly different" and r["pop"] == "oracle":
                v = "visibly different (oracle, not attributed)"
            if r.get("stacked") and r.get("admitted"):
                why = "with also admitted: " + ", ".join(sorted({s[0] for s in r["stacked"]})) + "; " + why
            r["verdict"], r["why"] = v, why
        if r.get("manim"):  # the same case on Manim's clock (K1's rerun; its own `clock`: exact where the case pins)
            mm = r["manim"]
            mv, mwhy = case_verdict(mm)
            if mv == "visibly different" and r["pop"] == "oracle":
                mv = "visibly different (oracle, not attributed)"
            if mm.get("stacked") and mm.get("admitted"):
                mwhy = "with also admitted: " + ", ".join(sorted({s[0] for s in mm["stacked"]})) + "; " + mwhy
            mm["verdict"], mm["why"] = mv, mwhy
        by_fam[r["family"]].append(r)
    fams = {}
    for f, e in sorted(tally["families"].items(), key=lambda kv: -kv[1]["total"]):
        plan = tally["plan"].get(f, {})
        rs = by_fam.get(f, [])
        if f.startswith("fails:"):
            verdict = "error (not a refusal)"
        elif f.startswith("engine:"):
            verdict = "no admit path (the check is in the C++ engine)"
        elif plan.get("verdict"):
            verdict = plan["verdict"]
        elif not rs:
            verdict = "not sampled"
        else:
            vs = collections.Counter(r["verdict"] for r in rs)
            if vs["visibly different"]:
                verdict = "visibly different"
            elif vs["visibly different (oracle, not attributed)"]:
                verdict = ("visibly different in oracle cases only, not attributed to the class (the oracle's trunk "
                           "baseline differs too)")
            elif vs["within tolerance"]:
                verdict = "invisible-only" + (" (style named)" if any("style" in r["why"] or "stroke" in r["why"]
                                                                       for r in rs if r["verdict"] == "within tolerance") else "")
                if vs["not admitted"]:
                    verdict += f"; {vs['not admitted']} of {len(rs)} not admitted"
            elif vs["release refuses too"]:
                verdict = "the release refuses too (the SDK's refusal matches the pinned release)"
            elif vs["unreadable"]:
                verdict = "not measured: admitted, but the record cannot read the admitted cases"
            else:
                verdict = "no admit path found by switching: every sampled case stays refused (another refusal stands)"
            verdict += " [" + ", ".join(f"{k} {v}" for k, v in sorted(vs.items())) + "]"
            ms = [r["manim"] for r in rs if r.get("manim")]
            if ms:
                clocks = collections.Counter(m.get("clock") for m in ms)
                verdict += (f"; on Manim's clock where the case pins nothing ({', '.join(f'{k} {v}' for k, v in sorted(clocks.items()))}): ["
                            + ", ".join(f"{k} {v}" for k, v in sorted(collections.Counter(m["verdict"] for m in ms).items()))
                            + "]")
        fams[f] = {"total": e["total"], "by_pop": e["by_pop"], "fine_classes": len(e["classes"]),
                   "sampled": len(rs), "verdict": verdict, "why": plan.get("why")}
    pops = tally["populations"]
    extra = {k: tally[k] for k in ("clocks", "populations_manim") if k in tally}
    (out / "classes_table.json").write_text(json.dumps({"populations": pops, **extra, "families": fams}, indent=1))
    (out / "sample.json").write_text(json.dumps(rows, indent=1, default=str))
    order = ["s14", "composed", "scenelist", "owners_manim", "oracle", "grid", "updater_calls", "authoring"]
    clocks = tally.get("clocks", {})  # the frame clock each population's scenes were built on
    md = ["## Populations", "", "| population | clock | cases | builds | refused | rejected | fails | not written | timeout |",
          "|---|---|---:|---:|---:|---:|---:|---:|---:|"]
    rows_p = [(p, clocks.get(p, ""), pops.get(p, {})) for p in order]
    for p, c in tally.get("populations_manim", {}).items():  # a census rerun on Manim's clock (exact where pinned)
        rows_p.insert([q for q, _k, _c in rows_p].index(p) + 1, (p, c.get("clock", "manim"), c))
    for p, k, c in rows_p:
        md.append(f"| {p} | {k} | {c.get('cases', 0)} | {c.get('builds', 0)} | {c.get('refused', 0)} | {c.get('rejected', 0)} | "
                  f"{c.get('fails', 0)} | {c.get('not-written', 0)} | {c.get('timeout', 0)} |")
    md += ["", "## Families", "", "Counts are the census's on each population's first clock above. "
           "\"On Manim's clock\" in a verdict is the same sample rebuilt there.", "",
           "| family | cases | " + " | ".join(order) + " | fine classes | sampled | verdict |",
           "|---|---:|" + "---:|" * len(order) + "---:|---:|---|"]
    for f, d in fams.items():
        md.append(f"| `{f}` | {d['total']} | " + " | ".join(str(d['by_pop'].get(p, '')) for p in order)
                  + f" | {d['fine_classes']} | {d['sampled']} | {d['verdict']} |")
    md += ["", "## Sample", "", "| family | population | clock | case | admitted | max px | frames over 1 px | verdict | note "
           "| on Manim's clock (its clock: verdict, max px, frames over 1 px) |",
           "|---|---|---|---|---|---:|---:|---|---|---|"]

    def manim_cell(r):
        mm = r.get("manim")
        if not mm:
            return ""
        m2 = mm.get("measure") or {}
        mp2 = m2.get("max_px")
        px = "" if mp2 is None else f", {mp2:.3f} px, {m2.get('frames_over_1px', '')}"
        return f"{mm.get('clock')}: {mm['verdict']}{px}; {str(mm['why']).replace('|', '/')[:120]}"
    for f, rs in by_fam.items():
        for r in rs:
            m = r.get("measure") or {}
            mp = m.get("max_px")
            md.append(f"| `{f}` | {r['pop']} | {r.get('clock', '')} | {r['case']} | {'yes' if r.get('admitted') else 'no'} | "
                      f"{'' if mp is None else f'{mp:.3f}'} | {m.get('frames_over_1px', '')} | {r['verdict']} | "
                      f"{str(r['why']).replace('|', '/')[:160]} | {manim_cell(r)} |")
    (out / "tables.md").write_text("\n".join(md) + "\n")
    print("\n".join(md[:60]))


if __name__ == "__main__":
    main(*sys.argv[1:])
