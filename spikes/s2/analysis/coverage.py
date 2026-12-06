"""Coverage tables from the watchdog runs (S2). usage: coverage.py RUNDIR"""
import json, os, re, sys, collections

R = sys.argv[1]
meta = json.load(open(os.path.join(R, "meta.json")))
texs = {json.loads(l)["id"]: json.loads(l)["tex"] for l in open(os.path.join(R, "in.jsonl"))}


def load(name):
    return {json.loads(l)["id"]: json.loads(l) for l in open(os.path.join(R, name + ".jsonl"))}


def classify(rec, tex):
    st = rec["status"]
    if st == "ok":
        return "ok"
    if st in ("hang", "crash", "panic"):
        return st
    e = (rec.get("r") or {}).get("error") or ""
    if st == "convert_error":
        m = re.match(r"error: unknown command: (\\\S+)", e)
        if m:
            return "convert: unknown command"
        if "unknown environment" in e:
            return "convert: unknown environment"
        if "error unexpected" in e:
            return "convert: unbalanced/unexpected token"
        return "convert: other"
    # compile errors
    if "unknown variable" in e:
        return "compile: unknown variable (spec alias not in scope)"
    if "unclosed delimiter" in e or "unexpected" in e:
        return "compile: Typst syntax from emitted code"
    if "missing argument" in e or "unexpected argument" in e:
        return "compile: argument arity"
    if "panicked with" in e:
        return "compile: mitex-scope handler panic"
    if "dictionary does not contain key" in e:
        return "compile: unsupported option value"
    return "compile: other"


SUBSETS = {
    "all": lambda m: True,
    "public": lambda m: any(k.startswith("public") for k in m["kinds"]),
    "public-ce": lambda m: "public-ce" in m["kinds"],
    "public-ce-human": lambda m: "public-ce" in m["kinds"] and not m["ai_only"],
    "public-gl": lambda m: "public-gl" in m["kinds"],
    "owner": lambda m: any(k.startswith("owner") for k in m["kinds"]),
    "owner-cache": lambda m: "owner-cache" in m["kinds"],
    "owner-std-preamble": lambda m: any(k.startswith("owner") for k in m["kinds"]) and not m["pkgs"] and not m["text_ce"],
}


def table(run):
    out = {}
    for name, pred in SUBSETS.items():
        ids = [i for i in texs if pred(meta[i])]
        cls = collections.Counter(classify(run[i], texs[i]) for i in ids)
        occ_ok = sum(meta[i]["occ"] for i in ids if run[i]["status"] == "ok")
        occ = sum(meta[i]["occ"] for i in ids)
        out[name] = {"distinct": len(ids), "ok": cls["ok"], "rate": cls["ok"] / len(ids) if ids else None,
                     "occurrence_weighted_rate": occ_ok / occ if occ else None,
                     "classes": dict(cls.most_common())}
    return out


def top_errors(run, pred, k=40):
    c = collections.Counter()
    ex = {}
    for i in texs:
        if not pred(meta[i]) or run[i]["status"] == "ok":
            continue
        e = (run[i].get("r") or {}).get("error") or run[i]["status"]
        e = re.sub(r"\s+", " ", e)[:90]
        c[e] += 1
        ex.setdefault(e, texs[i][:80])
    return [(n, e, ex[e]) for e, n in c.most_common(k)]


if __name__ == "__main__":
    nat, sto = load("native"), load("stock")
    res = {"native": table(nat), "stock": table(sto)}
    # layout neutrality of the provenance emitter: compare frame sizes where both compile
    diffs = []
    for i in texs:
        a, b = nat[i].get("r"), sto[i].get("r")
        if nat[i]["status"] == "ok" and sto[i]["status"] == "ok":
            diffs.append(max(abs(a["width"] - b["width"]), abs(a["height"] - b["height"])))
    res["native_vs_stock"] = {"both_ok": len(diffs), "identical_size": sum(d < 1e-6 for d in diffs),
                              "max_diff_pt": max(diffs), "over_0.1pt": sum(d > 0.1 for d in diffs)}
    res["only_native_ok"] = sum(nat[i]["status"] == "ok" and sto[i]["status"] != "ok" for i in texs)
    res["only_stock_ok"] = sum(sto[i]["status"] == "ok" and nat[i]["status"] != "ok" for i in texs)
    # provenance completeness on the corpus (native emitter)
    okn = [i for i in texs if nat[i]["status"] == "ok"]
    res["provenance"] = {"ok": len(okn), "fully_attributed": sum(nat[i]["r"]["n_unprov"] == 0 for i in okn),
                         "items": sum(nat[i]["r"]["n_items"] for i in okn),
                         "unattributed_items": sum(nat[i]["r"]["n_unprov"] for i in okn)}
    res["warnings"] = sum(1 for i in okn if nat[i]["r"]["warnings"])
    json.dump(res, open(os.path.join(R, "coverage.json"), "w"), indent=1)
    print(json.dumps(res, indent=1))
    print("\nTOP native failures (all):")
    for row in top_errors(nat, lambda m: True):
        print(row)
