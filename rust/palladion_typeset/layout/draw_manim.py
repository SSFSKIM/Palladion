"""S2's second-registration population and C1 FD15's holdout draw (K3.b).

usage: draw_manim.py check        rebuild the population; check it against S2's count and draw
       draw_manim.py holdout      draw FD15's holdout into a private file; print its identity
       draw_manim.py holdout-k3d  draw K3.d's fresh holdout the same way; print its identity
       draw_manim.py holdout-k3e  draw K3.e's 1,000-string holdout the same way; print its identity

The population is S2's (findings 3.3): the owner's Tex-cache pairs whose .svg exists and
whose body is a MathTex (align*) body, the string being that body with dvisvgm's raw group
specials removed; the distinct strings (whitespace trimmed and collapsed) that compiled
through S2's provenance emitter in S2's coverage run; each represented by the
lexicographically smallest .tex path holding it; sorted by the SHA-256 of its UTF-8 bytes.
S2's 229-video snapshot (section 2) enters through the compile statuses, which exist only
for strings its harvest read (those videos and the public corpus); the pairs are every
video folder's, as S2's compare_svg.py globbed them on 2026-12-06 (255 folders hold a Tex
cache, all of them on disk before S2's draw). That is the population S2 drew from: it has
S2's 16,593 strings and reproduces S2's 200 exactly, rep paths and substring ranges
included. Restricting the pairs to the 229 folders as well gives 16,419 strings and does
not reproduce S2's draw, so it is reported beside, never drawn from. S2's own draw was
random.Random(20261207).sample(population, 200); `holdout` refuses to draw unless both
reproduce.

FD15's holdout: seed 20261209, the same population and procedure, excluding the 200 strings
S2 drew: random.Random(20261209).sample([p for p in population if p not drawn], 200). It is
drawn once, into a file that is never overwritten, and its identity is printed: the size of
the population it was drawn from, and the SHA-256 of its 200 strings sorted and joined by
newlines (both safe to commit; the strings are not).

K3.d's holdout (M4 of the K3 execution file): seed 20261210, the same population and
procedure, excluding S2's 200 and FD15's 200. FD15's draw is not read: it is redrawn by the
same code and must match the identity committed before it was scored (3cdda42); the new
draw is then random.Random(20261210).sample of the pool without both, written once and
identified the same way.

K3.e's holdout (M5; FD15's third holdout): seed 20261211, 1,000 strings, the same population
and procedure, excluding the 600 already drawn. Neither earlier holdout is read: both are
redrawn by the same code and must match the identities committed before they were scored
(FD15's above; K3.d's in M4 of the K3 execution file); the new draw is then
random.Random(20261211).sample(pool, 1000), written once and identified the same way.

Everything read is the owner's material, read where it lies; nothing is written but the
drawn sample, under ~/.local/share/palladion-k3/. Without the owner's data the command says
so on stderr and exits with SKIPPED (77).
"""
import glob
import hashlib
import json
import os
import random
import re
import sys

S2_SEED, HOLDOUT_SEED, K3D_SEED, K3E_SEED, N, K3E_N = 20261207, 20261209, 20261210, 20261211, 200, 1000
# FD15's holdout, as committed before it was scored (K3 execution file, M3; 3cdda42)
HOLDOUT_IDENTITY = "cd102fcfe02515e5c18adb34811db0bcd4c64fd14314533b1a0e20bced5cfaa4"
# K3.d's holdout, as committed before it was scored (K3 execution file, M4)
K3D_IDENTITY = "03317b242a44807647a8a1697d3e173ee03ff271163cd341d3455f69ca71e213"
S2_POPULATION = 16593  # S2 findings 3.3
SKIPPED = 77

HOME = os.path.expanduser("~")
REF = os.path.join(HOME, ".local/share/palladion-manim-ref")
S2 = os.path.join(HOME, ".local/share/palladion-spikes/s2")
COVERAGE = os.path.join(S2, "runs/coverage")  # in.jsonl, native.jsonl: S2's compile statuses
SNAPSHOT = os.path.join(S2, "corpus/owner-summary.json")  # per_video: the 229 videos
S2_SAMPLE = os.path.join(S2, "runs/svgref-ext-texparams/sample.json")  # S2's drawn 200
HOLDOUT = os.path.join(HOME, ".local/share/palladion-k3/holdout-20261209/sample.json")
K3D_HOLDOUT = os.path.join(HOME, ".local/share/palladion-k3/holdout-20261210/sample.json")
K3E_HOLDOUT = os.path.join(HOME, ".local/share/palladion-k3/holdout-20261211/sample.json")

SPECIAL = re.compile(r"\\special\{dvisvgm:raw\s*(<g id='([^']*)'>|</g>)\}")


def norm(s):
    return re.sub(r"\s+", " ", s.strip())


