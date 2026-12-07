"""Write PalladionMath-Regular.otf: New Computer Modern Math Regular with Computer Modern's
own metrics where classic LaTeX's output depends on them, renamed as the GUST Font License
requests (README-PalladionMath.txt lists every change).

usage: make_palladion_math.py NewCMMath-Regular.otf PalladionMath-Regular.otf

The input is typst-assets 0.15.1's copy (sha256 below), the font S2 measured. Needs
fontTools. Every number below is a metric of Computer Modern as TeX reads it: a TFM value
printed by `tftopl` (TeX Live 2026; 1/1000 em, i.e. the design-size fraction x 1000), or a
parameter of Knuth's METAFONT sources. The output is reproducible (no timestamp is written).
"""
import hashlib
import math
import sys

from fontTools.pens.recordingPen import RecordingPen
from fontTools.pens.t2CharStringPen import T2CharStringPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

SOURCE_SHA256 = "d66ac1cc91c55c24d3636ae2df1238076debdff51841f9893fc5419cc2df3df7"

# 1. Classic TeX places scripts from cmsy10's font dimensions (display style, 10 pt): sub1,
# sup1, sup_drop, sub_drop. OpenType values replaced: 247, 363, 250, 200.
MATH_CONSTANTS = {
    "SubscriptShiftDown": 150,
    "SuperscriptShiftUp": 413,
    "SuperscriptBaselineDropMax": 386,
    "SubscriptBaselineDropMin": 50,
}

# 2. The prime of a superscript: TeX's `'` is `^{\prime}`, set in the script fonts, whose
# primes are narrower than New Computer Modern's script primes. The advance of each script
# variant of U+2032 becomes its Computer Modern counterpart's width (the glyph is drawn at
# 70% and 50%, as cmsy7 and cmsy5 are at script sizes of 10 pt): cmsy7 '060 CHARWD
# 0.329366, cmsy5 '060 CHARWD 0.440976. Outlines unchanged.
ADVANCES = {"minute.st": 329, "minute.sts": 441}

# 3. `\circ` is cmsy's ring (cmsy10 '016), a circle of the rule thickness: centred in its
# width, from its depth to its height (TFM CHARWD, CHARHT, CHARDP), drawn with the pen of
# the size's rule_thickness# (cmsy10.mf .4pt, cmsy7.mf .34pt, cmsy5.mf .28pt). U+2218 (the
# ring operator, which \circ maps to) and its script variants take those rings; New Computer
# Modern draws a smaller ring there. Its outlines are New Computer Modern's own ring
# (U+25E6, cmsy10's ring) scaled per contour to these radii.
RINGS = {  # glyph: (CHARWD, CHARHT, CHARDP, rule thickness in the size's em)
    "uni2218": (0.500002, 0.444446, -0.055554, 0.4 / 10),
    "uni2218.st": (0.58532, 0.46528, -0.03472, 0.34 / 7),
    "uni2218.sts": (0.73612, 0.49306, -0.00694, 0.28 / 5),
}
RING_TEMPLATE = "openbullet"

# 4. `\left…\right` delimiters come in TeX's discrete sizes: the small character of the
# delimiter code (cmr10 '( [', cmsy10 '{ floor ceil angle | ||': CHARHT 0.75 + CHARDP
# 0.25), then cmex10's NEXTLARGER chain (\big..\Bigg: 1.2, 1.8, 2.4, 3.0 em, CHARHT +
# CHARDP of cmex10 '000 '020 '022 '040 and their siblings), then the chain's extensible
# recipe (VARCHAR), which typst-layout's TeX patch grows in whole repeats
# (vendor/typst-layout/PATCHES.md). New Computer Modern lists finer sizes between them
# (1.1, 1.45, 2.1 em); each list keeps only the variants of TeX's sizes, measured as TeX
# measures them. `|` and `\|` reach TeX's 1.2 em by two repeats of cmex10 '014 / '015
# (0.6 em each), which New Computer Modern has as a variant. Delimiters whose TeX sizes
# New Computer Modern does not draw (/, \backslash, the arrows) are unchanged.
TEX_SIZES = (1000, 1200, 1800, 2400, 3000)
BAR_SIZES = (1000, 1200)
DELIMITERS = {  # base glyph: TeX's sizes, each matched to the variant within TOLERANCE
    **{g: TEX_SIZES for g in ("parenleft", "parenright", "bracketleft", "bracketright",
                              "braceleft", "braceright", "uni230A", "uni230B", "uni2308",
                              "uni2309", "uni27E8", "uni27E9")},
    **{g: BAR_SIZES for g in ("bar", "divides", "dblverticalbar", "parallel")},
}
TOLERANCE = 10

