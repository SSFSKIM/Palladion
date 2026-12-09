"""Write PalladionText-{Regular,Bold,Italic,BoldItalic}.otf: Latin Modern Roman 10 with the
kerning of Computer Modern's own text fonts (cmr10, cmbx10, cmti10, cmbxti10), the fonts
classic LaTeX sets text in, renamed as the GUST Font License requests
(README-PalladionText.txt). Also writes PalladionText-kerns.tsv, the pairs it wrote, which
the library's tests shape one by one, and those it left out.

usage: make_palladion_text.py [LATIN_MODERN_DIR] [OUT_DIR]

LATIN_MODERN_DIR defaults to $PALLADION_LATIN_MODERN, the unpacked archive that
deps.d/k3.lock pins (GUST's lm2.004otf.zip); OUT_DIR to this directory. Needs fontTools
and TeX Live's tftopl and kpsewhich, which read the four TFM files (hashes below). Each
face's GPOS `kern` lookup is replaced by one PairPos lookup of exactly the kerns of its TFM
lig/kern program: the first instruction for a pair wins, as in TeX, so a pair TeX
ligatures is not kerned. Characters are OT1-encoded and mapped to Unicode; the stroke of
Polish l ('040) has no character of its own and its two kerns are left out. The middle
dot (U+00B7) is narrowed to a period's width with its ink centred (centre_middle_dot).
Nothing else changes but the names. The output is reproducible (no timestamp is written).
"""
import hashlib
import os
import re
import subprocess
import sys

import fontTools.subset  # noqa: F401  (adds prune_lookups to the GPOS table)
from fontTools.otlLib.builder import PairPosBuilder, buildValue
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.t2CharStringPen import T2CharStringPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont

# style: (Latin Modern file, its sha256, TFM, the TFM's sha256 in TeX Live 2026)
FACES = {
    "Regular": ("lmroman10-regular.otf", "1aa18cfefa58132c52ce5de70db1fd1154201c19cd2b2cdaffba4906a33e6852",
                "cmr10", "87f2d8981927644cbecaf3d639e96e348ea4e7be49d8804468bd8ba9ff3f5244"),
    "Bold": ("lmroman10-bold.otf", "102fe06c430a8b681b2bf6876b7cd967ae4d47b4b6b41d915eb7913b726d9fb1",
             "cmbx10", "ae296e8e41b2b0f73e9a17fdc42c743b9ddcc58d23c30acaa3411206f7824780"),
    "Italic": ("lmroman10-italic.otf", "c1fce25075567bb8dbf2151658c3b442690041db17a2d49fc9e55905ea5b7169",
               "cmti10", "46a66e937f809c4fbe317947b583a14b408aca41ecb835eca3be46391190432a"),
    "BoldItalic": ("lmroman10-bolditalic.otf", "c37a28eed7a6e03f792b98b5e5f637b2fcda378bb4855f99284f1a88fe35f124",
                   "cmbxti10", "2ba218c04e402c9d013cf5e36ffffe6ae420c1f2192291606405ef9f3f86df70"),
}
STYLE_NAMES = {"Regular": "Regular", "Bold": "Bold", "Italic": "Italic", "BoldItalic": "Bold Italic"}
FAMILY = "Palladion Text"
NOTICES = {0, 13, 14}  # name records: copyright, licence, licence URL
SOURCE_NAMES = ("LM Roman", "LMRoman", "Latin Modern")

# OT1 positions that kern in these fonts, to Unicode text (ff is the ligature f+f)
OT1 = {0o013: "ff", 0o041: "!", 0o047: "’", 0o051: ")", 0o054: ",", 0o056: ".", 0o077: "?", 0o135: "]"}
OT1.update({c: chr(c) for c in [*range(0x30, 0x3A), *range(0x41, 0x5B), *range(0x61, 0x7B)]})
UNMAPPED = {0o040}  # the stroke of \l and \L


