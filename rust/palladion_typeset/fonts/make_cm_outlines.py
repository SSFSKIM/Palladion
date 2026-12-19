"""Write cm-outlines.bin: Computer Modern's own Type 1 outlines (the AMS's BlueSky fonts, as
TeX Live ships them) for every glyph cm-glyphs.tsv pairs with a Computer Modern character,
placed in the glyph's em as LaTeX places the character, and the pieces of TeX's extensible
delimiters. The library draws these outlines in place of the faces' own (src/cm.rs).

usage: make_cm_outlines.py [--check]

An outline is the character's path as FreeType decomposes it, unscaled (1000 units to the
em, integer), which is the path dvisvgm writes for the character (Manim's
latex -> dvisvgm -> SVG import): its contours in the font's order, each from its first
point in the font's direction, a cubic per curve, a line per line, and a line back to the
start where the contour ends elsewhere. --check runs latex and dvisvgm with Manim's options
over every character the table holds and compares each path dvisvgm writes with the
table's, point for point, to dvisvgm's six decimals.

Placement (cm-glyphs.tsv pairs a glyph with a character; the library keeps laying the
glyph out by the face's metrics and ink, so the character goes where LaTeX would put it
relative to that layout):
- a character set at its reference point (letters, digits, symbols, text) keeps its
  coordinates;
- a delimiter size or a large operator (cmex), which TeX centres on the axis by its TFM
  height and depth where the layout centres the face's ink, moves up by the ink's centre
  less the box's;
- a radical sign, whose box top TeX puts at the rule's top where the layout puts the ink's
  top, moves up by the ink's top less the box's;
- a math accent keeps the ink centre of the face's accent glyph.

Fit: the layout keeps the face's metrics, so a character is drawn only where it fits the
box the layout reserves for its glyph, and the glyph keeps the face's outline otherwise:
- its ink overhangs that box (the advance, or the face's own ink where wider) by at most
  FIT on either side, so it meets no neighbour the face's glyph would not;
- a radical sign has the face glyph's height, so it fills the layout's size and its top
  meets the rule; the face's variants are drawn with TeX's sign of the same height
  (cmex10's '160-'163), whichever probe paired them, and a size TeX lacks keeps the face;
- \\mathbb and \\mathcal reach letters only for A-Z: msbm's and cmsy's other slots are
  unrelated symbols LaTeX sets in their place.

Needs fontTools and freetype-py, and TeX Live's kpsewhich and tftopl (latex and dvisvgm for
--check). The output is reproducible.
"""
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile

import freetype
from fontTools.pens.boundsPen import BoundsPen
from fontTools.ttLib import TTFont

HERE = os.path.dirname(os.path.abspath(__file__))
FACES = ("PalladionMath-Regular", "PalladionText-Regular", "PalladionText-Bold", "PalladionText-Italic",
         "PalladionText-BoldItalic")
MOVE, LINE, CUBIC, CLOSE = 0, 1, 3, 4
MAGIC = b"PLDCM\x00\x01\x00"
# TeX's extensible delimiters (cmex10's VARCHAR recipes, The TeXbook appendix F): the
# character the library assembles, and the recipe's top, middle, bottom and repeated piece.
RECIPES = {
    "(": (0o060, None, 0o100, 0o102), ")": (0o061, None, 0o101, 0o103),
    "[": (0o062, None, 0o064, 0o066), "]": (0o063, None, 0o065, 0o067),
    "{": (0o070, 0o074, 0o072, 0o076), "}": (0o071, 0o075, 0o073, 0o076),
    "⌊": (None, None, 0o064, 0o066), "⌋": (None, None, 0o065, 0o067),
    "⌈": (0o062, None, None, 0o066), "⌉": (0o063, None, None, 0o067),
    "|": (None, None, None, 0o014), "∣": (None, None, None, 0o014),
    "‖": (None, None, None, 0o015), "∥": (None, None, None, 0o015),
    "√": (0o166, None, 0o164, 0o165),
}


