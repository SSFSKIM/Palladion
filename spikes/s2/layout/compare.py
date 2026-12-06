"""Layout against real LaTeX (S2). Runs the Typst side through the watchdog harness with
the provenance emitter, the LaTeX side through measure_latex.py, and scores each string.

usage: compare.py SAMPLE.jsonl WORKDIR   (SAMPLE lines: {"id", "tex"})
Writes WORKDIR/{typst.jsonl, latex_req.jsonl, latex.jsonl, scores.jsonl, summary.json}
"""
import json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
EM = 10.0  # pt


def term_boxes(items, key):
    boxes = {}
    for it in items:
        k = key(it)
        if k is None or k < 0:
            continue
        b = boxes.setdefault(k, [1e9, 1e9, -1e9, -1e9])
        b[0] = min(b[0], it["x0"]); b[1] = min(b[1], it["y0"])
        b[2] = max(b[2], it["x1"]); b[3] = max(b[3], it["y1"])
    return {k: ((b[0] + b[2]) / 2 / EM, (b[1] + b[3]) / 2 / EM) for k, b in boxes.items()}


def score(t, l, size_tol, pos_tol):
    terms = t["terms"]
    def tkey(it):
        if it["l0"] is None:
            return None
        for i, (a, b, _) in enumerate(terms):
            if a <= it["l0"] < b:
                return i
        return None
    tc = term_boxes(t["items"], tkey)
    lc = term_boxes(l["items"], lambda it: it["term"])
    tw, th = t["width"], t["height"]
    lw, lh = l["width"], l["height"] + l["depth"]
    dw = abs(tw - lw) / lw if lw else (0 if tw == 0 else 1)
    dh = abs(th - lh) / lh if lh else (0 if th == 0 else 1)
    worst, worst_term, missing = 0.0, None, []
    for k in sorted(set(tc) | set(lc)):
        if k not in tc or k not in lc:
            missing.append(k)
            continue
        d = ((tc[k][0] - lc[k][0]) ** 2 + (tc[k][1] - lc[k][1]) ** 2) ** 0.5
        if d > worst:
            worst, worst_term = d, k
    reasons = []
    if dw > size_tol: reasons.append("width")
    if dh > size_tol: reasons.append("height")
    if worst > pos_tol: reasons.append("term-position")
    if missing: reasons.append("term-missing")
    return {"dw": dw, "dh": dh, "worst_em": worst, "worst_term": worst_term,
            "worst_term_tex": None if worst_term is None else t["tex"].encode()[terms[worst_term][0]:terms[worst_term][1]].decode(),
            "missing": missing, "n_terms": len(terms), "pass": not reasons, "reasons": reasons,
            "unattributed_items": sum(1 for it in t["items"] if tkey(it) is None)}


def main():
    sample, wd = sys.argv[1], sys.argv[2]
    os.makedirs(wd, exist_ok=True)
    tj = os.path.join(wd, "typst.jsonl")
    if not os.path.exists(tj):
        subprocess.run([sys.executable, os.path.join(HERE, "../harness/supervise.py"), sample, tj,
                        "--native", "--items"] + (["--ext"] if os.environ.get("S2_EXT") else []), check=True)
    texs = {json.loads(l)["id"]: json.loads(l)["tex"] for l in open(sample)}
    typ = {}
    for line in open(tj):
        r = json.loads(line)
        if r["status"] == "ok":
            r["r"]["tex"] = texs[r["id"]]
            typ[r["id"]] = r["r"]
    lq = os.path.join(wd, "latex_req.jsonl")
    with open(lq, "w") as f:
        for i, r in typ.items():
            f.write(json.dumps({"id": i, "tex": r["tex"], "terms": [[a, b] for a, b, _ in r["terms"]]}) + "\n")
    lj = os.path.join(wd, "latex.jsonl")
    if not os.path.exists(lj):
        subprocess.run([sys.executable, os.path.join(HERE, "measure_latex.py"), lq, lj], check=True)
    lat = {json.loads(l)["id"]: json.loads(l) for l in open(lj)}
    tols = {"registered": (0.05, 0.15)}
    if len(sys.argv) > 4:
        tols["proposed"] = (float(sys.argv[3]), float(sys.argv[4]))
    out = []
    for i in texs:
        rec = {"id": i, "tex": texs[i]}
        if i not in typ:
            rec["status"] = "typst-failed"
        elif not lat.get(i, {}).get("ok"):
            rec["status"] = "latex-failed"; rec["latex_error"] = lat.get(i, {}).get("error")
        else:
            rec["status"] = "scored"
            rec["multiline"] = lat[i].get("multiline")
            for name, (st, pt) in tols.items():
                rec[name] = score(typ[i], lat[i], st, pt)
        out.append(rec)
    with open(os.path.join(wd, "scores.jsonl"), "w") as f:
        for r in out:
            f.write(json.dumps(r) + "\n")
    scored = [r for r in out if r["status"] == "scored"]
    summ = {"n": len(out), "scored": len(scored),
            "typst_failed": sum(r["status"] == "typst-failed" for r in out),
            "latex_failed": sum(r["status"] == "latex-failed" for r in out)}
    for name in tols:
        p = sum(r[name]["pass"] for r in scored)
        reasons = {}
        for r in scored:
            for x in r[name]["reasons"]:
                reasons[x] = reasons.get(x, 0) + 1
        summ[name] = {"pass": p, "rate": p / len(scored) if scored else None, "fail_reasons": reasons}
    json.dump(summ, open(os.path.join(wd, "summary.json"), "w"), indent=1)
    print(json.dumps(summ, indent=1))


if __name__ == "__main__":
    main()
