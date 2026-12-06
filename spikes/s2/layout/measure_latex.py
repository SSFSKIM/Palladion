"""Typeset math strings with LuaLaTeX + unicode-math (New Computer Modern Math, 10pt,
display style) and record box size and per-term glyph/rule boxes (S2 layout reference).

Input JSONL: {"id", "tex", "terms": [[l0, l1], ...]}  (LaTeX byte ranges of top-level terms)
Output JSONL: {"id", "ok", "error"?, "width", "height", "depth", "items": [...]}
"""
import json, os, subprocess, sys, tempfile, concurrent.futures as cf

HERE = os.path.dirname(os.path.abspath(__file__))
LUA = os.path.join(HERE, "measure.lua")
WORK = os.path.expanduser("~/.local/share/palladion-spikes/s2/latex-work")

PREAMBLE = r"""\documentclass{article}
\usepackage[english]{babel}
\usepackage{amsmath}
\usepackage{amssymb}
\usepackage{unicode-math}
\setmainfont{NewCM10-Regular.otf}
\setmathfont{NewCMMath-Regular.otf}
\newattribute\termattr
\directlua{dofile("%s")}
\begin{document}
""" % LUA

NO_ATTR_BEFORE = (r"\limits", r"\nolimits")


def instrument(tex: str, terms):
    b = tex.encode("utf-8")
    out, pos = [], 0
    for k, (l0, l1) in enumerate(terms):
        out.append(b[pos:l0])
        seg = b[l0:l1]
        if not any(seg.startswith(x.encode()) for x in NO_ATTR_BEFORE):
            out.append((r"\termattr=%d " % k).encode())
        out.append(seg)
        pos = l1
    out.append(b[pos:])
    return b"".join(out).decode("utf-8")


def is_multiline(tex: str) -> bool:
    return "\\\\" in tex or "&" in tex.replace(r"\&", "")


def run_one(req):
    body = instrument(req["tex"], req["terms"])
    if is_multiline(req["tex"]):
        body = r"\begin{aligned}[t]" + body + r"\end{aligned}"
    d = tempfile.mkdtemp(dir=WORK)
    outp = os.path.join(d, "m.json"); outrel = "m.json"
    doc = PREAMBLE + "\\setbox0=\\hbox{$\\displaystyle " + body + "$}\n" \
        + "\\directlua{s2_measure(0, \"%s\")}\n\\end{document}\n" % outrel
    with open(os.path.join(d, "m.tex"), "w") as f:
        f.write(doc)
    try:
        p = subprocess.run(["lualatex", "-halt-on-error", "-interaction=nonstopmode", "m.tex"],
                           cwd=d, capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        return {"id": req["id"], "ok": False, "error": "timeout"}
    if p.returncode != 0 or not os.path.exists(outp):
        log = p.stdout
        i = log.find("\n! ")
        return {"id": req["id"], "ok": False, "error": log[i:i + 300].strip() if i >= 0 else "rc=%d" % p.returncode}
    with open(outp) as f:
        m = json.load(f)
    m.update({"id": req["id"], "ok": True, "multiline": is_multiline(req["tex"])})
    subprocess.run(["rm", "-rf", d])
    return m


def main():
    os.makedirs(WORK, exist_ok=True)
    reqs = [json.loads(l) for l in open(sys.argv[1])]
    with cf.ThreadPoolExecutor(max_workers=int(os.environ.get("J", "8"))) as ex, open(sys.argv[2], "w") as out:
        for r in ex.map(run_one, reqs):
            out.write(json.dumps(r) + "\n")


if __name__ == "__main__":
    main()
