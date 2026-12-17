"""Write the text fonts a Tex paragraph is set in (src/tfm.rs): cm-tfm.bin, the TFM files of
the Computer Modern fonts LaTeX's OT1 encoding loads for text (and of the math fonts whose
metrics the math layout reads, MATH_FONTS: rule 14's kerns, an accent's skew, from a
character's kern with the font's skew character, and the x-height of an accent's font),
byte for byte as TeX Live ships them, and cm-text-outlines.bin, every character of the text
fonts as dvisvgm draws it.

usage: make_cm_text.py [--check]

cm-tfm.bin holds each TFM file unmodified (Knuth's terms, LICENSE-Knuth-CM.txt): the library
reads widths, heights, depths, italic corrections, the ligature and kern programs and the
font parameters from them as TeX does, so a text glyph lands where the DVI puts it.

cm-text-outlines.bin holds, for each of those fonts, every character's outline in font
units (1000 to the font's design size, integers, y up), FreeType's unscaled decomposition
of the font's Type 1 file, which is the path dvisvgm writes (make_cm_outlines.py's Type1).
--check runs latex and dvisvgm with Manim's options over every character and compares
each path dvisvgm writes with the table's, point for point.

The fonts are those LaTeX's ot1cmr.fd and ot1cmtt.fd name at the 10pt class's sizes (5 to
24.88pt): cmr, cmbx, cmti, cmbxti, cmsl, cmbxsl, cmcsc and cmtt at their design sizes. The
math fonts (TFM files alone, their outlines being cm-outlines.bin's) are the letters and
symbol fonts fontmath.ltx, amsmath and \boldsymbol load at 5, 7 and 10 pt, cmex, and msbm
(whose wide accents amsfonts.sty takes).

Needs fontTools and freetype-py, and TeX Live's kpsewhich (latex and dvisvgm for --check).
The output is reproducible.
"""
import hashlib
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from make_cm_outlines import Type1, check, kpse  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = (
    "cmr5", "cmr6", "cmr7", "cmr8", "cmr9", "cmr10", "cmr12", "cmr17",
    "cmbx5", "cmbx6", "cmbx7", "cmbx8", "cmbx9", "cmbx10", "cmbx12",
    "cmti7", "cmti8", "cmti9", "cmti10", "cmti12",
    "cmbxti10",
    "cmsl8", "cmsl9", "cmsl10", "cmsl12",
    "cmbxsl10",
    "cmcsc10",
    "cmtt8", "cmtt9", "cmtt10", "cmtt12",
)
# The math fonts whose TFM files the math layout reads, their characters being drawn from
# cm-outlines.bin (so they have no outlines here): \mathsf's cmss10 and \boldsymbol's cmmib
# for TeX's rule 14 (src/cm.rs, `tex_pair`), and the letters, symbol and extension fonts and
# msbm for an accent's skew and its font's x-height (`tex_char`).
MATH_FONTS = ("cmss10", "cmmi5", "cmmi7", "cmmi10", "cmmib5", "cmmib7", "cmmib10", "cmsy5", "cmsy7", "cmsy10",
              "cmbsy5", "cmbsy7", "cmbsy10", "cmex7", "cmex10", "msbm5", "msbm7", "msbm10")
TFM_MAGIC = b"PLDTFM\x00\x01"
OUTLINE_MAGIC = b"PLDCMT\x00\x01"


def tfm_codes(data):
    """The character codes a TFM file defines (a non-zero width index)."""
    lh, bc, ec = struct.unpack(">HHH", data[2:8])
    base = 24 + 4 * lh
    return [bc + i for i in range(ec - bc + 1) if data[base + 4 * i] != 0]


def build():
    tfms, outlines, fonts = {}, [], {}
    for name in FONTS:
        data = open(kpse(name + ".tfm"), "rb").read()
        tfms[name] = data
        font = Type1(name)
        fonts[name] = font
        for code in tfm_codes(data):
            verbs, points = font.outline(code)
            outlines.append((name, code, verbs, points))
    for name in MATH_FONTS:
        tfms[name] = open(kpse(name + ".tfm"), "rb").read()
    return tfms, outlines, fonts


def write_tfm(path, tfms):
    out = bytearray(TFM_MAGIC) + struct.pack("<I", len(tfms))
    for name, data in tfms.items():
        out += struct.pack("<B", len(name)) + name.encode() + struct.pack("<I", len(data)) + data
    open(path, "wb").write(bytes(out))
    return hashlib.sha256(bytes(out)).hexdigest()


def write_outlines(path, outlines):
    names = list(FONTS)
    out = bytearray(OUTLINE_MAGIC) + struct.pack("<I", len(names))
    for n in names:
        out += struct.pack("<B", len(n)) + n.encode()
    out += struct.pack("<I", len(outlines))
    for font, code, verbs, points in outlines:
        out += struct.pack("<BBHH", names.index(font), code, len(verbs), len(points) // 2)
        out += bytes(verbs) + struct.pack(f"<{len(points)}h", *points)
    open(path, "wb").write(bytes(out))
    return hashlib.sha256(bytes(out)).hexdigest()


def main(argv):
    tfms, outlines, fonts = build()
    if "--check" in argv:
        bad = check(fonts, outlines)
        print(f"{len(outlines)} characters checked against dvisvgm, {bad} differ")
        return 1 if bad else 0
    a = write_tfm(os.path.join(HERE, "cm-tfm.bin"), tfms)
    b = write_outlines(os.path.join(HERE, "cm-text-outlines.bin"), outlines)
    with open(os.path.join(HERE, "cm-text-fonts.tsv"), "w") as f:
        f.write("# The files cm-tfm.bin and cm-text-outlines.bin are read from (make_cm_text.py), as TeX Live\n"
                "# 2026 ships them. Columns: font, sha256 of its TFM file, sha256 of its Type 1 file (- for a\n"
                "# math font, whose TFM file alone is bundled).\n")
        for n in FONTS:
            f.write(f"{n}\t{hashlib.sha256(tfms[n]).hexdigest()}\t{fonts[n].sha256}\n")
        for n in MATH_FONTS:
            f.write(f"{n}\t{hashlib.sha256(tfms[n]).hexdigest()}\t-\n")
    print(f"cm-tfm.bin: {len(tfms)} fonts, sha256 {a}")
    print(f"cm-text-outlines.bin: {len(outlines)} outlines, sha256 {b}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
