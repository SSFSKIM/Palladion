"""S2 provenance check: 20 amsmath equations + correspondence cases + determinism."""
import json, os, random, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import morph

HERE = os.path.dirname(os.path.abspath(__file__))
BIN = os.path.join(HERE, "../typeset/target/release/s2")
DELIMS = set("()[]{}|‖⟨⟩⌈⌉⌊⌋") | {"⏞", "⏟", "⎛", "⎜", "⎝", "⎞", "⎟", "⎠", "⎡", "⎢", "⎣", "⎤", "⎥", "⎦", "⎧", "⎨", "⎩", "⎪", "⎫", "⎬", "⎭", "√", "∣"}

CASES = [
    ("x + x", "2x", {"x": "many"}),
    ("x + x", "2x", {}),
    ("a(b + c)", "ab + ac", {"a": "many"}),
    ("a + b + c", "c + b + a", {}),
    ("x^2 + x^2", "2x^2", {}),
    ("x^2 + y^2 + x^2", "2x^2 + y^2", {}),
    (r"\frac{a}{b} + \frac{c}{d}", r"\frac{ad + bc}{bd}", {"b": "many", "d": "many"}),
    (r"\sqrt{a^2 + b^2}", r"\sqrt{b^2 + a^2}", {}),
    (r"(a+b)^2", r"a^2 + 2ab + b^2", {"a": "many", "b": "many"}),
    (r"\sum_{i=1}^{n} i", r"\frac{n(n+1)}{2}", {}),
]


def main():
    out = {"equations": [], "cases": [], "determinism": {}}
    texs = [l.rstrip("\n") for l in open(os.path.join(HERE, "equations.txt")) if l.strip()]
    r1 = morph.prov(texs, BIN)
    r2 = morph.prov(texs, BIN)
    out["determinism"]["prov_two_processes_identical"] = json.dumps(r1, sort_keys=True) == json.dumps(r2, sort_keys=True)
    for rec in r1:
        items = rec["r"]["items"] or []
        b = rec["tex"].encode()
        synth = []
        for it in items:
            if it["k"] == "s" or (it["text"] and it["text"] in DELIMS):
                synth.append({"what": "shape" if it["k"] == "s" else it["text"],
                              "node": it["node"], "node_text": None if it["l0"] is None else b[it["l0"]:it["l1"]].decode()})
        out["equations"].append({
            "tex": rec["tex"], "ok": rec["r"]["ok"], "items": len(items),
            "unattributed": sum(1 for i in items if i["l0"] is None),
            "synthesized": synth})
    # correspondence cases, each checked for order- and hash-independence
    all_tex = sorted({t for c in CASES for t in c[:2]})
    recs = {r["tex"]: r for r in morph.prov(all_tex, BIN)}
    stable = True
    for s, d, keyed in CASES:
        base = morph.match(morph.Eq(recs[s]), morph.Eq(recs[d]), keyed)
        for trial in range(50):
            rs, rd = json.loads(json.dumps(recs[s])), json.loads(json.dumps(recs[d]))
            rng = random.Random(trial)
            rng.shuffle(rs["r"]["items"]); rng.shuffle(rd["r"]["items"]); rng.shuffle(rs["tree"]); rng.shuffle(rd["tree"])
            # tree parent indices are not used by the matcher; shuffling them tests order independence
            if morph.match(morph.Eq(rs), morph.Eq(rd), keyed) != base:
                stable = False
        out["cases"].append({"src": s, "dst": d, "keyed": keyed, "result": base})
    out["determinism"]["matcher_order_independent_50_shuffles"] = stable
    json.dump(out, sys.stdout, indent=1, ensure_ascii=False)


if __name__ == "__main__":
    main()