def sha256(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def tfm_kerns(tfm):
    """{(left, right): kern in 1/1000 em} from tftopl's LIGTABLE: each label's program runs
    to STOP (labels share tails), SKIP n skips n instructions, the first instruction that
    names a right character decides the pair, and only KRN instructions kern."""
    pl = subprocess.run(["tftopl", tfm], capture_output=True, text=True, check=True).stdout
    body = pl[pl.index("(LIGTABLE"):].split("\n")[1:]
    prog = []
    for line in body:
        line = line.strip()
        if line == ")":
            break
        m = re.fullmatch(r"\((\S+)\s*(.*)\)", line)
        prog.append((m.group(1), m.group(2).split()))

    def code(kind, value):
        return int(value, 8) if kind == "O" else ord(value)

    kerns = {}
    for i, (op, arg) in enumerate(prog):
        if op != "LABEL" or arg == ["BOUNDARYCHAR"]:
            continue
        left, decided, j = code(*arg), set(), i + 1
        while j < len(prog) and prog[j][0] != "STOP":
            o, a = prog[j]
            if o == "SKIP":
                j += 1 + int(a[1])
                continue
            if o != "LABEL":
                right = code(a[0], a[1])
                if right not in decided:
                    decided.add(right)
                    if o == "KRN":
                        kerns[(left, right)] = round(float(a[3]) * 1000)
            j += 1
    return kerns


def glyph(font, text):
    """The glyph Latin Modern shapes `text` to: a character's, or ff's ligature."""
    if len(text) == 1:
        return font.getBestCmap()[ord(text)]
    assert text == "ff" and "f_f" in font.getGlyphOrder()
    return "f_f"


# The middle dot's advance, in 1/1000 em, in every style: cmr10's period and the
# 0.278 em C3 chose for symbols in running text (Latin Modern's is a figure-wide 778-894).
MIDDLE_DOT_ADVANCE = 278


def centre_middle_dot(font):
    """U+00B7 advances MIDDLE_DOT_ADVANCE with its ink centred in it: the outline moves
    by a whole number of units, and its charstring is written again (without hints)."""
    name = font.getBestCmap()[0xB7]
    glyphs = font.getGlyphSet()
    bounds = BoundsPen(glyphs)
    glyphs[name].draw(bounds)
    x0, _, x1, _ = bounds.bounds
    dx = round(MIDDLE_DOT_ADVANCE / 2 - (x0 + x1) / 2)
    cff = font["CFF "].cff
    top = cff.topDictIndex[0]
    private = top.Private
    width = None if MIDDLE_DOT_ADVANCE == private.defaultWidthX else MIDDLE_DOT_ADVANCE - private.nominalWidthX
    pen = T2CharStringPen(width, glyphs)
    glyphs[name].draw(TransformPen(pen, (1, 0, 0, 1, dx, 0)))
    charstrings = top.CharStrings
    charstrings[name] = pen.getCharString(private, cff.GlobalSubrs)
    font["hmtx"][name] = (MIDDLE_DOT_ADVANCE, round(x0) + dx)


def build(lm_dir, out_dir, style, tsv):
    src, src_sha, tfm_name, tfm_sha = FACES[style]
    path = os.path.join(lm_dir, src)
    if sha256(path) != src_sha:
        sys.exit(f"make_palladion_text.py: {path} has sha256 {sha256(path)}, expected {src_sha}")
    tfm = subprocess.run(["kpsewhich", tfm_name + ".tfm"], capture_output=True, text=True, check=True).stdout.strip()
    if sha256(tfm) != tfm_sha:
        sys.exit(f"make_palladion_text.py: {tfm} has sha256 {sha256(tfm)}, expected {tfm_sha}")
    font = TTFont(path, recalcTimestamp=False)
    program = tfm_kerns(tfm)
    kerns = {(l, r): v for (l, r), v in program.items() if not {l, r} & UNMAPPED}
    for (l, r), v in sorted(program.items()):
        if {l, r} & UNMAPPED:
            tsv.append(f"#omitted\t{style}\t{l:03o}\t{r:03o}\t{v}")

    builder = PairPosBuilder(font, None)
    for (l, r), v in sorted(kerns.items()):
        builder.addGlyphPair(None, glyph(font, OT1[l]), buildValue({"XAdvance": v}), glyph(font, OT1[r]), None)
        tsv.append(f"{style}\t{OT1[l]}\t{OT1[r]}\t{v}")
    gpos = font["GPOS"]
    lookups = gpos.table.LookupList
    lookups.Lookup.append(builder.build())
    lookups.LookupCount = len(lookups.Lookup)
    for record in gpos.table.FeatureList.FeatureRecord:
        if record.FeatureTag == "kern":
            record.Feature.LookupListIndex = [lookups.LookupCount - 1]
            record.Feature.LookupCount = 1
    gpos.prune_lookups()
    centre_middle_dot(font)

    postscript = f"PalladionText-{style}"
    full = f"{FAMILY} {STYLE_NAMES[style]}"
    names = {
        1: FAMILY,
        2: STYLE_NAMES[style],
        3: f"{postscript};2.004",
        4: full,
        5: "Version 2.004; Palladion: Computer Modern's kerns",
        6: postscript,
        16: FAMILY,
        17: STYLE_NAMES[style],
        18: full,
    }
    for record in list(font["name"].names):
        if record.nameID in names:
            font["name"].setName(names[record.nameID], record.nameID, record.platformID, record.platEncID, record.langID)
    # Every identity-bearing record is renamed; only the notices may name the source.
    for record in font["name"].names:
        if record.nameID not in NOTICES and any(n in record.toUnicode() for n in SOURCE_NAMES):
            sys.exit(f"make_palladion_text.py: {style} name {record.nameID} is {record.toUnicode()!r}")
    cff = font["CFF "].cff
    cff.fontNames = [postscript]
    top = cff.topDictIndex[0]
    top.FullName = f"{FAMILY} {STYLE_NAMES[style]}"
    top.FamilyName = FAMILY
    dst = os.path.join(out_dir, postscript + ".otf")
    font.save(dst)
    print(f"{dst}: {len(kerns)} pairs from {tfm_name}, sha256 {sha256(dst)}")


def main(argv):
    lm_dir = argv[0] if argv else os.environ.get("PALLADION_LATIN_MODERN") or sys.exit(__doc__)
    out_dir = argv[1] if len(argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    tsv = ["# style\tleft\tright\tkern (1/1000 em), written by make_palladion_text.py",
           "# '#omitted' rows: TFM pairs not written (style, octal OT1 codes, kern), those of '040"]
    for style in FACES:
        build(lm_dir, out_dir, style, tsv)
    with open(os.path.join(out_dir, "PalladionText-kerns.tsv"), "w", encoding="utf-8") as f:
        f.write("\n".join(tsv) + "\n")


if __name__ == "__main__":
    main(sys.argv[1:])
