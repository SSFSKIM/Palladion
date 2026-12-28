"""An eye on every strip: a vision model counts limbs and says whether a frame is wrong. ask.py <strips dir> <model> <out.json> set ..."""
import sys, os, json, base64, pathlib, urllib.request, concurrent.futures as C
root, model, out, *sets = sys.argv[1:]; key = (pathlib.Path.home() / ".config/claude-secrets/OPENROUTER_API_KEY").read_text().strip()
SAY = """Eight moments of a painted animation, A to H, in order. A and H are drawings by the artist and are right as they are, whatever they show. B to G were made by a program and are to go smoothly from A to H. Some have faults.
First count in each of A to H, for each person: arms, hands, legs, feet that can be seen. Then look in B to G for: a limb or a hand too many or missing that A and H do not explain by something hiding it; anything doubled, half transparent, cut off or in pieces; a thing that has turned into something else; a limb in a place no body could have it. Soft brushwork, slight blur and small changes of folds are no faults.
Answer with JSON alone: {"counts": {"A": "...", ..., "H": "..."}, "wrong": true or false, "where": "the letters", "what": "in a few words"}"""
def ask(p):
    body = dict(model=model, max_tokens=1500, messages=[dict(role="user", content=[dict(type="text", text=SAY), dict(type="image_url", image_url=dict(url="data:image/jpeg;base64," + base64.b64encode(open(p, "rb").read()).decode()))])], usage=dict(include=True))
    for _ in range(3):
        try:
            d = json.load(urllib.request.urlopen(urllib.request.Request("https://openrouter.ai/api/v1/chat/completions", json.dumps(body).encode(), {"Authorization": "Bearer " + key, "Content-Type": "application/json"}), timeout=180)); t = d["choices"][0]["message"]["content"]; r = json.loads(t[t.index("{"):t.rindex("}") + 1]); r["cost"] = (d.get("usage") or {}).get("cost", 0); return r
        except Exception as e: last = str(e)
    return dict(wrong=None, what=last[:200], cost=0)
P = [f"{root}/{s}/{f}" for s in sets for f in sorted(os.listdir(f"{root}/{s}"))]
with C.ThreadPoolExecutor(8) as ex: R = dict(zip(P, ex.map(ask, P)))
json.dump(R, open(out, "w"), indent=1); print("cost", round(sum(r.get("cost") or 0 for r in R.values()), 3))
for p, r in R.items(): print("/".join(p.split("/")[-2:])[:-4].ljust(42), "WRONG" if r["wrong"] else "ok   " if r["wrong"] is False else "?", r.get("where", ""), "|", str(r.get("what", ""))[:110])