# Glyphs that TeX builds from several characters: `|` and `\\|` at \\big's 1.2 em are two
# repeats of cmex10's '014 and '015 stacked (VARCHAR REP alone), which Palladion Math draws as
# one variant (make_palladion_math.py, change 4). Pieces top first, as TeX ships them.
COMPOSITES = {"divides.v1": ("cmex10", (0o014, 0o014)), "parallel.v1": ("cmex10", (0o015, 0o015))}
# The fit (module docstring): the most a character's ink may overhang its glyph's box, in em
# (about a sidebearing), and how near a radical's height must be to the face glyph's.
FIT = 0.05
RADICAL_FIT = 0.02
RADICAL_VARIANT = re.compile(r"radical\.v\d+")
TEX_RADICALS = ("cmex10", (0o160, 0o161, 0o162, 0o163))
LETTERS_ONLY_UPPER = re.compile(r"\\math(?:bb|cal)\{(?![A-Z]\})")


def kpse(name):
    return subprocess.run(["kpsewhich", name], capture_output=True, text=True, check=True).stdout.strip()


def tfm(font):
    """{position: (CHARWD, CHARHT, CHARDP)} of a TFM file, in its design size's em."""
    pl = subprocess.run(["tftopl", kpse(font + ".tfm")], capture_output=True, text=True, check=True).stdout
    out = {}
    for m in re.finditer(r"^\(CHARACTER (?:C (\S)|O ([0-7]+))\n((?:   .*\n)*)", pl, re.M):
        code = ord(m.group(1)) if m.group(1) else int(m.group(2), 8)
        dims = [re.search(k + r" R (-?[\d.]+)", m.group(3)) for k in ("CHARWD", "CHARHT", "CHARDP")]
        out[code] = tuple(float(d.group(1)) if d else 0.0 for d in dims)
    return out


class Type1:
    """A Type 1 font of TeX Live, read through FreeType as dvisvgm reads it."""

    def __init__(self, name):
        self.name, self.path = name, kpse(name + ".pfb")
        self.sha256 = hashlib.sha256(open(self.path, "rb").read()).hexdigest()
        self.face = freetype.Face(self.path)
        self.face.set_charmap(next(c for c in self.face.charmaps if c.encoding_name == "FT_ENCODING_ADOBE_CUSTOM"))
        assert self.face.units_per_EM == 1000, name
        self.metrics = tfm(name)

    def outline(self, code):
        """(verbs, points) in font units, y up: the decomposition dvisvgm traces."""
        self.face.load_char(code, freetype.FT_LOAD_NO_SCALE)
        verbs, points = [], []

        def add(verb, *ps):
            verbs.append(verb)
            for p in ps:
                points.extend((p.x, p.y))

        def move(p, _):
            if verbs:
                verbs.append(CLOSE)
            add(MOVE, p)

        self.face.glyph.outline.decompose(
            None, move_to=move, line_to=lambda p, _: add(LINE, p),
            conic_to=lambda a, p, _: sys.exit(f"{self.name}: a quadratic segment"),
            cubic_to=lambda a, b, p, _: add(CUBIC, a, b, p))
        if verbs:
            verbs.append(CLOSE)
        assert all(-32768 <= v < 32768 for v in points)
        return verbs, points


def ink(points):
    xs, ys = points[0::2], points[1::2]
    return (min(xs), min(ys), max(xs), max(ys)) if xs else None


def face_boxes():
    """{face: (glyph order, {gid: ink box in em}, {gid: advance in em})}."""
    out = {}
    for face in FACES:
        font = TTFont(os.path.join(HERE, face + ".otf"))
        gs, order, upem = font.getGlyphSet(), font.getGlyphOrder(), font["head"].unitsPerEm
        boxes, hmtx = {}, font["hmtx"]
        advances = {gid: hmtx[name][0] / upem for gid, name in enumerate(order)}
        for gid, name in enumerate(order):
            pen = BoundsPen(gs)
            gs[name].draw(pen)
            if pen.bounds:
                boxes[gid] = tuple(v / upem for v in pen.bounds)
        out[face] = (order, boxes, advances)
    return out


