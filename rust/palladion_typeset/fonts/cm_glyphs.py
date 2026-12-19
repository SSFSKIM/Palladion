"""Pair each glyph the library draws with the Computer Modern character LaTeX sets for the
same input: writes cm-glyphs.tsv, which make_cm_outlines.py reads.

usage: cm_glyphs.py PLD_TYPESET_CORPUS cm-glyphs.tsv

A probe is a short piece of LaTeX math (a symbol, an alphabet letter, a delimiter at a
size, a text character) in one style. LaTeX typesets every probe under Manim's preamble
(article instead of standalone, which loads the same fonts), each probe shipped out as its
own page, and `dvitype` lists the characters each page sets: font, position and place.
The library typesets the same probes (`pld-typeset-corpus items`). A probe pairs its
glyphs when both sides set the same number of characters, matched in order of place; a
glyph met at several scales keeps the pairing of the largest (the design its metrics
are; a script-size use of a glyph without a script variant is drawn from that design
scaled, as its advance is). A glyph paired with two characters at one scale is reported
and left out. Needs TeX Live (latex, dvitype) on PATH.
"""
import collections
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
PREAMBLE = r"""\documentclass{article}
\usepackage[english]{babel}
\usepackage{amsmath}
\usepackage{amssymb}
\begin{document}
"""
# style: (LaTeX wrapper, the library's wrapper); the library sets a math body in display
# style, as Manim's MathTex (align*) does
STYLES = {
    "D": (r"\displaystyle {}", "{}"),
    "T": (r"\textstyle {}", r"\textstyle {}"),
    "S": (r"\displaystyle {{}}_{{{}}}", "{{}}_{{{}}}"),
    "SS": (r"\displaystyle {{}}_{{{{}}_{{{}}}}}", "{{}}_{{{{}}_{{{}}}}}"),
}
ALPHABETS = ("mathbf", "mathbb", "mathcal", "mathfrak", "mathsf", "mathtt", "mathit", "mathrm",
             "boldsymbol", "mathnormal")
UPPER = [chr(c) for c in range(0x41, 0x5B)]
LOWER = [chr(c) for c in range(0x61, 0x7B)]
DIGITS = [chr(c) for c in range(0x30, 0x3A)]
GREEK = ("Gamma Delta Theta Lambda Xi Pi Sigma Upsilon Phi Psi Omega alpha beta gamma delta "
         "epsilon zeta eta theta iota kappa lambda mu nu xi pi rho sigma tau upsilon phi chi psi "
         "omega varepsilon vartheta varpi varrho varsigma varphi").split()
MATH_CHARS = list("+-=<>()[]/|!?.,;:*'@") + [r"\{", r"\}", r"\#", r"\$", r"\%", r"\&", r"\_"]
DELIMITERS = ["(", ")", "[", "]", r"\{", r"\}", r"\lfloor", r"\rfloor", r"\lceil", r"\rceil",
              r"\langle", r"\rangle", "|", r"\|", "/", r"\backslash", r"\uparrow", r"\downarrow",
              r"\updownarrow", r"\Uparrow", r"\Downarrow", r"\Updownarrow", r"\lvert", r"\rvert",
              r"\lVert", r"\rVert"]
BIG = ("bigl", "Bigl", "biggl", "Biggl")
RADICANDS = ["x", r"\frac{a}{b}", r"\dfrac{a}{b}", r"\dfrac{\dfrac{a}{b}}{c}",
             r"\dfrac{\dfrac{\dfrac{a}{b}}{c}}{d}"]
WIDE = ("widehat", "widetilde")
TEXT_FACES = (r"\text{{{}}}", r"\textbf{{{}}}", r"\textit{{{}}}", r"\textbf{{\textit{{{}}}}}")
TEXT_CHARS = ([chr(c) for c in range(0x21, 0x7F) if chr(c) not in "#$%&\\^_{}~<>|\"`'"]
              + [r"\#", r"\$", r"\%", r"\&", r"\_", r"\{", r"\}", "fi", "fl", "ff", "ffi", "ffl",
                 "--", "---", "``", "''", "`", "'", r"\ss", r"\ae", r"\oe", r"\o", r"\AE", r"\OE",
                 r"\O", r"\i", r"\j"])
DECLARATIONS = ("fontmath.ltx", "amssymb.sty", "amsfonts.sty")
DECLARED = re.compile(r"\\DeclareMath(Symbol|Delimiter|Accent)\{?(\\[A-Za-z]+)\}?")


def kpse(name):
    return subprocess.run(["kpsewhich", name], capture_output=True, text=True, check=True).stdout.strip()


