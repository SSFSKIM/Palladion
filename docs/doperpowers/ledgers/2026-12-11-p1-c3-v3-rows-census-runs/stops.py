"""Changed stop texts, head census against base census, by class.
Normalisation: checkout paths (/home/.../c1/c3-v3-<tree>/ -> <T>/), pytest tmp dirs -> <tmp>,
object addresses (` at 0x...`) removed, line numbers (`:<digits>`) removed, <ownN>/<genN> -> <own>/<gen>.
A record's stop is its `stop`, else its `model_error`. Pairs are matched by test id and order."""
import json, collections, re, sys
def load(p):
    by = collections.defaultdict(list)
    for l in open(p):
        r = json.loads(l); by[r["test"]].append(r)
    return by
st = lambda r: r.get("stop", r.get("model_error"))
def norm(s):
    s = s or ""
    s = re.sub(r"/home/[^/]+/c1/c3-v3-[a-z0-9-]+/", "<T>/", s)
    s = re.sub(r"/tmp/pytest-of-[^/]+/pytest-\d+/[^ :)]*", "<tmp>", s)
    s = re.sub(r" at 0x[0-9a-f]+", "", s)
    s = re.sub(r":\d+", "", s)
    s = re.sub(r"<(own|gen)\d+>", r"<\1>", s)
    return s
def cls(s):
    for pat, name in ((r"^(\w+) is not a class the model plays", r"\1 is not a class the model plays"),
                      (r"^(\w+) is played here as the model's (\w+)", r"\1 is played here as the model's \2"),
                      (r"^two edits with no proven order", "two edits with no proven order"),
                      (r"^on one frame the model takes a begin before an end", "on one frame the model takes a begin before an end"),
                      (r"^the model stops: an Add of no length between plays adds a Group", "the model stops: an Add of no length between plays adds a Group"),
                      (r"^(\w+) makes a layout call", r"\1 makes a layout call"),
                      (r"^NotImplementedError: .*z_index is an expression", "the provisional z_index refusal (an expression z_index)")):
        m = re.match(pat, s)
        if m: return m.expand(name)
    return s[:100]
h, b = load(sys.argv[1]), load(sys.argv[2])
c = collections.Counter(); decided = 0
for t in set(h) & set(b):
    for x, y in zip(b[t], h[t]):
        if st(y) is None: continue
        if norm(st(x)) != norm(st(y)):
            c[cls(norm(st(y)))] += 1
for k, n in sorted(c.items(), key=lambda kv: (-kv[1], kv[0])): print(f"{n}\t{k}")
print(f"SUM\t{sum(c.values())}")
