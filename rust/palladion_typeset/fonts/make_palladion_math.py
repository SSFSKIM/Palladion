"""Write PalladionMath-Regular.otf: New Computer Modern Math Regular with classic TeX
script parameters, renamed as the GUST Font License requests (README-PalladionMath.txt).

usage: make_palladion_math.py NewCMMath-Regular.otf PalladionMath-Regular.otf

The input is typst-assets 0.15.1's copy (sha256 below), the font S2 measured. Needs
fontTools. Only the four MATH constants and the names change; the output is
reproducible (no timestamp is written).
"""
import hashlib
import sys

from fontTools.ttLib import TTFont

SOURCE_SHA256 = "d66ac1cc91c55c24d3636ae2df1238076debdff51841f9893fc5419cc2df3df7"
# 1/1000 em. Classic TeX places scripts from cmsy10's font dimensions (display style,
# 10 pt): sub1, sup1, sup_drop, sub_drop. OpenType values replaced: 247, 363, 250, 200.
MATH_CONSTANTS = {
    "SubscriptShiftDown": 150,
    "SuperscriptShiftUp": 413,
    "SuperscriptBaselineDropMax": 386,
    "SubscriptBaselineDropMin": 50,
}
FAMILY = "Palladion Math"
POSTSCRIPT = "PalladionMath-Regular"
NAMES = {
    1: FAMILY,
    2: "Regular",
    3: "PalladionMath-Regular;4.0;derived from NewComputerModernMath-Regular",
    4: FAMILY + " Regular",
    5: "Version 4.0; Palladion classic-TeX script parameters",
    6: POSTSCRIPT,
    16: FAMILY,
    17: "Regular",
}

src, dst = sys.argv[1], sys.argv[2]
digest = hashlib.sha256(open(src, "rb").read()).hexdigest()
if digest != SOURCE_SHA256:
    sys.exit(f"make_palladion_math.py: {src} has sha256 {digest}, expected {SOURCE_SHA256}")
font = TTFont(src, recalcTimestamp=False)
constants = font["MATH"].table.MathConstants
for key, value in MATH_CONSTANTS.items():
    getattr(constants, key).Value = value
name = font["name"]
for record in list(name.names):
    if record.nameID in NAMES:
        name.setName(NAMES[record.nameID], record.nameID, record.platformID, record.platEncID, record.langID)
cff = font["CFF "].cff
cff.fontNames = [POSTSCRIPT]
top = cff.topDictIndex[0]
top.FullName = FAMILY + " Regular"
top.FamilyName = FAMILY
font.save(dst)
print(f"{dst}: sha256 {hashlib.sha256(open(dst, 'rb').read()).hexdigest()}")
