"""Write PalladionMath-Regular.otf: New Computer Modern Math Regular with Computer Modern's
own metrics where classic LaTeX's output depends on them, renamed as the GUST Font License
requests (README-PalladionMath.txt lists every change).

usage: make_palladion_math.py NewCMMath-Regular.otf PalladionMath-Regular.otf PalladionMath-metrics.tsv \
           operator-kerns.tsv

Also writes operator-kerns.tsv, the letter pairs cmr7 and cmr5 kern, which the emitter puts
between the letters of an operator name in script styles (at text size it takes Palladion
Text's, which are cmr10's).

The input is typst-assets 0.15.1's copy (sha256 below), the font S2 measured. Needs
fontTools, and TeX Live's kpsewhich and tftopl for the TFM files (hashes below). Every number below is a metric of Computer Modern as TeX reads it: a TFM value
printed by `tftopl` (TeX Live 2026; 1/1000 em, i.e. the design-size fraction x 1000), or a
parameter of Knuth's METAFONT sources. The output is reproducible (no timestamp is written).
"""
import copy
import hashlib
import math
import os
import re
import subprocess
import sys

from fontTools.pens.areaPen import AreaPen
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.recordingPen import RecordingPen
from fontTools.pens.reverseContourPen import ReverseContourPen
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
# New Computer Modern does not draw are unchanged here: the arrows, and / and \backslash,
# which change 9 gives glyphs of those sizes.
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
    "cmex7": "373172fe340e4aede5129b89d65f576bfb1fe6932bd55c38f60bcaa84f3d1188",
    "cmr10": "87f2d8981927644cbecaf3d639e96e348ea4e7be49d8804468bd8ba9ff3f5244",
    "cmr7": "28f9f4d237bdae4babef4a59d90f17686a09d6f9df0b2c3c23b2ba15f20eee82",
    "cmr5": "581be818f67bd11a1792d05e129abe3ea30c5cbdfce3bed8da7c5fb50f5ba95b",
    "cmsy10": "0ca13d421ac7133271aed7c935099ecf3d1d08ac9e15f81acb34a16564ab8a46",
    "cmsy7": "4f59bbf683e947c807158641621982dc83f55fec042fea7963d8ce9f9da98256",
    "cmsy5": "6b7dc18cba9ca8996d7b146f1ed78d9227577b26248083310fec227692198ca5",
    "msam10": "3b54bde5cb0e0bd071eea7bc702ed3a1a284f786779ef8e75b06eba4104bb9f2",
    "msbm10": "d9f5f519ec718e9dbccb8527c1f5d3b4a008dfb946377f97f71611b385d3d010",
    "msam7": "719d100c110fa1cfae9ad0b63e6c21753f4980f925fa516c1a04961e206f69d5",
    "msam5": "c800d1dfd533040219fcc06d52e0e00c2a20fb9b0039fe9f58ccec53fd003a9f",
    "msbm7": "361b5530a4b410c6274e9330c11e993843c62e394323aeaa6e0aee61e8042444",
    "msbm5": "9e0909a297a3097e50960158d324006ddd5302db665400fa1fdf966df14e1a17",
    "cmbx10": "ae296e8e41b2b0f73e9a17fdc42c743b9ddcc58d23c30acaa3411206f7824780",
    "cmbx7": "e7b284f0ee98b7773be9b57ca652b4bb14391370509a424b5b62b06b5cae86e4",
    "cmbx5": "a746151d8e3a521965bbfae2666e1528374a514375daa7d620e9b89ebbbfb0ae",
    "cmmib10": "4465d20955917959c68d0254647e5caba1f38c4516a1fd212eab2da9b8645874",
    "cmmib7": "124bf319cc661280955868642212f450b0bedd90eaeecc3b359a598a4fe35649",
    "cmmib5": "bfb47a1a12442fd702bcd8be94a08492a9cd3263b75c23feb14f05d68c6ab324",
    "cmss10": "431472f34665b6243a32936215f2e17d1f124cdf8513e86e2bedc4c3de3f980b",
    "cmtt10": "11f3331c958b696fd484fe45c28285622617a2593d7a34511a1d6b279e1578a2",
    "eufm10": "f0b7018ade501b4647c116a9ed1df10612cf8c173d0657ea17c5f1f6003fd1a1",
    "eufm7": "23cdb6f111156554ea02f45f63c38a31e8e591d497b3810e7c71304f866dde74",
    "eufm5": "a7293dbf5c5c9d6dcbe75405f1a628788e0bc23b0a00e7b289d21eae163f7285",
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

