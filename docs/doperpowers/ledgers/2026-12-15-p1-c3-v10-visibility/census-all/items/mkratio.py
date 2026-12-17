"""The ratio rerun's rider (M1 for V10, C3, 2026-12-17): admit-census.py with ratio_hooks.py inserted, unchanged,
before its main section, so each scene's `admit` line is followed by a `ratio` line. Nothing of admit-census.py
changes; the hooks wrap reset, emit_scene, Scene.play, Scene.begin_animations, add_n_more_submobjects,
ShowPartial.interpolate_submobject and the VGroup/Group constructors.

    python3 -I mkratio.py admit-census.py ratio_hooks.py admit-ratio.py"""
import hashlib
import sys

src, hooks, dst = sys.argv[1:4]
text = open(src).read()
MARK = '\nreset("<module>")\nos.chdir(WORK)\n'
assert text.count(MARK) == 1, "admit-census.py's main section moved"
assert hashlib.sha256(text.encode()).hexdigest().startswith("1614d3f1"), "not the census's admit-census.py"
out = text.replace(MARK, "\n" + open(hooks).read() + MARK)
open(dst, "w").write(out)
print(dst, hashlib.sha256(out.encode()).hexdigest())
