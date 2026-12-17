"""The own-fps rerun's rider (M1 for V10, C3, 2026-12-17): item 5's ratio rider (admit-census.py with ratio_hooks.py
inserted, unchanged, before its main section, as mkratio.py builds it), with its frame rate taken from the unit's FPS
(each scene's own, fps793.jsonl through the driver's FPS_MAP; 30 when unset) instead of 30, as mkfp.py sets it. Nothing
else changes.

    python3 -I mkrfps.py admit-census.py ratio_hooks.py admit-rfps.py"""
import hashlib
import sys

src, hooks, dst = sys.argv[1:4]
text = open(src).read()
assert hashlib.sha256(text.encode()).hexdigest().startswith("1614d3f1"), "not the census's admit-census.py"
MARK = '\nreset("<module>")\nos.chdir(WORK)\n'
FPS = "config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30\n"
assert text.count(MARK) == 1 and text.count(FPS) == 1, "admit-census.py moved"
out = text.replace(FPS, 'config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, '
                        'int(os.environ.get("FPS") or 30)\n')
out = out.replace(MARK, "\n" + open(hooks).read() + MARK)
open(dst, "w").write(out)
print(dst, hashlib.sha256(out.encode()).hexdigest())