# 6. The widths of the characters LaTeX sets from cmr, cmmi and cmsy (fontmath.ltx: digits,
# upright Greek and Latin, punctuation, relations, operators, arrows, delimiters,
# calligraphic letters), at each style size from the TFM TeX loads there: cmr10/7/5,
# cmmi10/7/5, cmsy10/7/5. TeX sets a script in the 7 pt and 5 pt fonts, whose characters
# are wider in proportion than the 10 pt ones; New Computer Modern scales its 10 pt glyph
# unless an `ssty` variant exists, and some variants keep the 10 pt advance (`+`, `-` at
# 0.545 em in a superscript where cmr7's is 0.614). Each such glyph takes CHARWD as its
# advance and CHARIC as its italic correction (Typst adds the correction to the advance as
# TeX adds CHARIC to the width), its outline centred in the new advance; a character with
# no variant at a size gets one, its 10 pt outline at that size centred in the TFM's
# advance (the metric is exact, the outline is not the 7 pt or 5 pt design), added to the
# `ssty` alternates with the base glyph's stretch constructions and accent attachment.
# Glyphs that are another design than Computer Modern's (OTHER_DESIGN: their 10 pt ink is
# 11-71% wider or narrower than latex draws the cmsy character) take the metrics all the
# same, the outline centred as for a made variant: the metric is exact, the outline is not
# cmsy's. TFM_CHARS maps a position to the character the library sets for it; SLOTS gives
# the reason each other position of the three fonts is not corrected here, and the
# generator refuses a position with neither (PalladionMath-slots.tsv records them).
TFM_CHARS = {
    "cmr": {0o000: 0x0393, 0o001: 0x0394, 0o002: 0x0398, 0o003: 0x039B, 0o004: 0x039E,
            0o005: 0x03A0, 0o006: 0x03A3, 0o007: 0x03A5, 0o010: 0x03A6, 0o011: 0x03A8,
            0o012: 0x03A9, 0o041: 0x0021, 0o050: 0x0028, 0o051: 0x0029, 0o053: 0x002B,
            **{0o060 + i: 0x0030 + i for i in range(10)}, 0o072: 0x003A, 0o073: 0x003B,
            0o075: 0x003D, 0o077: 0x003F, **{0o101 + i: 0x0041 + i for i in range(26)},
            0o043: 0x0023, 0o044: 0x0024, 0o045: 0x0025, 0o046: 0x0026, 0o100: 0x0040,
            0o133: 0x005B, 0o135: 0x005D, **{0o141 + i: 0x0061 + i for i in range(26)}},
    "cmmi": {**CMMI, 0o050: 0x21BC, 0o051: 0x21BD, 0o052: 0x21C0, 0o053: 0x21C1, 0o056: 0x25B9,
             0o057: 0x25C3, 0o072: 0x002E, 0o073: 0x002C, 0o074: 0x003C, 0o075: 0x002F,
             0o076: 0x003E, 0o077: 0x22C6, 0o100: 0x1D715, 0o133: 0x266D, 0o134: 0x266E,
             0o135: 0x266F, 0o136: 0x2323, 0o137: 0x2322, 0o140: 0x2113, 0o175: 0x2118},
    "cmsy": {0o000: 0x2212, 0o001: 0x00B7, 0o002: 0x00D7, 0o003: 0x2217, 0o004: 0x00F7,
             0o005: 0x22C4, 0o006: 0x00B1, 0o007: 0x2213, 0o010: 0x2295, 0o011: 0x2296,
             0o012: 0x2297, 0o013: 0x2298, 0o014: 0x2299, 0o015: 0x25EF, 0o017: 0x2022,
             0o020: 0x224D, 0o021: 0x2261, 0o022: 0x2286, 0o023: 0x2287, 0o024: 0x2264,
             0o025: 0x2265, 0o026: 0x2AAF, 0o027: 0x2AB0, 0o030: 0x223C, 0o031: 0x2248,
             0o032: 0x2282, 0o033: 0x2283, 0o034: 0x226A, 0o035: 0x226B, 0o036: 0x227A,
             0o037: 0x227B, 0o040: 0x2190, 0o041: 0x2192, 0o042: 0x2191, 0o043: 0x2193,
             0o044: 0x2194, 0o045: 0x2197, 0o046: 0x2198, 0o047: 0x2243, 0o050: 0x21D0,
             0o051: 0x21D2, 0o052: 0x21D1, 0o053: 0x21D3, 0o054: 0x21D4, 0o055: 0x2196,
             0o056: 0x2199, 0o057: 0x221D, 0o061: 0x221E, 0o062: 0x2208, 0o063: 0x220B,
             0o064: 0x25B3, 0o065: 0x25BD, 0o070: 0x2200, 0o071: 0x2203, 0o072: 0x00AC,
             0o073: 0x2205, 0o074: 0x211C, 0o075: 0x2111, 0o076: 0x22A4, 0o077: 0x22A5,
             0o100: 0x2135, 0o101: 0x1D49C, 0o102: 0x212C, 0o103: 0x1D49E, 0o104: 0x1D49F,
             0o105: 0x2130, 0o106: 0x2131, 0o107: 0x1D4A2, 0o110: 0x210B, 0o111: 0x2110,
             0o112: 0x1D4A5, 0o113: 0x1D4A6, 0o114: 0x2112, 0o115: 0x2133, 0o116: 0x1D4A9,
             0o117: 0x1D4AA, 0o120: 0x1D4AB, 0o121: 0x1D4AC, 0o122: 0x211B, 0o123: 0x1D4AE,
             0o124: 0x1D4AF, 0o125: 0x1D4B0, 0o126: 0x1D4B1, 0o127: 0x1D4B2, 0o130: 0x1D4B3,
             0o131: 0x1D4B4, 0o132: 0x1D4B5, 0o133: 0x222A, 0o134: 0x2229, 0o135: 0x228E,
             0o136: 0x2227, 0o137: 0x2228, 0o140: 0x22A2, 0o141: 0x22A3, 0o142: 0x230A,
             0o143: 0x230B, 0o144: 0x2308, 0o145: 0x2309, 0o146: 0x007B, 0o147: 0x007D,
             0o150: 0x27E8, 0o151: 0x27E9, 0o152: 0x007C, 0o153: 0x2016, 0o154: 0x2195,
             0o155: 0x21D5, 0o156: 0x005C, 0o157: 0x2240, 0o160: 0x221A, 0o161: 0x2A3F, 0o162: 0x2207,
             0o164: 0x2294, 0o165: 0x2293, 0o166: 0x2291, 0o167: 0x2292, 0o170: 0x00A7,
             0o171: 0x2020, 0o172: 0x2021, 0o173: 0x00B6, 0o174: 0x2663, 0o175: 0x25C7,
             0o176: 0x2661, 0o177: 0x2660},
}
# 7. The large operators in text size (cmex '106-'127, '140: \bigsqcup \oint \bigodot
# \bigoplus \bigotimes \sum \prod \int \bigcup \bigcap \biguplus \bigwedge \bigvee
# \coprod) take, in scripts, cmex7's metrics: amsmath declares cmex at sizes below 8 pt
# as cmex7 (`<-8>cmex7`, scaled to 5 pt one level down), which is wider in proportion
# than cmex10 (\sum 1.2004 em of its size against 1.0556). Their glyphs are extended
# shapes, whose advance Typst takes to include the italic correction, so the advance is
# CHARWD + CHARIC; the outline is centred (cmex10's design at script scale).
# 8. Every part of a glyph assembly winds its contours one way, so that an assembly drawn as
# one path, its parts overlapping where the layout joins them, fills the union of the parts
# under the non-zero rule (the library draws an assembly as one outline). Five parts of New
# Computer Modern wind the other way from its other 332; their contours are reversed (the
# glyph alone fills the same region). The generator checks that no part is left.
REWOUND = ("divides.ex", "parallel.ex", "parallel.tp", "uni2980.ex", "uni2980.tp")
# 9. A command LaTeX sets as a character of its own, where the library drew another
# command's glyph (\nleqq as \leqq, \varnothing as \emptyset, \biggl/ as \Biggl/), gets a
# glyph of its own: the TeX character's metrics (CHARWD as advance; the ink box of its Type
# 1 outline, which the layout reads as the glyph's extent), drawn with the New Computer
# Modern glyph of the nearest design mapped onto that box. The library draws the TeX
# character's own outline there (cm-outlines.bin), so the stand-in's outline is never
# seen; its box is what places the character. Symbols are reached by a private-use code
# point (the library's command mapping, mitex-specs/latex/standard.typ) and stand where
# TeX sets the character. The sizes of / and \backslash (cmex10's \big..\Bigg, 1.2, 1.8,
# 2.4, 3.0 em, which New Computer Modern does not draw) replace the font's own variant
# lists as change 4 cuts the other delimiters', each centred on the axis as TeX centres
# it. \widehat and \widetilde start at cmex10's smallest wide accent: a glyph of their
# own whose variants are TeX's widths, cmex10's three and, over a base wider than 2 em,
# msbm10's two (amsfonts.sty's \widehat and \widetilde). TeX takes the widest of a chain
# that is no wider than the base, Typst the first variant whose measurement reaches the
# target, so a variant is measured at the last whole unit below its successor's TFM width
# (SLIVER; TeX compares unrounded widths, so a base within that unit may still go either
# way), and cmex10's widest at the 2 em that hands over to msbm10 (the library asks for
# the base's width without Typst's 0.5 em short fall). Each is placed where TeX sets it, its accent
# attachment the centre of its width.
OWN = {  # glyph: (New Computer Modern glyph drawn, TeX font, position, code point)
    "nleqq": ("uni2266_slash", "msbm10", 0o024, 0xEB00),
    "ngeqq": ("uni2267_slash", "msbm10", 0o025, 0xEB01),
    "nleqslant": ("uni2A7D_slash", "msbm10", 0o012, 0xEB02),
    "ngeqslant": ("uni2A7E_slash", "msbm10", 0o013, 0xEB03),
    "nsubseteqq": ("uni2AC5_slash", "msbm10", 0o042, 0xEB04),
    "nsupseteqq": ("uni2AC6_slash", "msbm10", 0o043, 0xEB05),
    "varsubsetneq": ("uni228A.alt", "msbm10", 0o040, 0xEB06),
    "varsupsetneq": ("uni228B.alt", "msbm10", 0o041, 0xEB07),
    "varsubsetneqq": ("uni2ACB.alt", "msbm10", 0o046, 0xEB08),
    "varsupsetneqq": ("uni2ACC.alt", "msbm10", 0o047, 0xEB09),
    "preccurlyeq": ("uni227C", "msam10", 0o064, 0xEB0A),
    "succcurlyeq": ("uni227D", "msam10", 0o074, 0xEB0B),
    "smallsmile": ("uni2323", "msam10", 0o140, 0xEB0C),
    "varpropto": ("proportional", "msam10", 0o137, 0xEB0D),
    "thicksim": ("similar", "msbm10", 0o163, 0xEB0E),
    "thickapprox": ("approxequal", "msbm10", 0o164, 0xEB0F),
    "varnothing": ("emptyset.alt", "msbm10", 0o077, 0xEB10),
    "hslash": ("uni210F", "msbm10", 0o175, 0xEB11),
}
# \not is cmsy's negation slash ('066): a relation of no width, which TeX sets before the
# relation it negates (`\not=`, `\neq`), its ink over that relation. New Computer Modern
# draws negations precomposed and has the slash only as a combining mark (uni0338), so it
# gets a glyph of its own at each style size, from cmsy10, cmsy7 and cmsy5 (SIZES), the
# script sizes as its `ssty` alternates.
OWN_SIZED = {"negationslash": ("uni0338", "cmsy", 0o066, 0xEB14)}  # as OWN, the TeX family
OWN_DELIMITERS = {  # base glyph: [(glyph, New Computer Modern glyph drawn, cmex10 position)]
    "slash": [("slash.big", "slash.v1", 0o016), ("slash.Big", "slash.v2", 0o056),
              ("slash.bigg", "slash.v3", 0o036), ("slash.Bigg", "slash.v4", 0o054)],
    "backslash": [("backslash.big", "backslash.v1", 0o017), ("backslash.Big", "backslash.v2", 0o057),
                  ("backslash.bigg", "backslash.v3", 0o037), ("backslash.Bigg", "backslash.v4", 0o055)],
}
OWN_ACCENTS = {  # code point: chains of [(glyph, New Computer Modern glyph drawn, position)], narrowest first
    0xEB12: {"cmex10": [("hatwide", "circumflexcmb.h1", 0o142), ("hatwider", "circumflexcmb.h3", 0o143),
                        ("hatwidest", "circumflexcmb.h6", 0o144)],
             "msbm10": [("hatwide.ams", "circumflexcmb.h7", 0o133), ("hatwider.ams", "circumflexcmb.h7", 0o134)]},
    0xEB13: {"cmex10": [("tildewide", "tildecomb.h1", 0o145), ("tildewider", "tildecomb.h3", 0o146),
                        ("tildewidest", "tildecomb.h6", 0o147)],
             "msbm10": [("tildewide.ams", "tildecomb.h7", 0o135), ("tildewider.ams", "tildecomb.h7", 0o136)]},
}
AMS_WIDE = 2000  # amsfonts.sty: a base wider than 2 em takes msbm10's chain (1/1000 em)
# TFM widths sit a sliver above their nominal value (a digit 0.500002 em, cmex10 '143
# 1.000003 em), so in TeX two digits reach '143; a base whose rounded width is that
# whole unit takes the successor (102 of the 104 two-character bases of letters and
# digits that are 1.000 em in the face do in TeX). In 1/1000 em.
SLIVER = 0.01
# The Type 1 fonts change 9 reads ink boxes from, as TeX Live 2026 ships them.
PFB_SHA256 = {
    "cmex10": "791b31aa1db8608d0144b3a40fc0fe53383a60f6b00d0e8fd9f06ac4a11df8cb",
    "msam10": "f2e3b470b988a46272125e917531690d3c4d03ac7238f112b07337f972a537fa",
    "msbm10": "d2121de7e7c14490a2d352e3b62e62882d6c300235464bfa577e6055696e6e62",
    "cmsy10": "62ee8cef552017551cd3e026a483e700730103eceaad959c87b7730017f59cff",
    "cmsy7": "583b65bd1857bffc2ab184fcb4aad4e70e12eb05c9ca9f1c58c9a00a86c8bccf",
    "cmsy5": "46da57e5a06866efa9a20f3dd350811b5d3279a5ae789af63e530f1f570e3c7f",
}

