"""Classify glyphs/marks without provenance on the corpus (S2). usage: unattributed.py RUNDIR MODE"""
import json, os, subprocess, sys, collections
R, mode = sys.argv[1], sys.argv[2]
HERE = os.path.dirname(os.path.abspath(__file__))
rows = {json.loads(l)["id"]: json.loads(l) for l in open(os.path.join(R, mode + ".jsonl"))}
texs = {json.loads(l)["id"]: json.loads(l)["tex"] for l in open(os.path.join(R, "in.jsonl"))}
bad = [i for i, r in rows.items() if r["status"] == "ok" and r["r"]["n_unprov"] > 0]
inp = os.path.join(R, f"unprov-{mode}-in.jsonl")
with open(inp, "w") as f:
    for i in bad:
        f.write(json.dumps({"id": i, "tex": texs[i]}) + "\n")
out = os.path.join(R, f"unprov-{mode}.jsonl")
flags = ["--native", "--items"] + (["--ext"] if mode == "ext" else [])
subprocess.run([sys.executable, os.path.join(HERE, "../harness/supervise.py"), inp, out] + flags, check=True, stdout=subprocess.DEVNULL)
by_file, by_text, by_cmd = collections.Counter(), collections.Counter(), collections.Counter()
import re
for l in open(out):
    r = json.loads(l)
    if r["status"] != "ok":
        continue
    t = texs[r["id"]]
    for it in r["r"]["items"]:
        if it["l0"] is None:
            by_file[it["span_file"]] += 1
            by_text[(it["k"], it["text"])] += 1
    for c in set(re.findall(r"\\[A-Za-z]+", t)):
        by_cmd[c] += 1
print("strings", len(bad))
print("by span target", by_file.most_common())
print("by glyph", by_text.most_common(25))
print("commands in affected strings", by_cmd.most_common(25))
