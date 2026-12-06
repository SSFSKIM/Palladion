"""Write a copy of New Computer Modern Math with its MATH script constants set to classic
TeX values (cmsy10 fontdimens at 10 pt, display style), the experiment behind the
"classic TeX parameters" rows of the S2 findings. Requires fontTools.

usage: patch_math_font.py IN.otf OUT.otf
Use the result with S2_MATHFONT=OUT.otf (replaces the bundled Regular weight).
"""
import sys
from fontTools.ttLib import TTFont

PATCH = {  # 1/1000 em; TeX: sub1, sup1, sup_drop, sub_drop
    "SubscriptShiftDown": 150,
    "SuperscriptShiftUp": 413,
    "SuperscriptBaselineDropMax": 386,
    "SubscriptBaselineDropMin": 50,
}
f = TTFont(sys.argv[1])
mc = f["MATH"].table.MathConstants
for k, v in PATCH.items():
    getattr(mc, k).Value = v
f.save(sys.argv[2])