def symbol_names():
    """Every math symbol LaTeX's and the AMS packages' declarations name, and every
    symbol command of mitex's specification."""
    names, accents = set(), set()
    for f in DECLARATIONS:
        for kind, name in DECLARED.findall(open(kpse(f), encoding="latin-1").read()):
            (accents if kind == "Accent" else names).add(name)
    spec = json.load(open(os.path.join(HERE, "..", "mitex-specs", "default-spec.json")))["commands"]
    names |= {"\\" + k for k, v in spec.items() if v["kind"] in ("sym", "alias-sym") and k.isalpha()}
    return sorted(symbols(names)), sorted(accents)


def symbols(names):
    """The names LaTeX defines as a math character or a macro without parameters (a
    command that reads an argument would read the probes after its own)."""
    with tempfile.TemporaryDirectory() as work:
        with open(os.path.join(work, "m.tex"), "w") as f:
            f.write(PREAMBLE)
            for n in sorted(names):
                f.write(f"\\typeout{{[[{n[1:]}]]=\\meaning{n}}}\n")
            f.write("\\end{document}\n")
        subprocess.run(["latex", "-interaction=nonstopmode", "m.tex"], cwd=work, capture_output=True)
        log = open(os.path.join(work, "m.log"), encoding="latin-1").read()
    keep = set()
    for name, meaning in re.findall(r"^\[\[([A-Za-z]+)\]\]=(.*)$", log, re.M):
        # a macro whose expansion reaches LaTeX's internals (@, _ and : in their names) is
        # infrastructure, not a symbol
        if re.match(r'\\(mathchar|char|delimiter)"', meaning) or (
                meaning.startswith("macro:->") and not re.search(r"[@_:]", meaning[8:])):
            keep.add("\\" + name)
    return keep


# A probe's kind ranks its evidence: a symbol or character alone (PLAIN) names the glyph's
# own character; a construction (accent, delimiter, radical) one the glyph is drawn for; an
# alphabet probe can reach a glyph the library does not restyle (a digit in \mathcal).
PLAIN, CONSTRUCT, ALPHABET = 0, 1, 2
# Commands the library draws with a more common command's glyph (mitex's mapping): their
# character is not that glyph's.
SECONDARY = {r"\smallint"}


def probes():
    """(LaTeX body, library body, style, kind) for every probe."""
    names, accents = symbol_names()
    out = []

    def styled(kind, body, styles=("D", "S", "SS")):
        for s in styles:
            out.append((STYLES[s][0].format(body), STYLES[s][1].format(body), s, kind))

    for n in names + MATH_CHARS + UPPER + LOWER + DIGITS:
        styled(PLAIN, n, ("D", "T", "S", "SS"))
    for a in ALPHABETS:
        for c in UPPER + LOWER + DIGITS + ["\\" + g for g in GREEK]:
            styled(ALPHABET, f"\\{a}{{{c}}}")
    for a in accents:
        styled(CONSTRUCT, f"{a}{{}}")
        # over a wide base too: an accent TeX does not grow keeps its glyph
        for body in ("a", "abc"):
            styled(CONSTRUCT, f"{a}{{{body}}}", ("D",))
    for w in WIDE:
        # past 2 em, amsfonts.sty's msbm10 sizes
        for body in ("a", "ab", "abc", "abcd", "x+y", "abcde"):
            styled(CONSTRUCT, f"\\{w}{{{body}}}", ("D",))
    for d in DELIMITERS:
        for b in BIG:
            styled(CONSTRUCT, f"\\{b}{d}", ("D", "S"))
        styled(CONSTRUCT, f"\\left{d} x \\right.", ("D",))
    for r in RADICANDS:
        styled(CONSTRUCT, f"\\sqrt{{{r}}}", ("D", "S"))
    for face in TEXT_FACES:
        for c in TEXT_CHARS:
            styled(PLAIN, face.format(c), ("D",))
    return list(dict.fromkeys(out))


