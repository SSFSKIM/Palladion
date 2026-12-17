"""A mirror rider (M1 for V10, C3, 2026-12-17): admit-census.py with hook files inserted, unchanged and in the order
given, before its main section, so each scene's `admit` line is followed by each hook file's own line.

    python3 -I mkrider.py admit-census.py OUT.py HOOKS.py [HOOKS.py ...]"""
import hashlib
import sys

src, dst, hooks = sys.argv[1], sys.argv[2], sys.argv[3:]
text = open(src).read()
MARK = '\nreset("<module>")\nos.chdir(WORK)\n'
assert text.count(MARK) == 1, "admit-census.py's main section moved"
assert hashlib.sha256(text.encode()).hexdigest().startswith("1614d3f1"), "not the census's admit-census.py"
out = text.replace(MARK, "\n" + "\n".join(open(h).read() for h in hooks) + MARK)
open(dst, "w").write(out)
print(dst, hashlib.sha256(out.encode()).hexdigest())
