"""The pinned release's Transform signature, its Transform family, and the callables in manim/utils/paths.py
(S4 for V12, 2026-12-16).    <pinned venv>/bin/python -I sig.py OUT.md"""
import inspect
import sys

import manim
import manim.utils.paths as paths

L = [f"manim {manim.__version__}", "", "## Transform.__init__", "", "```",
     f"Transform.__init__{inspect.signature(manim.Transform.__init__)}",
     f"Animation.__init__{inspect.signature(manim.Animation.__init__)}", "```", "",
     "## manim/utils/paths.py", "", f"__all__ = {paths.__all__}", ""]
for k, o in sorted(vars(paths).items()):
    if callable(o) and getattr(o, "__module__", None) == paths.__name__:
        L.append(f"- `{k}{inspect.signature(o)}`")
L += ["", "## Transform family (manim.Transform subclasses exported by `manim`)", ""]
for k, o in sorted(vars(manim).items()):
    if isinstance(o, type) and issubclass(o, manim.Transform):
        L.append(f"- `{k}{inspect.signature(o.__init__)}` ({o.__module__})")
open(sys.argv[1], "w").write("\n".join(L) + "\n")
print("\n".join(L))