def run_latex(work, bodies):
    """{probe index: [((font, size), code, h, v)]} for the probes LaTeX sets without an
    error; size in pt."""
    with open(os.path.join(work, "p.tex"), "w") as f:
        f.write(PREAMBLE)
        for i, body in enumerate(bodies):
            # each probe in a paragraph of its own: TeX stops after 100 errors in one
            f.write(f"\\noindent\\message{{[[{i}]]}}\\count0={i} \\setbox0=\\hbox{{${body}$}}\\shipout\\copy0\\par\n")
        f.write("\\end{document}\n")
    subprocess.run(["latex", "-interaction=nonstopmode", "p.tex"], cwd=work, capture_output=True)
    log = open(os.path.join(work, "p.log"), encoding="latin-1").read()
    bad, current = set(), None
    for line in log.splitlines():
        for m in re.finditer(r"\[\[(\d+)\]\]", line):
            current = int(m.group(1))
        # an error, or a text command LaTeX refuses in math (a warning since 2020)
        if (line.startswith("!") or "invalid in math mode" in line) and current is not None:
            bad.add(current)
    dvi = subprocess.run(["dvitype", "-output-level=4", "p.dvi"], cwd=work, capture_output=True,
                         text=True, encoding="latin-1").stdout
    pages, fonts, page, font, h, v = {}, {}, None, None, 0, 0
    for line in dvi.splitlines():
        if m := re.search(r"beginning of page (-?\d+)", line):
            # a probe's page is numbered by the probe (\count0); a page set twice is spoilt
            page = [] if int(m.group(1)) not in pages else None
            pages[int(m.group(1))] = page if page is not None else None
            page = page if page is not None else []
            h = v = 0
        elif m := re.match(r"Font (\d+): (\S+?)(?: scaled \d+)?---loaded at size (\d+)", line):
            # the postamble's list, read first, holds each font's size
            fonts[int(m.group(1))] = (m.group(2), int(m.group(3)) / 65536)
        elif m := re.match(r"\d+: fntnum(\d+)|\d+: fnt\d (\d+)", line):
            font = fonts[int(m.group(1) or m.group(2))]
        elif m := re.match(r"level \d+:\(h=(-?\d+),v=(-?\d+)", line):
            h, v = int(m.group(1)), int(m.group(2))
        elif m := re.match(r"\d+: (?:setchar(\d+)|set1 (\d+)) h:=(-?\d+)", line):
            page.append((font, int(m.group(1) or m.group(2)), h, v))
            h = int(re.search(r"=(-?\d+), hh", line).group(1))
        elif m := re.search(r"\bh:=.*=(-?\d+), hh", line):
            h = int(m.group(1))
        elif m := re.search(r"\bv:=.*=(-?\d+), vv", line):
            v = int(m.group(1))
    return {i: p for i, p in pages.items() if p is not None and i not in bad and 0 <= i < len(bodies)}


def run_library(tool, bodies):
    """{probe index: [(face, gid, scale, x, y)]} for the probes the library typesets."""
    lines = "".join(json.dumps({"id": i, "tex": b}) + "\n" for i, b in enumerate(bodies))
    out = subprocess.run([tool, "items"], input=lines, capture_output=True, text=True, check=True).stdout
    res = {}
    for line in out.splitlines():
        r = json.loads(line)
        if r["status"] == "ok":
            res[r["id"]] = [(it["font"], it["gid"], round(it["scale"], 6), it["x"], it["y"])
                            for it in r["all_items"] if it["font"] is not None]
    return res


def pair(tex, ours, known):
    """[(((font, size), code), (face, gid, scale))] of one probe. Characters and glyphs
    already paired by `known` ({(face, gid): (font, code)}) are taken out first; what
    is left pairs when both sides hold the same number, matched in order of place."""
    a = sorted(tex, key=lambda c: (c[2], c[3]))
    b = sorted(ours, key=lambda g: (round(g[3], 3), -g[4]))
    out = []
    for g in list(b):
        k = known.get((g[0], g[1]))
        c = next((c for c in a if k and (c[0][0], c[1]) == k), None)
        if c is not None and len(b) > 1:
            out.append(((c[0], c[1]), (g[0], g[1], g[2])))
            a.remove(c)
            b.remove(g)
    if len(a) != len(b):
        return out, False
    return out + [((c[0], c[1]), (g[0], g[1], g[2])) for c, g in zip(a, b)], True


def ink_boxes(faces):
    """{(face, gid): (x0, y0, x1, y1)} in em for the library's faces, and a function giving
    a Computer Modern character's ink box in em (None when it draws nothing)."""
    import freetype
    from fontTools.pens.boundsPen import BoundsPen
    from fontTools.ttLib import TTFont

    boxes = {}
    for face in faces:
        font = TTFont(os.path.join(HERE, face + ".otf"))
        gs, order, upem = font.getGlyphSet(), font.getGlyphOrder(), font["head"].unitsPerEm
        for gid, name in enumerate(order):
            pen = BoundsPen(gs)
            gs[name].draw(pen)
            if pen.bounds:
                boxes[(face, gid)] = tuple(v / upem for v in pen.bounds)
    cache = {}

    def cm(font, code):
        if font not in cache:
            path = subprocess.run(["kpsewhich", font + ".pfb"], capture_output=True, text=True).stdout.strip()
            cache[font] = None
            if not path:
                return None
            ft = freetype.Face(path)
            ft.set_charmap(next(c for c in ft.charmaps if c.encoding_name == "FT_ENCODING_ADOBE_CUSTOM"))
            cache[font] = ft
        ft = cache[font]
        if ft is None:
            return None
        ft.load_char(code, freetype.FT_LOAD_NO_SCALE)
        o = ft.glyph.outline
        if not o.points:
            return None
        xs, ys = [p[0] for p in o.points], [p[1] for p in o.points]
        return (min(xs) / 1000, min(ys) / 1000, max(xs) / 1000, max(ys) / 1000)
    return boxes, cm