def parse_tex(path):
    """(string, [(group id, byte start, byte end)], preamble packages) of a MathTex cache
    file, or None when its body is not align*."""
    src = open(path, encoding="utf-8", errors="replace").read()
    m = re.search(r"\\begin\{align\*\}(.*?)\\end\{align\*\}", src, re.S)
    if not m:
        return None
    body = m.group(1).strip("\n")
    out, groups, pos, stack = [], [], 0, []
    for sm in SPECIAL.finditer(body):
        out.append(body[pos:sm.start()])
        cur = len("".join(out).encode())
        if sm.group(2):
            stack.append((sm.group(2), cur))
        elif stack:
            gid, st = stack.pop()
            groups.append((gid, st, cur))
        pos = sm.end()
    out.append(body[pos:])
    pre = re.findall(r"\\usepackage(?:\[[^\]]*\])?\{([^}]*)\}", src[:m.start()])
    return "".join(out), groups, pre


def compiled(coverage):
    """The normalised strings S2's provenance emitter compiled in its coverage run."""
    with open(os.path.join(coverage, "in.jsonl")) as f:
        texs = {r["id"]: r["tex"] for r in map(json.loads, f)}
    with open(os.path.join(coverage, "native.jsonl")) as f:
        status = {r["id"]: r["status"] for r in map(json.loads, f)}
    return {norm(t) for i, t in texs.items() if status[i] == "ok"}


def population(ref, ok, videos=None):
    """S2's population over the video folders of `ref` (all of them, or `videos`), sorted
    by SHA-256."""
    by = {}
    for tex in glob.glob(os.path.join(glob.escape(ref), "*/source/media/Tex/*.tex")):
        if videos is not None and os.path.relpath(tex, ref).split(os.sep)[0] not in videos:
            continue
        real = os.path.realpath(tex)
        if not os.path.exists(real[:-4] + ".svg"):
            continue
        p = parse_tex(real)
        if not p or not p[0].strip():
            continue
        by.setdefault(norm(p[0]), set()).add(os.path.abspath(tex))
    pop = []
    for key, paths in by.items():
        if key in ok:
            rep = sorted(paths)[0]
            s, groups, pre = parse_tex(os.path.realpath(rep))
            pop.append({"tex": s, "rep": rep, "groups": groups, "pre": pre})
    pop.sort(key=lambda r: hashlib.sha256(r["tex"].encode("utf-8")).hexdigest())
    return pop


def draw(pop, seed, exclude=(), n=N):
    """random.Random(seed).sample of `pop` without the strings of `exclude`, in order."""
    gone = {r["tex"] for r in exclude}
    pool = [r for r in pop if r["tex"] not in gone]
    return random.Random(seed).sample(pool, min(n, len(pool)))


def identity(sample):
    """SHA-256 of the drawn strings, sorted and joined by newlines."""
    return hashlib.sha256("\n".join(sorted(r["tex"] for r in sample)).encode("utf-8")).hexdigest()


def same_draw(a, b):
    key = lambda r: (r["tex"], r["rep"], [list(g) for g in r["groups"]], list(r["pre"]))
    return [key(r) for r in a] == [key(r) for r in b]


def owner_data():
    need = [REF, os.path.join(COVERAGE, "in.jsonl"), os.path.join(COVERAGE, "native.jsonl"), SNAPSHOT, S2_SAMPLE]
    missing = [p for p in need if not os.path.exists(p)]
    if missing:
        print("SKIPPED: the owner's data is not on this machine (missing: "
              + ", ".join(os.path.relpath(p, HOME) for p in missing) + ")", file=sys.stderr)
        raise SystemExit(SKIPPED)
    with open(SNAPSHOT) as f:
        videos = set(json.load(f)["per_video"])
    with open(S2_SAMPLE) as f:
        s2 = json.load(f)
    ok = compiled(COVERAGE)
    return population(REF, ok), len(population(REF, ok, videos)), s2


def check(pop, snapshot_only, s2):
    """S2's count and S2's own draw, rebuilt from the population."""
    again = draw(pop, S2_SEED)
    return {"population": len(pop), "pairs_of_the_229_videos_only": snapshot_only, "s2_population": s2["population"],
            "s2_count_matches": len(pop) == s2["population"] == S2_POPULATION,
            "s2_draw_reproduced": same_draw(again, s2["sample"]),
            "s2_sample_identity": identity(s2["sample"])}


def write_once(path, text):
    os.makedirs(os.path.dirname(path), mode=0o700, exist_ok=True)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(text)


def k3d_holdout(pop, s2_sample):
    """K3.d's draw: FD15's holdout redrawn and checked against its committed identity, then
    seed 20261210 over the pool without S2's 200 and FD15's 200. (draw, pool size)."""
    first = draw(pop, HOLDOUT_SEED, exclude=s2_sample)
    if identity(first) != HOLDOUT_IDENTITY:
        raise SystemExit("FD15's holdout does not redraw to its committed identity; no draw")
    gone = list(s2_sample) + first
    return draw(pop, K3D_SEED, exclude=gone), len(pop) - len({r["tex"] for r in gone})


