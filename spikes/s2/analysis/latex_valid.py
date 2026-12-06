"""Does real LaTeX typeset the strings the Typst path rejects? (S2 failure triage)

Owner Tex-cache strings rendered in production (their .svg exists), so they are valid under
their own TexTemplate. Every other failing string is run through `latex` with Manim CE's
default template, as MathTex does (align*).
usage: latex_valid.py RUNDIR
"""
import json, os, subprocess, sys, tempfile, concurrent.futures as cf

R = sys.argv[1]
WORK = os.path.expanduser("~/.local/share/palladion-spikes/s2/latex-valid")
DOC = r"""\documentclass[preview]{standalone}
\usepackage[english]{babel}
\usepackage{amsmath}
\usepackage{amssymb}
\begin{document}
\begin{align*}
%s
\end{align*}
\end{document}
"""


def run(item):
    i, tex = item
    d = tempfile.mkdtemp(dir=WORK)
    open(os.path.join(d, "t.tex"), "w").write(DOC % tex)
    try:
        p = subprocess.run(["latex", "-interaction=nonstopmode", "-halt-on-error", "t.tex"], cwd=d,
                           capture_output=True, text=True, timeout=120)
        ok = p.returncode == 0
        err = "" if ok else (p.stdout[p.stdout.find("\n! "):][:160].strip() if "\n! " in p.stdout else "rc%d" % p.returncode)
    except subprocess.TimeoutExpired:
        ok, err = False, "timeout"
    subprocess.run(["rm", "-rf", d])
    return i, ok, err


def main():
    os.makedirs(WORK, exist_ok=True)
    meta = json.load(open(os.path.join(R, "meta.json")))
    texs = {json.loads(l)["id"]: json.loads(l)["tex"] for l in open(os.path.join(R, "in.jsonl"))}
    nat = {json.loads(l)["id"]: json.loads(l)["status"] for l in open(os.path.join(R, "native.jsonl"))}
    fails = [i for i in texs if nat[i] != "ok"]
    todo = [(i, texs[i]) for i in fails if "owner-cache" not in meta[i]["kinds"]]
    res = {i: {"latex_ok": True, "why": "rendered in production (owner Tex cache)"} for i in fails if "owner-cache" in meta[i]["kinds"]}
    with cf.ThreadPoolExecutor(max_workers=10) as ex:
        for i, ok, err in ex.map(run, todo):
            res[i] = {"latex_ok": ok, "why": err}
    json.dump(res, open(os.path.join(R, "latex_valid.json"), "w"), indent=0)
    print(len(fails), "failures;", sum(not v["latex_ok"] for v in res.values()), "also fail in LaTeX")


if __name__ == "__main__":
    main()
