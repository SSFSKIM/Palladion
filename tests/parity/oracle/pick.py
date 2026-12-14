"""One row per (row, message) key from a rows file: the first case (lowest seed) of each. A differing row's key is
its comparator key; a failure's adds its message's signature (an engine rejection's diagnostic code; else the
exception type and its first line with quoted names, numbers and sites masked)."""
import json, re, sys

def sig(r):
    if r["row"] != "failure":
        return r["key"]
    msg = (r.get("msg") or "").strip()
    if r.get("type") == "engine rejection":
        m = re.search(r'"code"\s*:\s*"([A-Z_]+)"', msg)
        return f"{r['key']} | {m.group(1) if m else msg[:80]}"
    line = msg.splitlines()[-1] if r.get("phase") == "harness" else (msg.splitlines() or [""])[0]
    line = re.sub(r"\S*/\S*\.py:\d+:?\s*", "", line)
    line = re.sub(r"'[^']*'", "'_'", line)
    line = re.sub(r'"[^"]*"', '"_"', line)
    line = re.sub(r"<[^>]*>:\d+|\d+(\.\d+)?", "N", line)
    return f"{r['key']} | {line[:140]}"

rows = [json.loads(l) for l in open(sys.argv[1])]
rows.sort(key=lambda r: int(r["id"].split("-")[1]))
seen, out = {}, []
for r in rows:
    if r["row"] not in ("differs", "failure"):
        continue
    k = sig(r)
    seen[k] = seen.get(k, 0) + 1
    if seen[k] == 1:
        out.append({**r, "pick_key": k})
with open(sys.argv[2], "w") as f:
    for r in out:
        f.write(json.dumps(r) + "\n")
json.dump({k: n for k, n in sorted(seen.items(), key=lambda x: -x[1])}, open(sys.argv[3], "w"), indent=1)
print(len(out), "keys")
