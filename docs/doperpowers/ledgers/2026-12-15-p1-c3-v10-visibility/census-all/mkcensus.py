"""Builds admit-census.py from P1's admit.py (fb1ab830..., unchanged otherwise) by one asserted exact replacement
(M1 for V10, the whole-set census, 2026-12-16).

The census names each scene it runs (one unit per distinct scene), so the scene is chosen by name among the module's
own manim.Scene subclasses, whether it defines construct itself or inherits it from a class of its file (the population
counts every class whose class chain in its file defines construct). P1's own units named only classes that define
construct themselves, so they select the same classes either way. A named class that is not one of the module's Scene
subclasses gets an `absent` line saying why, and no `admit` line.

    python3 mkcensus.py admit.py admit-census.py"""
import hashlib
import sys

src = open(sys.argv[1]).read()
assert hashlib.sha256(src.encode()).hexdigest().startswith("fb1ab830"), "not P1's admit.py"
old = '''scenes = [c for c in vars(module).values() if isinstance(c, type) and issubclass(c, manim.Scene)
          and c.__module__ == module_path.stem and "construct" in vars(c)]
if ONLY:
    scenes = [c for c in scenes if c.__name__ in ONLY]
'''
new = '''scenes = [c for c in vars(module).values() if isinstance(c, type) and issubclass(c, manim.Scene)
          and c.__module__ == module_path.stem and "construct" in vars(c)]
if ONLY:  # census: by name, construct defined or inherited within the file
    scenes = [c for c in vars(module).values() if isinstance(c, type) and issubclass(c, manim.Scene)
              and c.__module__ == module_path.stem and c.__name__ in ONLY]
    for _n in sorted(ONLY - {c.__name__ for c in scenes}):
        _v = vars(module).get(_n)
        out.write(json.dumps({"t": "absent", "scene": _n, "why": "no module-level name" if _v is None else
                              "not a class" if not isinstance(_v, type) else
                              "not a manim.Scene subclass" if not issubclass(_v, manim.Scene) else
                              "defined in another module"}) + "\\n")
'''
assert src.count(old) == 1
src = src.replace(old, new)
open(sys.argv[2], "w").write(src)
print(hashlib.sha256(src.encode()).hexdigest())
