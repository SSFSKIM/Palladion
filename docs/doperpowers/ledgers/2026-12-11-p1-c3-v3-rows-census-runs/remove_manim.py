"""Pinned Manim: each recorded case's calls before its first play; Manim's scene.mobjects."""
import json, sys
import manim as M
M.config.dry_run = True
cases = json.load(open(sys.argv[1])); out = {}
for name, c in sorted(cases.items()):
    objs = {n: M.Square() for n in c["leaves"]}
    for g, members in c["groups"]:
        objs[g] = M.VGroup(*(objs[m] for m in members))
    names = {id(v): k for k, v in objs.items()}
    s = M.Scene()
    for st, arg in c["pre"]:
        {"add": s.add, "remove": s.remove, "add_foreground": s.add_foreground_mobjects}[st](*(objs[x] for x in arg))
    out[name] = [names.get(id(m), "?") for m in s.mobjects]
json.dump(out, open(sys.argv[2], "w"))
print(len(out))
