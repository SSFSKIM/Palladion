"""A mirror rider at each scene's own fps (M1 for V10, C3, 2026-12-17): mkrider.py's rider (admit-census.py with hook
files inserted, unchanged and in the order given, before its main section) with settle()'s frame rate taken from the
unit's FPS (the driver's FPS_MAP; 30 when unset), as mkfp.py and mkrfps.py set it. Nothing else changes.

    python3 -I mkriderfps.py admit-census.py OUT.py HOOKS.py [HOOKS.py ...]"""
import hashlib
import sys

src, dst, hooks = sys.argv[1], sys.argv[2], sys.argv[3:]
text = open(src).read()
assert hashlib.sha256(text.encode()).hexdigest().startswith("1614d3f1"), "not the census's admit-census.py"
MARK = '\nreset("<module>")\nos.chdir(WORK)\n'
FPS = "config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30\n"
assert text.count(MARK) == 1 and text.count(FPS) == 1, "admit-census.py moved"
out = text.replace(FPS, 'config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, '
                        'int(os.environ.get("FPS") or 30)\n')
out = out.replace(MARK, "\n" + "\n".join(open(h).read() for h in hooks) + MARK)
open(dst, "w").write(out)
print(dst, hashlib.sha256(out.encode()).hexdigest())