CMEX_OPS = {0o106: 0x2A06, 0o110: 0x222E, 0o112: 0x2A00, 0o114: 0x2A01, 0o116: 0x2A02,
            0o120: 0x2211, 0o121: 0x220F, 0o122: 0x222B, 0o123: 0x22C3, 0o124: 0x22C2,
            0o125: 0x2A04, 0o126: 0x22C0, 0o127: 0x22C1, 0o140: 0x2210}
SUFFIXES = (".st", ".sts")
# \emptyset \Re \Im \bigtriangleup \bigtriangledown \amalg \diamondsuit
OTHER_DESIGN = {("cmsy", p) for p in (0o073, 0o074, 0o075, 0o064, 0o065, 0o161, 0o175)}
_TEXT = "a text character: no math code of fontmath.ltx or plain.tex reaches it"
_ELSEWHERE = "its math code points to another font's character (fontmath.ltx), corrected there"
_ACCENT = "a math accent: placed from the MATH table's accent glyph, not this slot"
SLOTS = {
    "cmr": {**{p: _TEXT for p in (0o013, 0o014, 0o015, 0o016, 0o017, 0o020, 0o021, 0o031, 0o032,
                                  0o033, 0o034, 0o035, 0o036, 0o037, 0o040, 0o074, 0o076,
                                  0o134, 0o173, 0o174, 0o175, 0o177)},
            **{p: _ACCENT for p in (0o022, 0o023, 0o024, 0o025, 0o026, 0o027, 0o030, 0o136,
                                    0o137, 0o176)},
            **{p: _ELSEWHERE for p in (0o052, 0o054, 0o055, 0o056, 0o057)},
            0o047: "the quote is \\prime through its math code \"8000 (change 2)",
            0o042: "residue: mitex sets the ASCII character, another glyph than cmr's closing quote",
            0o140: "residue: mitex sets the ASCII character, another glyph than cmr's opening quote"},
    "cmmi": {**{p: "old-style digit: reached only by \\oldstylenums, which the library does not set"
                for p in range(0o060, 0o072)},
             0o054: "residue: \\lhook, a piece of \\hookrightarrow; no Unicode character",
             0o055: "residue: \\rhook, a piece of \\hookleftarrow; no Unicode character",
             0o176: _ACCENT, 0o177: _ACCENT},
    "cmsy": {0o016: "\\circ: change 3 (cmsy's ring at each size)",
             0o060: "\\prime: change 2 (cmsy7's and cmsy5's widths)",
             0o066: "\\not: change 9 (a glyph of its own at each size)",
             0o067: "residue: \\mapstochar, a piece of \\mapsto; no Unicode character",
             0o163: "residue: mitex sets \\smallint as \\int's character, the cmex integral"},
}