def resolve(votes, boxes, cm):
    """The character each glyph draws: of the votes at the glyph's largest scale, at the
    TeX font's own size, of the best-ranked kind and outside SECONDARY, the character of
    the command users write. Where the library draws one glyph for commands LaTeX sets
    apart (none since Palladion Math's change 9 gave each its own; a tie is reported),
    counted over the owner's and the public corpus, users write base LaTeX's command
    before the AMS fonts' variant, a symbol before its negation or `var` form, the shorter
    name. Then the most votes, then the ink box nearest the glyph's."""
    rows, ties, scaled = [], [], []
    for (face, gid), vs in sorted(votes.items()):
        top = max(v[5] for v in vs)
        vs = [v for v in vs if v[5] == top]
        if all(v[2] != 1 for v in vs):
            scaled.append((face, gid, sorted({(v[0], v[1], v[2]) for v in vs})))
            continue
        vs = [v for v in vs if v[2] == 1]
        best = min(v[3] for v in vs)
        vs = [v for v in vs if v[3] == best]
        vs = [v for v in vs if not any(c in v[4] for c in SECONDARY)] or vs
        g = boxes.get((face, gid))
        dist = lambda c: (sum(abs(x - y) for x, y in zip(g, cm(*c))) if g and cm(*c) else float("inf"))
        votes_for = collections.Counter((v[0], v[1]) for v in vs)

        def rank(c):
            names = [m for v in vs if (v[0], v[1]) == c for m in re.findall(r"\\([A-Za-z]+)", v[4])
                     if m not in ("displaystyle", "textstyle")] or [""]
            variant = all(re.match(r"n[a-z]|var", n) for n in names)
            return (c[0].startswith(("msam", "msbm")), variant, min(map(len, names)), -votes_for[c], dist(c), c)
        tied = sorted(votes_for, key=rank)
        if len(tied) > 1:
            ties.append((face, gid, [f"{f} {c:03o} ({', '.join(sorted({v[4] for v in vs if (v[0], v[1]) == (f, c)}))})"
                                     for f, c in tied]))
        font, code = tied[0]
        probe = next(v[4] for v in vs if (v[0], v[1]) == (font, code))
        rows.append((face, gid, font, code, probe))
    return rows, ties, scaled


def main(tool, out_path):
    ps = probes()
    with tempfile.TemporaryDirectory() as work:
        tex = run_latex(work, [p[0] for p in ps])
    ours = run_library(tool, [p[1] for p in ps])
    both = [i for i in range(len(ps)) if i in tex and i in ours]
    unpaired = collections.defaultdict(list)
    unpaired["failed on one side"] = [ps[i][0] for i in range(len(ps)) if i not in both]
    faces = sorted({g[0] for i in both for g in ours[i]})
    boxes, cm = ink_boxes(faces)
    # (face, gid) -> [(font, code, ratio, kind, probe, scale)]
    votes, known = collections.defaultdict(list), {}
    # first the probes of one character and one glyph, then the rest with those pairs known
    for single in (True, False):
        for i in both:
            if (len(tex[i]) == len(ours[i]) == 1) != single:
                continue
            pairs, whole = pair(tex[i], ours[i], known)
            if not whole and not single:
                unpaired["different counts"].append(ps[i][0])
            for ((font, size), code), (face, gid, scale) in pairs:
                # the TeX font's size over the size the library draws the glyph at (10 pt x scale)
                ratio = round(size / (10 * scale), 4)
                votes[(face, gid)].append((font, code, ratio, ps[i][3], ps[i][0], scale))
        if single:
            rows, _, _ = resolve(votes, boxes, cm)
            known = {(face, gid): (font, code) for face, gid, font, code, _ in rows}
    rows, ties, scaled = resolve(votes, boxes, cm)
    with open(out_path, "w") as f:
        f.write("# The Computer Modern character LaTeX sets for each glyph the library draws (cm_glyphs.py).\n"
                "# Columns: face, glyph id, TFM font, octal position, a probe that pairs them.\n")
        for face, gid, font, code, probe in rows:
            f.write(f"{face}\t{gid}\t{font}\t{code:03o}\t{probe}\n")
    print(f"{len(ps)} probes, {len(rows)} glyphs paired; unpaired probes: "
          f"{ {k: len(v) for k, v in unpaired.items()} }", file=sys.stderr)
    for t in ties:
        print("several characters, the first chosen:", *t, file=sys.stderr)
    for t in scaled:
        print("only at another size than its TeX font's:", *t, file=sys.stderr)
    for k, v in unpaired.items():
        for body in v:
            print(f"unpaired ({k}): {body}", file=sys.stderr)


if __name__ == "__main__":
    main(*sys.argv[1:3])