def policy(face, font, code):
    """How LaTeX places the character relative to the face's glyph (module docstring)."""
    family = re.sub(r"\d+$", "", font)
    if face != "PalladionMath-Regular":
        return "origin"
    if (family == "cmr" and code in (0o022, 0o023, 0o024, 0o025, 0o026, 0o027, 0o030, 0o136, 0o137, 0o176, 0o177)
            or family == "cmmi" and code in (0o176, 0o177) or family == "cmex" and 0o142 <= code <= 0o147):
        return "accent"
    if family == "cmex" and 0o160 <= code <= 0o163 or family == "cmsy" and code == 0o160:
        return "top"
    if family == "cmex":
        return "axis"
    return "origin"


def offset(rule, ncm, char_ink, dims):
    """(dx, dy) in em moving the character's outline (font units / 1000) into the glyph."""
    if rule == "origin" or ncm is None:
        return 0.0, 0.0
    _, h, d = dims
    if rule == "axis":
        return 0.0, (ncm[1] + ncm[3]) / 2 - (h - d) / 2
    if rule == "top":
        return 0.0, ncm[3] - h
    cx, cy = (char_ink[0] + char_ink[2]) / 2000, (char_ink[1] + char_ink[3]) / 2000
    return (ncm[0] + ncm[2]) / 2 - cx, (ncm[1] + ncm[3]) / 2 - cy


def read_pairs():
    rows = []
    for line in open(os.path.join(HERE, "cm-glyphs.tsv")):
        if line.startswith("#"):
            continue
        face, gid, font, code, probe = line.rstrip("\n").split("\t", 4)
        rows.append((face, int(gid), font, int(code, 8), probe))
    return rows


def misfit(rule, ncm, advance, char_ink, dims, dx, probe):
    """Why the character does not fit the glyph (module docstring, Fit), or None."""
    if LETTERS_ONLY_UPPER.search(probe):
        return "\\mathbb and \\mathcal have letters for A-Z alone"
    if rule == "accent" or ncm is None or char_ink is None:
        return None
    if rule == "top" and abs(dims[1] + dims[2] - (ncm[3] - ncm[1])) > RADICAL_FIT:
        return f"a radical {dims[1] + dims[2]:.3f} em tall for one {ncm[3] - ncm[1]:.3f} em"
    over = max(min(ncm[0], 0.0) - (char_ink[0] / 1000 + dx), char_ink[2] / 1000 + dx - max(ncm[2], advance))
    if over > FIT:
        return f"its ink overhangs the glyph's box by {over:.3f} em"
    return None


def build():
    pairs = read_pairs()
    boxes = face_boxes()
    fonts, outlines, index = {}, [], {}

    def outline_of(font, code):
        if font not in fonts:
            fonts[font] = Type1(font)
        if (font, code) not in index:
            verbs, points = fonts[font].outline(code)
            index[(font, code)] = len(outlines)
            outlines.append((font, code, verbs, points))
        return index[(font, code)]

    glyphs, skipped, found = [], [], {}
    order = boxes["PalladionMath-Regular"][0]

    def add(face, gid, font, code, probe):
        if font not in found:
            found[font] = bool(subprocess.run(["kpsewhich", font + ".pfb"], capture_output=True, text=True).stdout.strip())
        if not found[font]:
            skipped.append(f"{face} {gid}: {font} has no Type 1 font in TeX Live")
            return
        if font not in fonts:
            fonts[font] = Type1(font)
        char_ink, dims = ink(fonts[font].outline(code)[1]), fonts[font].metrics.get(code, (0, 0, 0))
        rule, ncm = policy(face, font, code), boxes[face][1].get(gid)
        dx, dy = offset(rule, ncm, char_ink, dims)
        why = misfit(rule, ncm, boxes[face][2][gid], char_ink, dims, dx, probe)
        if why:
            skipped.append(f"{face} {gid} ({boxes[face][0][gid]}) keeps the face's outline for {font} {code:03o}: {why}")
            return
        glyphs.append((FACES.index(face), gid, [(outline_of(font, code), dx, dy)]))

    for face, gid, font, code, probe in pairs:
        if face == "PalladionMath-Regular" and RADICAL_VARIANT.fullmatch(order[gid]):
            continue  # drawn by height, below
        add(face, gid, font, code, probe)
    # the face's radical variants: TeX's sign of the same height, if TeX has one
    font, codes = TEX_RADICALS
    if font not in fonts:
        fonts[font] = Type1(font)
    for gid, name in enumerate(order):
        if RADICAL_VARIANT.fullmatch(name):
            box = boxes["PalladionMath-Regular"][1][gid]
            sized = [c for c in codes if abs(sum(fonts[font].metrics[c][1:]) - (box[3] - box[1])) <= RADICAL_FIT]
            if sized:
                add("PalladionMath-Regular", gid, font, sized[0], "")
            else:
                skipped.append(f"PalladionMath-Regular {gid} ({name}) keeps the face's outline: TeX has no radical "
                               f"{box[3] - box[1]:.3f} em tall")
    for name, (font, codes) in COMPOSITES.items():
        gid = order.index(name)
        pieces = [outline_of(font, c) for c in codes]
        dims = [fonts[font].metrics[c] for c in codes]
        # the stack's box: the top piece's height, the rest below it
        h = dims[0][1]
        d = sum(x[1] + x[2] for x in dims) - h
        _, dy = offset("axis", boxes["PalladionMath-Regular"][1][gid], None, (0, h, d))
        y, placed = 0.0, []
        for p, (_, ph, pd) in zip(pieces, dims):
            y -= ph if placed else 0.0
            placed.append((p, 0.0, dy + y))
            y -= pd
        glyphs.append((0, gid, placed))
    recipes = []
    for ch, pieces in RECIPES.items():
        recipes.append((ord(ch), [None if c is None else outline_of("cmex10", c) for c in pieces]))
    return fonts, outlines, glyphs, recipes, skipped