# 11. The math alphabets: \mathbf (cmbx), \boldsymbol (cmmib), \mathsf (cmss), \mathtt
# (cmtt) and \mathfrak (eufm) set their letters, digits and capital Greek from those fonts,
# and TeX adds a character's CHARIC to its width as for any other math character (rule 17),
# where New Computer Modern's italic corrections of its Unicode math alphanumerics are its
# own (bold a 22 where cmbx10 has none, bold v none against 16, sans B 57 against none).
# Every glyph of those positions takes its CHARIC, at each size the face has a variant for
# (the advances already are CHARWD, except the capital Greek of \mathsf, which stays).
# ALPHABETS maps a family's position to the code point the library sets for it; a size's
# TFM is the family name with the size, and a family without script variants is read at
# 10 pt only.
GREEK_CAPS = (2, 3, 7, 10, 13, 15, 18, 20, 21, 23, 24)  # Γ Δ Θ Λ Ξ Π Σ Υ Φ Ψ Ω from Α


def _latin(upper, lower, digits=None, greek=None, exceptions=None):
    out = {0o101 + i: upper + i for i in range(26)}
    out.update({0o141 + i: lower + i for i in range(26)})
    if digits is not None:
        out.update({0o060 + i: digits + i for i in range(10)})
    if greek is not None:
        out.update({i: greek + off for i, off in enumerate(GREEK_CAPS)})
    out.update(exceptions or {})
    return out


ALPHABETS = {
    "cmbx": _latin(0x1D400, 0x1D41A, 0x1D7CE, 0x1D6A8),
    # bold math italic: cmmi's positions, each one Unicode block over (Latin 0x34, Greek
    # 0x3A); \imath and \jmath have no bold italic character
    "cmmib": {p: (0x1D489 if c == 0x210E else c + (0x34 if c < 0x1D4A0 else 0x3A))
              for p, c in CMMI.items() if p not in (0o173, 0o174)},
    # Typst keeps a letter's math italic under `sans`: \mathsf's letters are the sans-serif
    # italic code points (drawn with cmss's upright outlines), its capital Greek sans bold
    "cmss": _latin(0x1D608, 0x1D622, 0x1D7E2, 0x1D756),
    "cmtt": _latin(0x1D670, 0x1D68A, 0x1D7F6),
    "eufm": _latin(0x1D504, 0x1D51E, exceptions={0o103: 0x212D, 0o110: 0x210C, 0o111: 0x2111,
                                                 0o122: 0x211C, 0o132: 0x2128}),
}