def k3e_holdout(pop, s2_sample):
    """K3.e's draw: FD15's and K3.d's holdouts redrawn and checked against their committed
    identities, then seed 20261211 over the pool without the 600. (draw, pool size, the 600)."""
    first = draw(pop, HOLDOUT_SEED, exclude=s2_sample)
    if identity(first) != HOLDOUT_IDENTITY:
        raise SystemExit("FD15's holdout does not redraw to its committed identity; no draw")
    second = draw(pop, K3D_SEED, exclude=list(s2_sample) + first)
    if identity(second) != K3D_IDENTITY:
        raise SystemExit("K3.d's holdout does not redraw to its committed identity; no draw")
    gone = {r["tex"] for r in list(s2_sample) + first + second}
    return draw(pop, K3E_SEED, exclude=[{"tex": t} for t in gone], n=K3E_N), len(pop) - len(gone), gone


def main(argv):
    if argv not in (["check"], ["holdout"], ["holdout-k3d"], ["holdout-k3e"]):
        raise SystemExit(__doc__)
    pop, snapshot_only, s2 = owner_data()
    c = check(pop, snapshot_only, s2)
    if argv == ["holdout-k3e"]:
        if not (c["s2_count_matches"] and c["s2_draw_reproduced"]):
            raise SystemExit("the population does not reproduce S2's; no draw: " + json.dumps(c))
        if os.path.exists(K3E_HOLDOUT):
            raise SystemExit(f"the holdout is drawn once and already exists: {os.path.relpath(K3E_HOLDOUT, HOME)}")
        hold, pool, gone = k3e_holdout(pop, s2["sample"])
        write_once(K3E_HOLDOUT, json.dumps({"population": len(pop), "pool": pool, "seed": K3E_SEED, "sample": hold}))
        c = {"seed": K3E_SEED, "population": len(pop), "pool": pool, "n": len(hold),
             "holdout_identity": identity(hold), "fd15_holdout_identity_checked": HOLDOUT_IDENTITY,
             "k3d_holdout_identity_checked": K3D_IDENTITY, "excluded": len(gone),
             "overlap_with_the_excluded": len({r["tex"] for r in hold} & gone)}
        print(f"sample: ~/{os.path.relpath(K3E_HOLDOUT, HOME)}", file=sys.stderr)
    if argv == ["holdout-k3d"]:
        if not (c["s2_count_matches"] and c["s2_draw_reproduced"]):
            raise SystemExit("the population does not reproduce S2's; no draw: " + json.dumps(c))
        if os.path.exists(K3D_HOLDOUT):
            raise SystemExit(f"the holdout is drawn once and already exists: {os.path.relpath(K3D_HOLDOUT, HOME)}")
        hold, pool = k3d_holdout(pop, s2["sample"])
        write_once(K3D_HOLDOUT, json.dumps({"population": len(pop), "pool": pool, "seed": K3D_SEED, "sample": hold}))
        first = {r["tex"] for r in draw(pop, HOLDOUT_SEED, exclude=s2["sample"])}
        c = {"seed": K3D_SEED, "population": len(pop), "pool": pool, "n": len(hold),
             "holdout_identity": identity(hold), "fd15_holdout_identity_checked": HOLDOUT_IDENTITY,
             "s2_overlap": len({r["tex"] for r in hold} & {r["tex"] for r in s2["sample"]}),
             "fd15_overlap": len({r["tex"] for r in hold} & first)}
        print(f"sample: ~/{os.path.relpath(K3D_HOLDOUT, HOME)}", file=sys.stderr)
    if argv == ["holdout"]:
        if not (c["s2_count_matches"] and c["s2_draw_reproduced"]):
            raise SystemExit("the population does not reproduce S2's; no draw: " + json.dumps(c))
        if os.path.exists(HOLDOUT):
            raise SystemExit(f"the holdout is drawn once and already exists: {os.path.relpath(HOLDOUT, HOME)}")
        hold = draw(pop, HOLDOUT_SEED, exclude=s2["sample"])
        pool = len(pop) - len({r["tex"] for r in s2["sample"]})
        write_once(HOLDOUT, json.dumps({"population": len(pop), "pool": pool, "seed": HOLDOUT_SEED, "sample": hold}))
        c = {"seed": HOLDOUT_SEED, "population": len(pop), "pool": pool, "n": len(hold),
             "holdout_identity": identity(hold), "s2_overlap": len({r["tex"] for r in hold} & {r["tex"] for r in s2["sample"]})}
        print(f"sample: ~/{os.path.relpath(HOLDOUT, HOME)}", file=sys.stderr)
    print(json.dumps(c, indent=1))


if __name__ == "__main__":
    main(sys.argv[1:])