def write(path, fonts, outlines, glyphs, recipes):
    names = sorted(fonts)
    out = bytearray(MAGIC)
    out += struct.pack("<I", len(names))
    for n in names:
        out += struct.pack("<B", len(n)) + n.encode()
    out += struct.pack("<I", len(outlines))
    for font, code, verbs, points in outlines:
        dims = fonts[font].metrics.get(code, (0.0, 0.0, 0.0))
        out += struct.pack("<BBHH3f", names.index(font), code, len(verbs), len(points) // 2, *dims)
        out += bytes(verbs) + struct.pack(f"<{len(points)}h", *points)
    out += struct.pack("<I", len(glyphs))
    for face, gid, pieces in sorted(glyphs):
        out += struct.pack("<BHB", face, gid, len(pieces))
        for i, dx, dy in pieces:
            out += struct.pack("<Iff", i, dx, dy)
    out += struct.pack("<I", len(recipes))
    none = 0xFFFFFFFF
    for ch, pieces in recipes:
        out += struct.pack("<I4I", ch, *(none if p is None else p for p in pieces))
    open(path, "wb").write(bytes(out))
    return hashlib.sha256(bytes(out)).hexdigest()


# --check -------------------------------------------------------------------------------
TOK = re.compile(r"[MLHVCSZmlhvcsz]|-?(?:\d+\.?\d*|\.\d+)")


def svg_path(d):
    """Absolute (verbs, points) of a dvisvgm glyph path (its M L H V C S Z), y down."""
    toks, i = TOK.findall(d), 0
    verbs, pts, cur, start, prev = [], [], (0.0, 0.0), (0.0, 0.0), None
    cmd = None
    while i < len(toks):
        if toks[i].isalpha():
            cmd = toks[i]
            i += 1
            if cmd in "Zz":
                verbs.append(CLOSE)
                cur, prev = start, None
                continue
        assert cmd.isupper(), f"relative command {cmd}"
        n = {"M": 2, "L": 2, "H": 1, "V": 1, "C": 6, "S": 4}[cmd]
        v = [float(t) for t in toks[i:i + n]]
        i += n
        if cmd == "M":
            if verbs and verbs[-1] != CLOSE:
                verbs.append(CLOSE)
            verbs.append(MOVE)
            cur = start = (v[0], v[1])
            pts.append(cur)
            prev = None
            cmd = "L"
        elif cmd in "LHV":
            cur = (v[0], v[1]) if cmd == "L" else (v[0], cur[1]) if cmd == "H" else (cur[0], v[0])
            verbs.append(LINE)
            pts.append(cur)
            prev = None
        else:
            if cmd == "S":
                c1 = (2 * cur[0] - prev[0], 2 * cur[1] - prev[1]) if prev else cur
                c2, end = (v[0], v[1]), (v[2], v[3])
            else:
                c1, c2, end = (v[0], v[1]), (v[2], v[3]), (v[4], v[5])
            verbs.append(CUBIC)
            pts += [c1, c2, end]
            prev, cur = c2, end
    if verbs and verbs[-1] != CLOSE:
        verbs.append(CLOSE)
    return verbs, pts


def check(fonts, outlines):
    """Every outline against dvisvgm's path for its character, Manim's options; returns
    the number of characters that differ."""
    by_font = {}
    for font, code, verbs, points in outlines:
        by_font.setdefault(font, []).append((code, verbs, points))
    names = sorted(by_font)
    bad = 0
    with tempfile.TemporaryDirectory() as work:
        with open(os.path.join(work, "c.tex"), "w") as f:
            f.write("\\documentclass{article}\n\\begin{document}\n")
            for n in names:
                # each character boxed alone: TeX would make a ligature of ?` and !`
                codes = "".join(f"\\hbox{{\\char{c}}}" for c, _, _ in by_font[n])
                f.write(f"\\setbox0=\\hbox{{\\font\\x={n} \\x {codes}}}\\shipout\\copy0\n")
            f.write("\\end{document}\n")
        subprocess.run(["latex", "-interaction=nonstopmode", "c.tex"], cwd=work, capture_output=True, check=True)
        for page, n in enumerate(names, 1):
            svg = os.path.join(work, f"c-{page}.svg")
            # Manim's command (manim/utils/tex_file_writing.py, convert_to_svg)
            subprocess.run(["dvisvgm", f"--page={page}", "--no-fonts", "--verbosity=0", f"--output={svg}",
                            "c.dvi"], cwd=work, check=True)
            defs = dict((int(c), d) for c, d in re.findall(r"<path id='g\d+-(\d+)' d='([^']*)'", open(svg).read()))
            # the design size, from the TFM header (cmr17's is 17.28pt)
            size = struct.unpack(">I", open(kpse(n + ".tfm"), "rb").read()[28:32])[0] / 2**20
            s = size * 72 / 72.27 / 1000
            for code, verbs, points in by_font[n]:
                if not verbs:
                    continue
                want_v, want_p = svg_path(defs.get(code, ""))
                got = [(points[k] * s, -points[k + 1] * s) for k in range(0, len(points), 2)]
                err = max((max(abs(a[0] - b[0]), abs(a[1] - b[1])) for a, b in zip(got, want_p)), default=0)
                if want_v != verbs or len(got) != len(want_p) or err > 1.5e-6:
                    bad += 1
                    print(f"{n} '{code:03o}: dvisvgm {len(want_v)} verbs, table {len(verbs)}; max error {err:.2e} pt",
                          file=sys.stderr)
    return bad


def main(argv):
    fonts, outlines, glyphs, recipes, skipped = build()
    for s in skipped:
        print("skipped:", s, file=sys.stderr)
    if "--check" in argv:
        bad = check(fonts, outlines)
        print(f"{len(outlines)} characters checked against dvisvgm, {bad} differ")
        return 1 if bad else 0
    digest = write(os.path.join(HERE, "cm-outlines.bin"), fonts, outlines, glyphs, recipes)
    with open(os.path.join(HERE, "cm-fonts.tsv"), "w") as f:
        f.write("# The Type 1 fonts cm-outlines.bin is read from (make_cm_outlines.py), as TeX Live 2026 ships\n"
                "# them (amsfonts' BlueSky Computer Modern, AMS symbols and Euler). Columns: font, sha256.\n")
        for n in sorted(fonts):
            f.write(f"{n}\t{fonts[n].sha256}\n")
    print(f"cm-outlines.bin: {len(outlines)} outlines, {len(glyphs)} glyphs, {len(recipes)} recipes; sha256 {digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