# 12. The AMS symbols: amsfonts.sty and amssymb.sty set \angle, \therefore, \nmid and the
# other symbols they declare from msam and msbm (umsa.fd: `<-6>msam5 <6-8>msam7 <8->msam10`, a
# 7 pt and a 5 pt design, wider in proportion than msam10 as cmsy7 is than cmsy10), where New Computer
# Modern's advances are its own (\angle 0.778 em against msam10's 0.722, \therefore 0.516
# against 0.667). As change 6 does for cmr, cmmi and cmsy, each character the library sets
# for one of their math codes takes CHARWD as its advance and CHARIC as its italic
# correction at each style size, a script variant made where none exists; the variants are
# made after change 9's glyphs, so every earlier glyph keeps its id. AMS_CHARS maps a code
# point the library sets to the position (two code points may share one: \rhd and
# \vartriangleright are one character). \yen, \checkmark, \circledR and \maltese are
# \mathhexbox characters, set at text size in every style, so AMS_TEXT takes their 10 pt
# metrics only. AMS_SLOTS gives the reason each other position is not corrected here.
AMS_CHARS = {
    "msam": {0x22A1: 0o000, 0x229E: 0o001, 0x22A0: 0o002, 0x25A1: 0o003, 0x220E: 0o004,
             0x22C5: 0o005, 0x25CA: 0o006, 0x29EB: 0o007, 0x21BB: 0o010, 0x21BA: 0o011,
             0x21CC: 0o012, 0x21CB: 0o013, 0x229F: 0o014, 0x22A9: 0o015, 0x22AA: 0o016,
             0x22A8: 0o017, 0x21A0: 0o020, 0x219E: 0o021, 0x21C7: 0o022, 0x21C9: 0o023,
             0x21C8: 0o024, 0x21CA: 0o025, 0x21BE: 0o026, 0x21C2: 0o027, 0x21BF: 0o030,
             0x21C3: 0o031, 0x21A3: 0o032, 0x21A2: 0o033, 0x21C6: 0o034, 0x21C4: 0o035,
             0x21B0: 0o036, 0x21B1: 0o037, 0x21DD: 0o040, 0x21AD: 0o041, 0x21AB: 0o042,
             0x21AC: 0o043, 0x2257: 0o044, 0x227F: 0o045, 0x2273: 0o046, 0x2A86: 0o047,
             0x22B8: 0o050, 0x2234: 0o051, 0x2235: 0o052, 0x2251: 0o053, 0x225C: 0o054,
             0x227E: 0o055, 0x2272: 0o056, 0x2A85: 0o057, 0x2A95: 0o060, 0x2A96: 0o061,
             0x22DE: 0o062, 0x22DF: 0o063, 0xEB0A: 0o064, 0x2266: 0o065, 0x2A7D: 0o066,
             0x2276: 0o067, 0x2035: 0o070, 0x2253: 0o072, 0x2252: 0o073, 0xEB0B: 0o074,
             0x2267: 0o075, 0x2A7E: 0o076, 0x2277: 0o077, 0x228F: 0o100, 0x2290: 0o101,
             0x22B3: 0o102, 0x25B7: 0o102, 0x22B2: 0o103, 0x25C1: 0o103, 0x22B5: 0o104,
             0x22B4: 0o105, 0x2606: 0o106, 0x226C: 0o107, 0x25BC: 0o110, 0x25B6: 0o111,
             0x25C0: 0o112, 0x25B5: 0o115, 0x25B2: 0o116, 0x25BF: 0o117, 0x2256: 0o120,
             0x22DA: 0o121, 0x22DB: 0o122, 0x2A8B: 0o123, 0x2A8C: 0o124, 0x21DB: 0o126,
             0x21DA: 0o127, 0x22BB: 0o131, 0x22BC: 0o132, 0x2A5E: 0o133, 0x2220: 0o134,
             0x2221: 0o135, 0x2222: 0o136, 0xEB0D: 0o137, 0xEB0C: 0o140, 0x22D0: 0o142,
             0x22D1: 0o143, 0x22D3: 0o144, 0x22D2: 0o145, 0x22CF: 0o146, 0x22CE: 0o147,
             0x22CB: 0o150, 0x22CC: 0o151, 0x2AC5: 0o152, 0x2AC6: 0o153, 0x224F: 0o154,
             0x224E: 0o155, 0x22D8: 0o156, 0x22D9: 0o157, 0x231C: 0o160, 0x231D: 0o161,
             0x24C8: 0o163, 0x22D4: 0o164, 0x2214: 0o165, 0x223D: 0o166, 0x22CD: 0o167,
             0x231E: 0o170, 0x231F: 0o171, 0x2201: 0o173, 0x22BA: 0o174, 0x229A: 0o175,
             0x229B: 0o176, 0x229D: 0o177},
    "msbm": {0x2270: 0o002, 0x2271: 0o003, 0x226E: 0o004, 0x226F: 0o005, 0x2280: 0o006,
             0x2281: 0o007, 0x2268: 0o010, 0x2269: 0o011, 0xEB02: 0o012, 0xEB03: 0o013,
             0x2A87: 0o014, 0x2A88: 0o015, 0x22E0: 0o016, 0x22E1: 0o017, 0x22E8: 0o020,
             0x22E9: 0o021, 0x22E6: 0o022, 0x22E7: 0o023, 0xEB00: 0o024, 0xEB01: 0o025,
             0x2AB5: 0o026, 0x2AB6: 0o027, 0x2AB9: 0o030, 0x2ABA: 0o031, 0x2A89: 0o032,
             0x2A8A: 0o033, 0x2241: 0o034, 0x2247: 0o035, 0x2571: 0o036, 0x2572: 0o037,
             0xEB06: 0o040, 0xEB07: 0o041, 0xEB04: 0o042, 0xEB05: 0o043, 0x2ACB: 0o044,
             0x2ACC: 0o045, 0xEB08: 0o046, 0xEB09: 0o047, 0x228A: 0o050, 0x228B: 0o051,
             0x2288: 0o052, 0x2289: 0o053, 0x2226: 0o054, 0x2224: 0o055, 0x22AC: 0o060,
             0x22AE: 0o061, 0x22AD: 0o062, 0x22AF: 0o063, 0x22ED: 0o064, 0x22EC: 0o065,
             0x22EA: 0o066, 0x22EB: 0o067, 0x219A: 0o070, 0x219B: 0o071, 0x21CD: 0o072,
             0x21CF: 0o073, 0x21CE: 0o074, 0x21AE: 0o075, 0x22C7: 0o076, 0xEB10: 0o077,
             0x2204: 0o100, 0x2132: 0o140, 0x2141: 0o141, 0x2127: 0o146, 0x00F0: 0o147,
             0x2242: 0o150, 0x2136: 0o151, 0x2137: 0o152, 0x2138: 0o153, 0x22D6: 0o154,
             0x22D7: 0o155, 0x22C9: 0o156, 0x22CA: 0o157, 0x2225: 0o161, 0x2216: 0o162,
             0xEB0E: 0o163, 0xEB0F: 0o164, 0x224A: 0o165, 0x2AB8: 0o166, 0x2AB7: 0o167,
             0x21B6: 0o170, 0x21B7: 0o171, 0x03DD: 0o172, 0x1D718: 0o173, 0xEB11: 0o175,
             0x210F: 0o176, 0x220D: 0o177},
}
AMS_TEXT = {"msam": {0x00A5: 0o125, 0x2713: 0o130, 0x00AE: 0o162, 0x2720: 0o172}}
_AMS_NONE = "no math code of amsfonts.sty or amssymb.sty reaches it"
_AMS_MISSING = "residue: the library has no command for it"
AMS_SLOTS = {
    "msam": {0o071: _AMS_NONE, 0o113: _AMS_NONE, 0o114: _AMS_NONE,
             0o141: _AMS_MISSING + " (\\smallfrown)"},
    "msbm": {0o000: _AMS_MISSING + " (\\lvertneqq)", 0o001: _AMS_MISSING + " (\\gvertneqq)",
             0o056: _AMS_MISSING + " (\\nshortmid)", 0o057: _AMS_MISSING + " (\\nshortparallel)",
             0o160: _AMS_MISSING + " (\\shortmid)", 0o174: _AMS_MISSING + " (\\Bbbk)",
             **{0o101 + i: "a \\mathbb letter: msbm7's and msbm5's are msbm10's scaled, as the "
                           "face's glyph is" for i in range(26)},
             **{p: "a wide accent: change 9" for p in (0o133, 0o134, 0o135, 0o136)}},
}

FAMILY = "Palladion Math"
POSTSCRIPT = "PalladionMath-Regular"
NOTICES = {0, 7}  # name records: copyright, trademark notice
SOURCE_NAMES = ("New Computer Modern", "NewComputerModern", "NewCM", "Computer Modern")
NAMES = {
    1: FAMILY,
    2: "Regular",
    3: "PalladionMath-Regular;4.0",
    4: FAMILY + " Regular",
    5: "Version 4.0",
    6: POSTSCRIPT,
    16: FAMILY,
    17: "Regular",
}


def tfm_path(name):
    """The TFM file TeX Live has for `name`, checked against its pinned hash."""
    path = subprocess.run(["kpsewhich", name + ".tfm"], capture_output=True, text=True, check=True).stdout.strip()
    digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
    if digest != TFM_SHA256[name]:
        sys.exit(f"make_palladion_math.py: {path} has sha256 {digest}, expected {TFM_SHA256[name]}")
    return path


def write_operator_kerns(path):
    """cmr7's and cmr5's kerns between two ASCII letters (make_palladion_text.py's reading of
    the lig/kern program), in 1/1000 em of the font's own size."""
    from make_palladion_text import tfm_kerns

    letter = lambda c: chr(c).isascii() and chr(c).isalpha()
    with open(path, "w") as f:
        f.write("# size (pt)\tleft\tright\tkern (1/1000 em): cmr7's and cmr5's kerns between letters,\n"
                "# written by make_palladion_math.py\n")
        for size in (7, 5):
            kerns = tfm_kerns(tfm_path(f"cmr{size}"))
            for (l, r), k in sorted(kerns.items()):
                if letter(l) and letter(r):
                    f.write(f"{size}\t{chr(l)}\t{chr(r)}\t{k}\n")


def tfm(name):
    """{position: (CHARWD, CHARHT, CHARDP, CHARIC)} of a TFM file, in its design size's em."""
    path = tfm_path(name)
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


