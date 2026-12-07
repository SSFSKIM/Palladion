"""Write PalladionMath-Regular.otf: New Computer Modern Math Regular with Computer Modern's
own metrics where classic LaTeX's output depends on them, renamed as the GUST Font License
requests (README-PalladionMath.txt lists every change).

usage: make_palladion_math.py NewCMMath-Regular.otf PalladionMath-Regular.otf

The input is typst-assets 0.15.1's copy (sha256 below), the font S2 measured. Needs
fontTools, and TeX Live's kpsewhich and tftopl for the TFM files (hashes below). Every number below is a metric of Computer Modern as TeX reads it: a TFM value
printed by `tftopl` (TeX Live 2026; 1/1000 em, i.e. the design-size fraction x 1000), or a
parameter of Knuth's METAFONT sources. The output is reproducible (no timestamp is written).
"""
import hashlib
import math
import re
import subprocess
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

# The TFM files read with `kpsewhich` and `tftopl`, as TeX Live 2026 ships them.
TFM_SHA256 = {
    "cmmi10": "e442c5487f84df70218ff37f775c87060856f5b6e04c011b6cadbbadfcf46645",
    "cmmi7": "ce55681703aae565f17286d800ea9780223132589bdbaeda1751b869aba26a38",
    "cmmi5": "8839e40838381a0a3c976bdd5becf72afd60bde5a965c3d9b985c3479c6cf75e",
    "cmex10": "0890bccea1dd4d27f001ac30e86c63af35bc803e0557c35aafb1903c8d208e92",
}
# The style sizes of a 10 pt equation: text, script (7 pt) and scriptscript (5 pt), each
# with the suffix of the font's `ssty` variant set at that size and the TFM size TeX loads.
SIZES = (("", "10"), (".st", "7"), (".sts", "5"))

# 5. The italic correction: TeX adds a character's CHARIC to its width unless a subscript
# follows, and puts a superscript that far right of the subscript (The TeXbook, Appendix G,
# rules 17 and 18; vendor/typst-layout/PATCHES.md). Typst reads it from the MATH table's
# italics corrections, where New Computer Modern's values are not cmmi's (c and d carry
# 25 and 24 where cmmi has none, j 13 against 57). Every math-italic letter of cmmi's
# positions, Latin and Greek, takes its CHARIC at each style size, from cmmi10, cmmi7 and
# cmmi5. CMMI maps an OML position to the character the library sets for it.
CMMI = {
    **{0o101 + i: 0x1D434 + i for i in range(26)},  # A-Z
    **{0o141 + i: 0x210E if i == 7 else 0x1D44E + i for i in range(26)},  # a-z, h is U+210E
    **{0o000 + i: c for i, c in enumerate((0x1D6E4, 0x1D6E5, 0x1D6E9, 0x1D6EC, 0x1D6EF,
                                          0x1D6F1, 0x1D6F4, 0x1D6F6, 0x1D6F7, 0x1D6F9,
                                          0x1D6FA))},  # \varGamma..\varOmega
    # \alpha..\omega, then \varepsilon \vartheta \varpi \varrho \varsigma \varphi
    **{0o013 + i: c for i, c in enumerate((
        0x1D6FC, 0x1D6FD, 0x1D6FE, 0x1D6FF, 0x1D716, 0x1D701, 0x1D702, 0x1D703, 0x1D704,
        0x1D705, 0x1D706, 0x1D707, 0x1D708, 0x1D709, 0x1D70B, 0x1D70C, 0x1D70E, 0x1D70F,
        0x1D710, 0x1D719, 0x1D712, 0x1D713, 0x1D714, 0x1D700, 0x1D717, 0x1D71B, 0x1D71A,
        0x1D70D, 0x1D711))},
    0o173: 0x1D6A4, 0o174: 0x1D6A5,  # \imath \jmath
}
# The integrals (\intop, \ointop) are cmex10's characters, in text and display size; their
# scripts are not limits, so the subscript sits at the width without CHARIC.
CMEX_ITALICS = {"integral": 0o122, "integral.v1": 0o132, "contourintegral": 0o110,
                "contourintegral.v1": 0o111}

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


def tfm(name):
    """{position: (CHARWD, CHARHT, CHARDP, CHARIC)} of a TFM file, in its design size's em."""
    path = subprocess.run(["kpsewhich", name + ".tfm"], capture_output=True, text=True, check=True).stdout.strip()
    digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
    if digest != TFM_SHA256[name]:
        sys.exit(f"make_palladion_math.py: {path} has sha256 {digest}, expected {TFM_SHA256[name]}")
    pl = subprocess.run(["tftopl", path], capture_output=True, text=True, check=True).stdout
    out = {}
    for m in re.finditer(r"^\(CHARACTER (?:C (\S)|O ([0-7]+))\n((?:   .*\n)*)", pl, re.M):
        code = ord(m.group(1)) if m.group(1) else int(m.group(2), 8)
        dims = [re.search(k + r" R (-?[\d.]+)", m.group(3)) for k in ("CHARWD", "CHARHT", "CHARDP", "CHARIC")]
        out[code] = tuple(float(d.group(1)) if d else 0.0 for d in dims)
    return out


def variants(font):
    """{base glyph: (script glyph, scriptscript glyph)}: the alternates of the `ssty` feature."""
    gsub = font["GSUB"].table
    out = {}
    for record in gsub.FeatureList.FeatureRecord:
        if record.FeatureTag == "ssty":
            for index in record.Feature.LookupListIndex:
                for sub in gsub.LookupList.Lookup[index].SubTable:
                    out.update({base: tuple(alts) for base, alts in sub.alternates.items()})
    return out


def sized(font, ssty, code):
    """The glyphs the library sets for a character at text, script and scriptscript size."""
    base = font.getBestCmap()[code]
    alts = ssty.get(base, ())
    return [base] + [alts[i] if i < len(alts) else base for i in range(2)]


def set_italics(font, values):
    """Set MATH italics corrections ({glyph: units}), adding glyphs to the coverage."""
    info = font["MATH"].table.MathGlyphInfo.MathItalicsCorrectionInfo
    current = {g: r.Value for g, r in zip(info.Coverage.glyphs, info.ItalicsCorrection)}
    current.update({g: v for g, v in values.items() if v != current.get(g, 0)})
    order = sorted(current, key=font.getGlyphID)
    records = {g: r for g, r in zip(info.Coverage.glyphs, info.ItalicsCorrection)}
    template = info.ItalicsCorrection[0]
    info.Coverage.glyphs = order
    info.ItalicsCorrection = []
    for g in order:
        r = records.get(g) or type(template)()
        r.Value = current[g]
        if not hasattr(r, "DeviceTable"):
            r.DeviceTable = None
        info.ItalicsCorrection.append(r)
    info.ItalicsCorrectionCount = len(order)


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

    ssty = variants(font)
    italics = {}
    for suffix, size in SIZES:
        metrics = tfm("cmmi" + size)
        level = [suffix for suffix, _ in SIZES].index(suffix)
        for position, code in CMMI.items():
            italics[sized(font, ssty, code)[level]] = round(metrics[position][3] * 1000)
    cmex = tfm("cmex10")
    italics.update({glyph: round(cmex[position][3] * 1000) for glyph, position in CMEX_ITALICS.items()})
    set_italics(font, italics)

    variants_table = math_table.MathVariants
    vertical = variants_table.VertGlyphCoverage.glyphs
    for base, sizes in DELIMITERS.items():
        construction = variants_table.VertGlyphConstruction[vertical.index(base)]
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
