"""The morph branch's mirror rider (M1 for V10, C3, 2026-12-17): admit-census.py with ratio_hooks.py and then
morph_hooks.py inserted, unchanged, before its main section, so each scene's `admit` line is followed by a `ratio` line
(main's lowering triggers, as item 5 ran them) and a `morph` line (V5's P1–P4 at c3/v5-morph-after-write 3bf613cf3).

    python3 -I mkmorph.py admit-census.py ratio_hooks.py morph_hooks.py admit-morph.py"""
import hashlib
import sys

src, ratio, morph, dst = sys.argv[1:5]
text = open(src).read()
MARK = '\nreset("<module>")\nos.chdir(WORK)\n'
assert text.count(MARK) == 1, "admit-census.py's main section moved"
assert hashlib.sha256(text.encode()).hexdigest().startswith("1614d3f1"), "not the census's admit-census.py"
out = text.replace(MARK, "\n" + open(ratio).read() + "\n" + open(morph).read() + MARK)
open(dst, "w").write(out)
print(dst, hashlib.sha256(out.encode()).hexdigest())
