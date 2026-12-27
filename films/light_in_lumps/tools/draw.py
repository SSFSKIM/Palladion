"""python3 tools/draw.py <sheet.txt> [name ...]: makes the drawings of a sheet, several at once.
A sheet is blocks "## name | ref ref | keep" and then the words; `keep` names a prompt file that is added. A drawing that exists is not made again."""
import sys, re, pathlib, subprocess, concurrent.futures as F
D = pathlib.Path(__file__).resolve().parents[1]
text = pathlib.Path(sys.argv[1]).read_text(); only = set(sys.argv[2:])
jobs = []
for b in re.split(r"^## ", text, flags=re.M)[1:]:
    head, words = b.split("\n", 1)
    name, refs, keep = [x.strip() for x in (head + "||").split("|")[:3]]
    if (only and name not in only) or (D/"pictures"/f"{name}.png").exists(): continue
    opts = [w for w in refs.split() if w.startswith("--")]; refs = [r for r in refs.split() if not r.startswith("--")]
    words = words.strip() + ("\n\n" + (D/"prompts"/f"{keep}.txt").read_text() if keep else "")
    jobs.append((name, refs, [x for o in opts for x in o.split("=")], words))
done = {}
def make(job):
    name, refs, opts, words = job
    for r in refs:                       # wait for a drawing this one is made from
        if r in futures and r != name: futures[r].result()
    c = ["../picture", name, words] + (["--ref"] + [f"pictures/{r}.png" for r in refs] if refs else []) + opts
    for k in range(3):
        p = subprocess.run(c, cwd=D, capture_output=True, text=True)
        if p.returncode == 0: break
    print((p.stdout + p.stderr[-300:]).strip(), flush=True)
futures = {}
with F.ThreadPoolExecutor(10) as ex:
    for j in jobs: futures[j[0]] = ex.submit(make, j)