def add_glyph(font, name, width, draw):
    """A new CFF glyph (drawn by `draw(pen)`) at the end of the glyph order."""
    order = font.getGlyphOrder()
    assert name not in order, name
    cff = font["CFF "].cff
    top = cff.topDictIndex[0]
    charstrings = top.CharStrings
    pen = T2CharStringPen(width, font.getGlyphSet())
    draw(pen)
    cs = pen.getCharString(private=top.Private, globalSubrs=cff.GlobalSubrs)
    charstrings.charStringsIndex.append(cs)
    charstrings.charStrings[name] = len(charstrings.charStringsIndex) - 1
    order = order + [name]
    font.setGlyphOrder(order)
    top.charset = order
    font["maxp"].numGlyphs = len(order)
    font["hmtx"][name] = (width, 0)
    set_glyph(font, name, width, draw)


def shifted(font, name, dx):
    """`draw(pen)` of a glyph's outline moved right by dx."""
    rec = RecordingPen()
    font.getGlyphSet()[name].draw(rec)

    def draw(pen):
        rec.replay(TransformPen(pen, (1, 0, 0, 1, dx, 0)))

    return draw


def script_metrics(font, ssty, done):
    """Change 6: every TFM_CHARS character at each size takes its TFM's CHARWD as advance
    (outline centred) and CHARIC as italic correction, a script variant made where none
    exists. Returns ({glyph: italic correction}, rows for the record of changes)."""
    fonts = [(family, sorted(chars.items()), [tfm(family + size) for _, size in SIZES], (0, 1, 2))
             for family, chars in TFM_CHARS.items()]
    fonts.append(("cmex", sorted(CMEX_OPS.items()), [tfm("cmex10"), tfm("cmex7"), tfm("cmex7")], (1, 2)))
    return tfm_metrics(font, ssty, done, fonts)


def ams_metrics(font, ssty, done):
    """Change 12: as change 6, for the characters of msam and msbm (AMS_CHARS at each size,
    AMS_TEXT at 10 pt only)."""
    fonts = []
    for family, chars in AMS_CHARS.items():
        metrics = [tfm(family + size) for _, size in SIZES]
        fonts.append((family, sorted((p, c) for c, p in chars.items()), metrics, (0, 1, 2)))
    for family, chars in AMS_TEXT.items():
        fonts.append((family, sorted((p, c) for c, p in chars.items()), [tfm(family + "10")], (0,)))
    return tfm_metrics(font, ssty, done, fonts)


def tfm_metrics(font, ssty, done, fonts):
    """Each (family, [(position, code point)], [TFM per level], levels) character takes, at
    each of those style sizes, its TFM's CHARWD as advance (outline centred) and CHARIC as
    italic correction, a script variant made where none exists. `done` maps each glyph set
    to its character, and a glyph two characters would set stops the generator. Returns
    ({glyph: italic correction}, rows for the record of changes)."""
    math_table = font["MATH"].table
    info = math_table.MathGlyphInfo
    accents = info.MathTopAccentAttachment
    extended = info.ExtendedShapeCoverage.glyphs
    corrections = info.MathItalicsCorrectionInfo
    before = {g: r.Value for g, r in zip(corrections.Coverage.glyphs, corrections.ItalicsCorrection)}
    italics, rows = {}, []
    cmap = font.getBestCmap()
    for family, chars, metrics, levels in fonts:
        for position, code in chars:
            base = cmap[code]
            for level in levels:
                suffix, size = SIZES[level]
                wd, _, _, ic = metrics[level][position]
                if family == "cmex":
                    wd += ic  # an extended shape's advance includes its italic correction
                advance, correction = round(wd * 1000), round(ic * 1000)
                glyph = base if level == 0 else ssty.get(base, (None, None))[level - 1]
                made = glyph is None
                if made:
                    glyph = base + suffix
                    old = font["hmtx"][base][0]
                    add_glyph(font, glyph, advance, shifted(font, base, (advance - old) / 2))
                    alts = ssty.setdefault(base, [None, None])
                    alts[level - 1] = glyph
                    copy_math(math_table, base, glyph, (advance - old) / 2)
                    if base in extended:
                        extended.append(glyph)
                else:
                    old = font["hmtx"][glyph][0]
                    if old != advance:
                        set_glyph(font, glyph, advance, shifted(font, glyph, (advance - old) / 2))
                        shift_accent(accents, glyph, (advance - old) / 2)
                assert done.setdefault(glyph, (family, position)) == (family, position), glyph
                italics[glyph] = correction
                was = 0 if made else before.get(glyph, 0)
                if made or old != advance or was != correction:
                    note = "new" if made else "another design" if (family, position) in OTHER_DESIGN else ""
                    rows.append((glyph, family, position, size, old, advance, note, was, correction))
    return italics, rows


def alphabet_metrics(font, ssty):
    """Change 11: each math alphabet glyph's CHARIC, at each size the face has a glyph for.
    Returns ({glyph: italic correction}, rows for the record of changes)."""
    info = font["MATH"].table.MathGlyphInfo.MathItalicsCorrectionInfo
    current = {g: r.Value for g, r in zip(info.Coverage.glyphs, info.ItalicsCorrection)}
    advance = font["hmtx"].metrics
    cmap = font.getBestCmap()
    italics, rows = {}, []
    for family, chars in ALPHABETS.items():
        for level, (suffix, size) in enumerate(SIZES):
            if family + size not in TFM_SHA256:
                continue
            metrics = tfm(family + size)
            for position, code in sorted(chars.items()):
                if code not in cmap or position not in metrics:
                    continue
                glyph = sized(font, ssty, code)[level]
                if level and glyph == cmap[code]:
                    continue  # no variant at this size: the 10 pt glyph scaled
                correction = round(metrics[position][3] * 1000)
                if correction != current.get(glyph, 0):
                    italics[glyph] = correction
                    wd = advance[glyph][0]
                    rows.append((glyph, family, position, size, wd, wd, "", current.get(glyph, 0), correction))
    return italics, rows


def copy_math(math_table, base, glyph, dx):
    """A new variant's MATH data from its base: the top accent attachment (moved with the
    outline) and the stretch constructions, vertical and horizontal."""
    accents = math_table.MathGlyphInfo.MathTopAccentAttachment
    cover = accents.TopAccentCoverage.glyphs
    if base in cover:
        record = copy.deepcopy(accents.TopAccentAttachment[cover.index(base)])
        record.Value = round(record.Value + dx)
        cover.append(glyph)
        accents.TopAccentAttachment.append(record)
    tables = math_table.MathVariants
    for coverage, constructions in ((tables.VertGlyphCoverage, tables.VertGlyphConstruction),
                                    (tables.HorizGlyphCoverage, tables.HorizGlyphConstruction)):
        if base in coverage.glyphs:
            constructions.append(copy.deepcopy(constructions[coverage.glyphs.index(base)]))
            coverage.glyphs.append(glyph)


def shift_accent(accents, glyph, dx):
    cover = accents.TopAccentCoverage.glyphs
    if glyph in cover:
        record = accents.TopAccentAttachment[cover.index(glyph)]
        record.Value = round(record.Value + dx)


