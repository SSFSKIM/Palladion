"""The redraw fingerprint run's rider (M1 for V10, C3, 2026-12-17): admit-census.py with fp_hooks.py inserted,
unchanged, before its main section (each scene's `admit` line is followed by an `fp` line), and its frame rate taken
from the unit's FPS (the scene's own, from render_commands.txt; 30 when unset) instead of 30. Nothing else changes.

    python3 -I mkfp.py admit-census.py fp_hooks.py admit-fp.py"""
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
