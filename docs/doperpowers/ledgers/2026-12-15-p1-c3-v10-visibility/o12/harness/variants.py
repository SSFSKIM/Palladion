"""variants.py SRC_CASES.jsonl ID OUT.jsonl: one-removal variants of a case (each timeline op, each item of each play,
each member of each group, one at a time), ids ID~k; the case itself as ID~0. No SDK, no Manim."""
import copy, json, sys
src, cid, outp = sys.argv[1:4]
case = {json.loads(l)["id"]: json.loads(l) for l in open(src) if l.strip()}[cid]
out = [dict(copy.deepcopy(case), id=cid + "~0")]
def paths(c):
    for i, op in enumerate(c["timeline"]):
        yield ("op", i)
        if op["op"] == "play":
            for j, it in enumerate(op["items"]):
                if len(op["items"]) > 1:
                    yield ("item", i, j)
                if it.get("k") == "group" and len(it["members"]) > 1:
                    for m in range(len(it["members"])):
                        yield ("member", i, j, m)
for p in paths(case):
    c = copy.deepcopy(case)
    if p[0] == "op":
        if len(c["timeline"]) == 1:
            continue
        del c["timeline"][p[1]]
    elif p[0] == "item":
        del c["timeline"][p[1]]["items"][p[2]]
    else:
        del c["timeline"][p[1]]["items"][p[2]]["members"][p[3]]
    c["id"] = f"{cid}~{len(out)}"
    c["removed"] = list(p)
    out.append(c)
with open(outp, "w") as f:
    for c in out:
        f.write(json.dumps(c) + "\n")
print(len(out))