def set_ssty(font, ssty):
    """The `ssty` alternates, new variants included, in one AlternateSubst subtable."""
    gsub = font["GSUB"].table
    for record in gsub.FeatureList.FeatureRecord:
        if record.FeatureTag == "ssty":
            lookups = [gsub.LookupList.Lookup[i] for i in record.Feature.LookupListIndex]
    assert len(lookups) == 1, "one ssty lookup"
    subtables = lookups[0].SubTable
    for sub in subtables:
        sub.alternates = {}
    subtables[0].alternates = {base: list(alts) for base, alts in ssty.items()}
    lookups[0].SubTable = subtables[:1]
    lookups[0].SubTableCount = 1


def sort_math(font):
    """Coverage tables in glyph order, each with its records."""
    math_table = font["MATH"].table
    gid = font.getGlyphID
    accents = math_table.MathGlyphInfo.MathTopAccentAttachment
    pairs = sorted(zip(accents.TopAccentCoverage.glyphs, accents.TopAccentAttachment), key=lambda p: gid(p[0]))
    accents.TopAccentCoverage.glyphs = [g for g, _ in pairs]
    accents.TopAccentAttachment = [r for _, r in pairs]
    accents.TopAccentAttachmentCount = len(pairs)
    extended = math_table.MathGlyphInfo.ExtendedShapeCoverage
    extended.glyphs = sorted(extended.glyphs, key=gid)
    tables = math_table.MathVariants
    for side in ("Vert", "Horiz"):
        coverage = getattr(tables, side + "GlyphCoverage")
        pairs = sorted(zip(coverage.glyphs, getattr(tables, side + "GlyphConstruction")), key=lambda p: gid(p[0]))
        coverage.glyphs = [g for g, _ in pairs]
        setattr(tables, side + "GlyphConstruction", [c for _, c in pairs])
        setattr(tables, side + "GlyphCount", len(pairs))


def assembly_parts(font):
    """The glyphs that are parts of the MATH table's glyph assemblies, both directions."""
    v = font["MATH"].table.MathVariants
    parts = set()
    for constructions in (v.VertGlyphConstruction, v.HorizGlyphConstruction):
        for c in constructions:
            if c.GlyphAssembly:
                parts.update(p.glyph for p in c.GlyphAssembly.PartRecords)
    return parts


def rewind(font):
    """Change 8: reverse the contours of REWOUND, and check every part winds one way."""
    gs = font.getGlyphSet()
    cff = font["CFF "].cff
    top = cff.topDictIndex[0]
    for name in REWOUND:
        rec = RecordingPen()
        gs[name].draw(rec)
        # the advance as a Type 2 width operand is relative to nominalWidthX; hmtx and
        # the left side bearing are unchanged (the same points, in reverse order)
        width = font["hmtx"][name][0]
        pen = T2CharStringPen(width - top.Private.nominalWidthX, gs)
        rec.replay(ReverseContourPen(pen))
        cs = pen.getCharString(private=top.Private, globalSubrs=cff.GlobalSubrs)
        top.CharStrings[name] = cs
        cs.decompile()
        cs.draw(RecordingPen())
        if cs.width != width:
            sys.exit(f"make_palladion_math.py: {name} decodes to width {cs.width}, not {width}")
    gs = font.getGlyphSet()
    for name in sorted(assembly_parts(font)):
        area = AreaPen(gs)
        gs[name].draw(area)
        if area.value <= 0:
            sys.exit(f"make_palladion_math.py: assembly part {name} winds the other way (area {area.value})")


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


def type1_ink(cache, name, code):
    """The ink box (x0, y0, x1, y1) of a Type 1 character of TeX Live, in its font units
    (1000 to the em), checked against the font's pinned hash."""
    if name not in cache:
        from fontTools.t1Lib import T1Font

        path = subprocess.run(["kpsewhich", name + ".pfb"], capture_output=True, text=True, check=True).stdout.strip()
        digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
        if digest != PFB_SHA256[name]:
            sys.exit(f"make_palladion_math.py: {path} has sha256 {digest}, expected {PFB_SHA256[name]}")
        t1 = T1Font(path)
        cache[name] = (t1.getGlyphSet(), t1.font["Encoding"])
    glyphs, encoding = cache[name]
    pen = BoundsPen(glyphs)
    glyphs[encoding[code]].draw(pen)
    return pen.bounds


def onto(font, source, box):
    """`draw(pen)` of a glyph's outline mapped onto the box (x0, y0, x1, y1)."""
    rec = RecordingPen()
    font.getGlyphSet()[source].draw(rec)
    pen = BoundsPen(font.getGlyphSet())
    rec.replay(pen)
    x0, y0, x1, y1 = pen.bounds
    sx, sy = (box[2] - box[0]) / (x1 - x0), (box[3] - box[1]) / (y1 - y0)

    def draw(out):
        rec.replay(TransformPen(out, (sx, 0, 0, sy, box[0] - sx * x0, box[1] - sy * y0)))

    return draw


def own_variants(font):
    """Change 9, first half: / and \\backslash list TeX's sizes (the glyphs are made by
    own_glyphs, after change 6 has copied the lists to its script variants)."""
    tables = font["MATH"].table.MathVariants
    cmex = tfm("cmex10")
    vertical = tables.VertGlyphCoverage.glyphs
    for base, sizes in OWN_DELIMITERS.items():
        construction = tables.VertGlyphConstruction[vertical.index(base)]
        first = construction.MathGlyphVariantRecord[0]
        assert first.VariantGlyph == base and abs(first.AdvanceMeasurement - 1000) <= TOLERANCE, base
        first.AdvanceMeasurement = 1000
        records = [first]
        for glyph, _, code in sizes:
            record = copy.deepcopy(first)
            record.VariantGlyph, record.AdvanceMeasurement = glyph, round((cmex[code][1] + cmex[code][2]) * 1000)
            records.append(record)
        construction.MathGlyphVariantRecord = records
        construction.VariantCount = len(records)


