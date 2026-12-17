"""Each always-redraw scene's own frame rate, from its video's render_commands.txt (M1 for V10, 2026-12-16): a shape
match on the recorded manim CLI calls, not a run. A scene's fps is that of the last `manim` call in the file that names
the scene (else the last call that names no scene), skipping still renders (`-s`): `--fps N` / `--frame_rate N` /
`-r`-free quality flags (`-ql` 15, `-qm` 30, `-qh` 60, `-qp` 60, `-qk` 60, `--quality l|m|h|p|k`); a call with none of
these renders at Manim's default, 60. A `config.frame_rate` set in the source overrides the CLI and is not read here.

    python3 own_fps.py RC_ROOT redraw-sets.json OUT.md     (redraw-sets.json: {"first": [key...], "fires": [key...]})"""
import collections as C
import json
import os
import re
import shlex
import sys

RC, SETS, OUT = sys.argv[1:4]
Q = {"l": 15, "m": 30, "h": 60, "p": 60, "k": 60}
sets = json.load(open(SETS))


def calls(video):
    p = os.path.join(RC, video, "render_commands.txt")
    if not os.path.exists(p):
        return None
    out = []
    for line in open(p, errors="replace"):
        for seg in re.split(r"&&|;|\|", line):
            m = re.search(r"(?:^|\s)manim(?:\s+render)?\s+(.*)$", seg.strip())
            if not m or "--version" in seg:
                continue
            try:
                toks = shlex.split(m.group(1), posix=True)
            except ValueError:
                toks = m.group(1).split()
            fps, still = None, False
            for i, t in enumerate(toks):
                if t in ("-s", "--save_last_frame") or re.fullmatch(r"-[a-z]*s[a-z]*", t) and not t.startswith("-q"):
                    still = True
                mq = re.fullmatch(r"-q([lmhpk])", t) or (t in ("-q", "--quality") and i + 1 < len(toks) and
                                                         re.fullmatch(r"([lmhpk])", toks[i + 1]))
                if mq and fps is None:
                    fps = Q[mq.group(1)]
                if t in ("--fps", "--frame_rate") and i + 1 < len(toks):
                    try:
                        fps = int(float(toks[i + 1]))
                    except ValueError:
                        pass
                mf = re.fullmatch(r"--(?:fps|frame_rate)=(\d+(?:\.\d+)?)", t)
                if mf:
                    fps = int(float(mf.group(1)))
            if not still:
                out.append((set(toks), fps if fps is not None else 60))
    return out


cache = {}
res = {}
for name, keys in sets.items():
    cnt = C.Counter()
    for key in keys:
        v, u, s = key.split("|")
        if v not in cache:
            cache[v] = calls(v)
        cs = cache[v]
        if cs is None:
            cnt["no render_commands.txt"] += 1
            continue
        named = [f for toks, f in cs if s in toks]
        bare = [f for toks, f in cs if not any(re.fullmatch(r"S\d+\w*|[A-Z]\w*Scene\w*", t) for t in toks)]
        f = named[-1] if named else bare[-1] if bare else None
        cnt["no full-render call" if f is None else f if f in (15, 30, 60) else "other"] += 1
    res[name] = cnt
L = ["# Own fps of the always-redraw scenes (a shape match on render_commands.txt)", ""]
for name, cnt in res.items():
    n = sum(cnt.values())
    L.append(f"- {name} ({n} scenes): " + ", ".join(f"{k}: {v} ({100 * v / n:.0f}%)" for k, v in
                                                    sorted(cnt.items(), key=lambda kv: str(kv[0]))))
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
