"""tools/when.py [scene...]: when each sentence and each noise begins on the real voice, and the rests between them.
Reads the storyboards (./check.sh writes them) and the bought takes."""
import json, os, re, sys, glob
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
F = 705600000
NAMES = dict(slice="slice_")
clean = lambda w: re.sub(r"\W", "", w).lower()

def times(scene):
    text = open(f"out/film.{scene}.storyboard.md").read()
    rows = [[c.strip() for c in l.split("|")[1:-1]] for l in text.split("## Actions")[1].split("\n") if re.match(r"\| \d", l)]
    noises = [(int(r[0])/60, r[5].split(".wav")[0]) for r in rows if r[3] == "sound"]
    locks = {os.path.basename(f)[:-5]: json.load(open(f)) for f in glob.glob(f"film.{scene}.lock/assets/*.json")}
    src = open("film.py").read()
    body = src[src.index(f"def {NAMES.get(scene, scene)}():"):]; body = body[:body.index("\n    return s")]
    order = [n for n in re.findall(r's\.narrate\("([\w-]+)"', body) if n in locks]
    if scene == "sides": order = ["box", "bottom", "top", "left", "ask-you", "right", "sentence"]
    said = [(float(m)*60 + float(s), float(d), w.split()) for m, s, d, w in re.findall(r"^\| \d+ \| \d+ \| (\d+):([\d.]+) \| ([\d.]+) s \| ([^|]*) \|", text, re.M)]
    stream = [(t - d, t, w) for t, d, ws in said for w in ws]
    out, k = [], 0
    for n in order:
        W = [(w["w"], w["t0"]/F, w["t1"]/F) for w in locks[n]["speech"]["words"]]
        lo, hi = -1e9, 1e9
        for (a, b, w), (v, t0, _) in zip(stream[k:], W):
            assert clean(w) == clean(v), (scene, n, w, v)
            lo, hi = max(lo, a - t0 - .06), min(hi, b - t0 + .06)
        k += len(W)
        votes = []
        for r in rows:
            q = re.search(r'"([^"]+)"', r[6])
            if q: votes += [(int(r[0])/60 - t0, 3) for v, t0, _ in W if clean(v) == clean(q.group(1))]
            q = re.match(r"([\d.]+) s after the start of the narration|(the start of the narration)", r[7])
            if q: votes.append((int(r[0])/60 - float(q.group(1) or 0), 1))
        votes = [(v, w) for v, w in votes if lo <= v <= hi]
        s = max(votes, key=lambda v: sum(w for u, w in votes if abs(u - v[0]) < .06))[0] if votes else (lo + hi)/2
        out.append((n, max(s, 0.), W, locks[n]["blob"][7:]))
    return out, noises, int(re.search(r"(\d+) frames", text).group(1))/60

if __name__ == "__main__":
    for scene in sys.argv[1:] or "hands slice stacks cone sides pour another".split():
        takes, noises, long = times(scene)
        end = 0
        print(f"== {scene} {long:.1f} s")
        for n, s, W, _ in takes:
            print(f"   {n:12} {s:6.2f} to {s + W[-1][2]:6.2f}   rest before {s + W[0][1] - end:5.2f}")
            end = s + W[-1][2]
        print(f"   end {long:.2f}   rest after {long - end:.2f};  noises", " ".join(f"{n}@{t:.2f}" for t, n in noises))