def own_glyphs(font, ssty):
    """Change 9, second half: the glyphs of OWN, OWN_SIZED, OWN_DELIMITERS and OWN_ACCENTS,
    made at the end of the glyph order (every earlier glyph keeps its id), their code points,
    OWN_SIZED's script alternates and the accents' constructions."""
    math_table = font["MATH"].table
    tables = math_table.MathVariants
    axis = math_table.MathConstants.AxisHeight.Value
    metrics = {name: tfm(name) for name in ("msam10", "msbm10", "cmex10")}
    ink, cmap = {}, {}

    def made(glyph, source, tex, code, dy=0):
        wd, ht, dp, _ = metrics[tex][code]
        x0, y0, x1, y1 = type1_ink(ink, tex, code)
        add_glyph(font, glyph, round(wd * 1000), onto(font, source, (x0, y0 + dy, x1, y1 + dy)))
        return wd, ht, dp

    for glyph, (source, tex, code, point) in OWN.items():
        made(glyph, source, tex, code)
        cmap[point] = glyph
    for sizes in OWN_DELIMITERS.values():
        for glyph, source, code in sizes:
            # TeX centres a delimiter's box (CHARHT above the baseline, CHARDP below) on the axis
            _, ht, dp, _ = metrics["cmex10"][code]
            made(glyph, source, "cmex10", code, round(axis - (ht - dp) * 500))
    accents = math_table.MathGlyphInfo.MathTopAccentAttachment
    horizontal = tables.HorizGlyphCoverage.glyphs
    for point, chains in OWN_ACCENTS.items():
        sizes = []  # (glyph, measurement): the note of 9
        for k, (tex, chain) in enumerate(chains.items()):
            widths = []
            for glyph, source, code in chain:
                wd, _, _ = made(glyph, source, tex, code)
                # the last unit below the TFM width, a width a sliver over a whole unit
                # (SLIVER) counting as that unit (the note of 9)
                widths.append(math.ceil(wd * 1000 - SLIVER) - 1)
                record = copy.deepcopy(accents.TopAccentAttachment[0])
                record.Value = round(wd * 500)
                accents.TopAccentCoverage.glyphs.append(glyph)
                accents.TopAccentAttachment.append(record)
            last = AMS_WIDE if k + 1 < len(chains) else widths[-1]
            sizes += [(g, widths[i + 1] if i + 1 < len(chain) else last) for i, (g, _, _) in enumerate(chain)]
        first = chains["cmex10"][0]
        construction = copy.deepcopy(tables.HorizGlyphConstruction[horizontal.index(first[1].split(".")[0])])
        construction.GlyphAssembly = None
        template = construction.MathGlyphVariantRecord[0]
        construction.MathGlyphVariantRecord = []
        for glyph, measurement in sizes:
            record = copy.deepcopy(template)
            record.VariantGlyph, record.AdvanceMeasurement = glyph, measurement
            construction.MathGlyphVariantRecord.append(record)
        construction.VariantCount = len(sizes)
        horizontal.append(first[0])
        tables.HorizGlyphConstruction.append(construction)
        cmap[point] = first[0]
    # last, so that the glyphs made before them keep their ids
    for glyph, (source, family, code, point) in OWN_SIZED.items():
        sized_glyphs = []
        for suffix, size in SIZES:
            # a script glyph is drawn at the script scale-down: the 7 pt and 5 pt characters
            # in their own em are its box; across, the ink's extent, and up and down the
            # TFM's height and depth, which TeX places by (the slash's ink reaches past them,
            # and a script holding it would drop lower than TeX drops it)
            wd, ht, dp, _ = tfm(family + size)[code]
            x0, _, x1, _ = type1_ink(ink, family + size, code)
            box = (x0, -dp * 1000, x1, ht * 1000)
            add_glyph(font, glyph + suffix, round(wd * 1000), onto(font, source, box))
            sized_glyphs.append(glyph + suffix)
        cmap[point] = sized_glyphs[0]
        ssty[sized_glyphs[0]] = sized_glyphs[1:]
    tables = [t for t in font["cmap"].tables if t.isUnicode() and t.format in (4, 12)]
    assert not any(set(cmap) & set(t.cmap) for t in tables), "a private-use code point the font already maps"
    for table in tables:
        table.cmap.update(cmap)


def write_slots(path):
    """Every position of cmr10, cmmi10 and cmsy10 that change 6 does not correct, and of
    msam10 and msbm10 that change 12 does not, with why; a position with neither a character
    nor a reason stops the generator."""
    covered = {family: set(chars) for family, chars in TFM_CHARS.items()}
    reasons = dict(SLOTS)
    for family in AMS_CHARS:
        covered[family] = set(AMS_CHARS[family].values()) | set(AMS_TEXT.get(family, {}).values())
        reasons[family] = AMS_SLOTS[family]
    with open(path, "w") as f:
        f.write("# Palladion Math: the positions of cmr, cmmi and cmsy that change 6 does not correct, and\n"
                "# of msam and msbm that change 12 does not (make_palladion_math.py, SLOTS and AMS_SLOTS).\n"
                "# Columns: TFM family, octal position, reason.\n")
        for family in covered:
            for position in sorted(tfm(family + "10")):
                if position in covered[family]:
                    if position in reasons[family]:
                        sys.exit(f"make_palladion_math.py: {family} '{position:03o} has a character and a reason")
                    continue
                if position not in reasons[family]:
                    sys.exit(f"make_palladion_math.py: {family} '{position:03o} has no character and no reason")
                f.write(f"{family}\t{position:03o}\t{reasons[family][position]}\n")


def main(src, dst, record_path, kerns_path):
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
    rewind(font)

    ssty = variants(font)
    italics = {}
    for suffix, size in SIZES:
        metrics = tfm("cmmi" + size)
        level = [suffix for suffix, _ in SIZES].index(suffix)
        for position, code in CMMI.items():
            italics[sized(font, ssty, code)[level]] = round(metrics[position][3] * 1000)
    cmex = tfm("cmex10")
    italics.update({glyph: round(cmex[position][3] * 1000) for glyph, position in CMEX_ITALICS.items()})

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
    own_variants(font)

    ssty = {base: list(alts) for base, alts in ssty.items()}
    done = {}
    widths, rows = script_metrics(font, ssty, done)
    italics.update(widths)
    alphabet_italics, alphabet_rows = alphabet_metrics(font, ssty)
    italics.update(alphabet_italics)
    rows += alphabet_rows
    own_glyphs(font, ssty)
    ams_italics, ams_rows = ams_metrics(font, ssty, done)
    italics.update(ams_italics)
    rows += ams_rows
    set_ssty(font, ssty)
    sort_math(font)
    set_italics(font, italics)
    with open(record_path, "w") as f:
        f.write("# Palladion Math: the advances and italic corrections changes 6, 7, 11 and 12 set from the TFM files\n"
                "# (make_palladion_math.py; README-PalladionMath.txt). Columns: glyph, TFM family,\n"
                "# octal position, size (pt), old advance, new advance, 'new' for a variant made from\n"
                "# the 10 pt outline, old italic correction, new italic correction; 1/1000 em.\n")
        for row in rows:
            f.write("\t".join(str(x) if not isinstance(x, int) or i != 2 else f"{x:03o}" for i, x in enumerate(row)).rstrip("\t") + "\n")

    name = font["name"]
    for record in list(name.names):
        if record.nameID in NAMES:
            name.setName(NAMES[record.nameID], record.nameID, record.platformID, record.platEncID, record.langID)
    # Every identity-bearing record is renamed; only the notices may name the source.
    for record in name.names:
        if record.nameID not in NOTICES and any(n in record.toUnicode() for n in SOURCE_NAMES):
            sys.exit(f"make_palladion_math.py: name {record.nameID} is {record.toUnicode()!r}")
    cff = font["CFF "].cff
    cff.fontNames = [POSTSCRIPT]
    top = cff.topDictIndex[0]
    top.FullName = FAMILY + " Regular"
    top.FamilyName = FAMILY
    font.save(dst)
    write_operator_kerns(kerns_path)
    write_slots(os.path.join(os.path.dirname(os.path.abspath(record_path)), "PalladionMath-slots.tsv"))
    print(f"{dst}: sha256 {hashlib.sha256(open(dst, 'rb').read()).hexdigest()}")


if __name__ == "__main__":
    main(*sys.argv[1:5])