FAMILY = "Palladion Math"
POSTSCRIPT = "PalladionMath-Regular"
NAMES = {
    1: FAMILY,
    2: "Regular",
    3: "PalladionMath-Regular;4.0;derived from NewComputerModernMath-Regular",
    4: FAMILY + " Regular",
    5: "Version 4.0; Palladion: Computer Modern's script parameters, primes, ring and delimiter sizes",
    6: POSTSCRIPT,
    16: FAMILY,
    17: "Regular",
}


def set_glyph(font, name, width, draw):
    """Replace a CFF glyph's outline (drawn by `draw(pen)`) and advance."""
    cff = font["CFF "].cff
    top = cff.topDictIndex[0]
    charstrings = top.CharStrings
    pen = T2CharStringPen(width, font.getGlyphSet())
    draw(pen)
    cs = pen.getCharString(private=top.Private, globalSubrs=cff.GlobalSubrs)
    charstrings[name] = cs
    rec = RecordingPen()
    cs.draw(rec)
    xs = [p[0] for _, pts in rec.value for p in pts]
    font["hmtx"][name] = (width, math.floor(min(xs)) if xs else 0)


def ring(font, wd, ht, dp, rule):
    """cmsy's ring in 1/1000 em: the template's two circular contours, outer and inner,
    each scaled about its centre to the TFM's radius and the rule thickness."""
    rec = RecordingPen()
    font.getGlyphSet()[RING_TEMPLATE].draw(rec)
    contours, cur = [], []
    for op, pts in rec.value:
        cur.append((op, pts))
        if op == "closePath":
            contours.append(cur)
            cur = []
    assert len(contours) == 2, RING_TEMPLATE
    # The ring spans [-dp, ht] above the baseline (its depth is negative) and is centred
    # in its width.
    cx, cy = wd * 500, (ht - dp) * 500
    r_out = (ht + dp) * 500
    radii = [r_out, r_out - rule * 1000]

    def draw(pen):
        for contour, r in zip(contours, radii):
            pts = [p for _, ps in contour for p in ps]
            x0, x1 = min(p[0] for p in pts), max(p[0] for p in pts)
            y0, y1 = min(p[1] for p in pts), max(p[1] for p in pts)
            s = r / ((x1 - x0) / 2)
            tx, ty = cx - s * (x0 + x1) / 2, cy - s * (y0 + y1) / 2
            tp = TransformPen(pen, (s, 0, 0, s, tx, ty))
            for op, ps in contour:
                getattr(tp, op)(*ps)

    return round(wd * 1000), draw


def main(src, dst):
    digest = hashlib.sha256(open(src, "rb").read()).hexdigest()
    if digest != SOURCE_SHA256:
        sys.exit(f"make_palladion_math.py: {src} has sha256 {digest}, expected {SOURCE_SHA256}")
    font = TTFont(src, recalcTimestamp=False)
    math_table = font["MATH"].table
    constants = math_table.MathConstants
    for key, value in MATH_CONSTANTS.items():
        getattr(constants, key).Value = value

    gs = font.getGlyphSet()
    for name, width in ADVANCES.items():
        rec = RecordingPen()
        gs[name].draw(rec)
        set_glyph(font, name, width, rec.replay)
    for name, metrics in RINGS.items():
        set_glyph(font, name, *ring(font, *metrics))

    variants = math_table.MathVariants
    vertical = variants.VertGlyphCoverage.glyphs
    for base, sizes in DELIMITERS.items():
        construction = variants.VertGlyphConstruction[vertical.index(base)]
        records = construction.MathGlyphVariantRecord
        kept = []
        for size in sizes:
            match = [r for r in records if abs(r.AdvanceMeasurement - size) <= TOLERANCE]
            assert len(match) == 1, (base, size, [r.AdvanceMeasurement for r in records])
            match[0].AdvanceMeasurement = size
            kept.append(match[0])
        construction.MathGlyphVariantRecord = kept
        construction.VariantCount = len(kept)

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


if __name__ == "__main__":
    main(*sys.argv[1:3])
