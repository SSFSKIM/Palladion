"""Generate src/fallback_table.rs: for each linked family of Pango's text and each style, the
order in which a character it lacks is looked for in the other linked faces, and the other
names that resolve to a linked family, as fontconfig does both in the image the owner's Manim
videos were rendered in.

    python3 rust/palladion_typeset/gen/gen_fallback.py DEBS > rust/palladion_typeset/src/fallback_table.rs

(Python 3.14, with fontTools: its unicodedata is at Unicode 16.0, as rustybuzz is.)

DEBS is a directory holding the four Debian 13 (trixie) packages that make that image's fonts
and font configuration (fonts/README-Pango.txt names each and its sha256, which this checks).
Pango sets a character with the first face of fontconfig's sort for the text's pattern that
has it, so the order of the linked faces in that sort decides which of them draws a character
the text's face lacks. The script builds the image's font set and configuration in a
temporary directory and asks fontconfig (`fc-match`, on PATH; the image runs 2.15) for each
family's sort at Pango's pattern: the family, `lang=c` (Pango's language under the image's
C.UTF-8 locale), the weight (fontconfig's 80 or 200 for 400 or 700) and the slant (0 or 100).
An order is the linked families in the order of their first face in the sort; the LaTeX faces,
which the image does not have, follow last.

Pango picks a face by its cmap alone (spaces, controls and default ignorables aside, which
stay in the face around them), where shaping in a face that lacks a character can still
draw it: from its canonical decomposition, a step of which may stop at a precomposed part the
face has (≠ as = and a combining long solidus; Ǘ as Ü and an acute), or U+2011 as U+2010. So
each family's characters of that kind, read from its regular face's cmap and Unicode's
decompositions (Python's unicodedata), are listed too, for the library to keep them from
that family as Pango does.

A family that stands for a generic name there is sorted as that name: Noto Serif as `serif`,
which is what Pango asks for Manim's Text when it names no font (Pango's default family), and
Noto Mono as `monospace`, which `monospace` and DejaVu Sans Mono resolve to. Each alias is a
name the owner's scripts or Manim's defaults use that fontconfig there resolves to a linked
family with the same order; the script checks both.
"""
import hashlib
import os
import subprocess
import sys
import tempfile
import unicodedata

from fontTools.ttLib import TTFont

DEBS = {
    "fonts-noto-core_20201225-2_all.deb": "97978d09b68445fcf85342b106cd2e812d7813e3d5626f9884a5f344c3a55973",
    "fonts-noto-mono_20201225-2_all.deb": "7636f002caeb4a4082f69e2d9b8eb89da6c50b9c67f55db84e68638049b06006",
    "fonts-urw-base35_20200910-8_all.deb": "4ac978a355a84024ec94d0249d411de9eb50c89c8e39d292e303e61d1afa3f84",
    "fontconfig-config_2.15.0-2.3_amd64.deb": "0475c00d02660c07a15085051818625331bb502e053242106aaaa1f2ddb41225",
}
# The linked families Pango's text can be set in (src/world.rs FACES), each a primary here.
LINKED = ["Noto Serif", "Noto Sans", "Noto Sans Mono", "Noto Mono", "Nimbus Roman", "Nimbus Sans",
          "Noto Sans Symbols2", "Noto Sans Math"]
LATEX = ["Palladion Math", "Palladion Text"]
# The generic name a linked family is sorted as (the family itself otherwise).
AS = {"Noto Serif": "serif", "Noto Mono": "monospace"}
# Names that may resolve to a linked family (only those that do, with the same order, are written).
NAMES = ["serif", "sans-serif", "sans", "monospace", "mono", "DejaVu Serif", "DejaVu Sans", "DejaVu Sans Mono",
         "Liberation Serif", "Liberation Sans", "Liberation Mono", "Arial", "Helvetica", "Times New Roman", "Times",
         "Courier New", "Courier"]
STYLES = [(False, False, 80, 0), (True, False, 200, 0), (False, True, 80, 100), (True, True, 200, 100)]


def extract(debs: str, into: str) -> None:
    for name, digest in DEBS.items():
        path = os.path.join(debs, name)
        with open(path, "rb") as f:
            got = hashlib.sha256(f.read()).hexdigest()
        if got != digest:
            sys.exit(f"{name}: sha256 {got}, expected {digest}")
        work = os.path.join(into, name)
        os.makedirs(work)
        subprocess.run(["ar", "x", path], cwd=work, check=True)
        data = next(n for n in os.listdir(work) if n.startswith("data.tar"))
        subprocess.run(["tar", "-xf", data], cwd=work, check=True)


def sandbox(root: str) -> dict:
    """The image's fonts and fontconfig configuration under `root`; the environment that
    makes fontconfig read them."""
    fonts, confd, cache = (os.path.join(root, d) for d in ("fonts", "conf.d", "cache"))
    for d in (fonts, confd, cache):
        os.makedirs(d)
    pkgs = os.path.join(root, "pkgs")
    for name in DEBS:
        base = os.path.join(pkgs, name)
        src = os.path.join(base, "usr/share/fonts")
        if os.path.isdir(src):
            subprocess.run(["cp", "-R", src + "/.", fonts], check=True)
        etc = os.path.join(base, "etc/fonts/conf.d")
        if os.path.isdir(etc):
            for n in sorted(os.listdir(etc)):
                link = os.path.join(etc, n)
                target = os.readlink(link) if os.path.islink(link) else None
                path = os.path.join(base, target.lstrip("/")) if target else link
                if not os.path.exists(path):  # a link into another package
                    path = next((os.path.join(pkgs, p, target.lstrip("/")) for p in DEBS
                                 if os.path.exists(os.path.join(pkgs, p, target.lstrip("/")))), None)
                if path:
                    subprocess.run(["cp", path, os.path.join(confd, n)], check=True)
    conf = open(os.path.join(pkgs, "fontconfig-config_2.15.0-2.3_amd64.deb", "etc/fonts/fonts.conf")).read()
    conf = conf.replace("<dir>/usr/share/fonts</dir>", f"<dir>{fonts}</dir>")
    conf = conf.replace('<include ignore_missing="yes">conf.d</include>', f'<include ignore_missing="yes">{confd}</include>')
    lines = [l for l in conf.splitlines() if "<cachedir" not in l and 'prefix="xdg"' not in l
             and "/usr/local/share/fonts" not in l and "~/.fonts" not in l]
    conf = "\n".join(lines).replace("</fontconfig>", f"<cachedir>{cache}</cachedir>\n</fontconfig>")
    path = os.path.join(root, "fonts.conf")
    open(path, "w").write(conf)
    env = dict(os.environ, FONTCONFIG_FILE=path, FONTCONFIG_PATH=root, LANG="C.UTF-8", LC_ALL="C.UTF-8")
    subprocess.run(["fc-cache", "-f"], env=env, check=True, capture_output=True)
    return env


def sort(env: dict, name: str, weight: int, slant: int) -> list:
    """The linked families in fontconfig's sort for `name`, by their first face."""
    out = subprocess.run(["fc-match", "-a", f"{name}:lang=c:weight={weight}:slant={slant}", "family"],
                         env=env, check=True, capture_output=True, text=True).stdout
    seen = []
    for line in out.splitlines():
        names = line.strip().rstrip(":").split(",")
        fam = next((n for n in names if n in LINKED), None)
        if fam and fam not in seen:
            seen.append(fam)
    return seen


def order(env: dict, family: str, weight: int, slant: int) -> list:
    seen = sort(env, AS.get(family, family), weight, slant)
    if not seen or seen[0] != family:
        sys.exit(f"fontconfig does not put {family} first for {AS.get(family, family)}: {seen}")
    if sorted(seen) != sorted(LINKED):
        sys.exit(f"fontconfig's sort for {family} lacks {sorted(set(LINKED) - set(seen))}")
    return seen + LATEX


def aliases(env: dict) -> list:
    """(name, linked family) for each of NAMES that fontconfig resolves to a linked family
    whose order, in every style, is that name's own."""
    out = []
    for name in NAMES:
        match = subprocess.run(["fc-match", f"{name}:lang=c", "family"], env=env, check=True, capture_output=True,
                               text=True).stdout.strip().split(",")[0]
        if match not in LINKED:
            continue
        if all(sort(env, name, w, sl) + LATEX == order(env, match, w, sl) for _, _, w, sl in STYLES):
            out.append((name.lower(), match))
        else:
            print(f"// {name} resolves to {match} with another order: not an alias", file=sys.stderr)
    return out


# Each linked family's regular face, as the packages hold it.
REGULAR = {"Noto Serif": "truetype/noto/NotoSerif-Regular.ttf", "Noto Sans": "truetype/noto/NotoSans-Regular.ttf",
           "Noto Sans Mono": "truetype/noto/NotoSansMono-Regular.ttf", "Noto Mono": "truetype/noto/NotoMono-Regular.ttf",
           "Nimbus Roman": "opentype/urw-base35/NimbusRoman-Regular.otf",
           "Nimbus Sans": "opentype/urw-base35/NimbusSans-Regular.otf",
           "Noto Sans Symbols2": "truetype/noto/NotoSansSymbols2-Regular.ttf",
           "Noto Sans Math": "truetype/noto/NotoSansMath-Regular.ttf"}


def canonical_step(c: int):
    """One step of c's canonical decomposition as HarfBuzz takes it (rustybuzz's
    unicode::decompose): (a, b), b None for a singleton, or None. Hangul syllables split
    algorithmically, LV,T or L,V."""
    if 0xAC00 <= c <= 0xD7A3:
        s = c - 0xAC00
        return (c - s % 28, 0x11A7 + s % 28) if s % 28 else (0x1100 + s // 588, 0x1161 + s % 588 // 28)
    d = unicodedata.decomposition(chr(c))
    if not d or d.startswith("<"):
        return None
    parts = [int(x, 16) for x in d.split()]
    return parts[0], parts[1] if len(parts) > 1 else None


def composable(c: int, cmap) -> bool:
    """Whether HarfBuzz draws c, which `cmap` lacks, from its decomposition
    (hb-ot-shape-normalize decompose()): the second part in the cmap, the first in it or
    itself composable, so a step may stop short of the full decomposition."""
    step = canonical_step(c)
    if step is None:
        return False
    a, b = step
    return (b is None or b in cmap) and (a in cmap or composable(a, cmap))


def pango_keeps_the_face(c: int) -> bool:
    """Whether Pango sets c in the face around it instead of choosing one by cmap:
    consider_as_space() in pango/itemize.c (1.56), spaces, controls and default ignorables,
    which HarfBuzz then synthesizes in that face."""
    cat = unicodedata.category(chr(c))
    return (cat in ("Cc", "Cs", "Zl", "Zp") or (cat == "Zs" and c != 0x1680)
            or (cat == "Cf" and not (0x600 <= c <= 0x6FF or c in (0x70F, 0x8E2)))
            or 0xFE00 <= c <= 0xFE0F or 0xE0100 <= c <= 0xE01EF)


def decomposed_only(root: str) -> list:
    """(family, the characters Pango chooses a face for by cmap that the family's cmap lacks
    and HarfBuzz would still draw in it: from a decomposition, or U+2011 as U+2010)."""
    out = []
    for fam in LINKED:
        cmap = TTFont(os.path.join(root, "fonts", REGULAR[fam])).getBestCmap()
        chars = [c for c in range(0x20, 0x30000)
                 if c not in cmap and not pango_keeps_the_face(c)
                 and (composable(c, cmap) or (c == 0x2011 and 0x2010 in cmap))]
        out.append((fam, chars))
    return out


def main() -> None:
    debs = os.path.abspath(sys.argv[1])
    with tempfile.TemporaryDirectory() as root:
        extract(debs, os.path.join(root, "pkgs"))
        env = sandbox(root)
        rows = [(fam, bold, italic, order(env, fam, w, s)) for fam in LINKED for bold, italic, w, s in STYLES]
        names = aliases(env)
        decomposed = decomposed_only(root)
    print("// Generated by gen/gen_fallback.py from the owner's render image's fonts and fontconfig")
    print("// configuration (fonts/README-Pango.txt). Do not edit by hand.")
    print()
    print("/// (family, lowercased; bold; italic; the families a character the family lacks is looked")
    print("/// for in, the family first, in fontconfig's order there, then the LaTeX faces).")
    print("pub(crate) static FALLBACK: &[(&str, bool, bool, &[&str])] = &[")
    for fam, bold, italic, fams in rows:
        print(f'    ("{fam.lower()}", {str(bold).lower()}, {str(italic).lower()}, &[{", ".join(chr(34) + f + chr(34) for f in fams)}]),')
    print("];")
    print()
    print("/// (a name, lowercased; the linked family fontconfig resolves it to there).")
    print("pub(crate) static ALIASES: &[(&str, &str)] = &[")
    for name, fam in names:
        print(f'    ("{name}", "{fam}"),')
    print("];")
    print()
    print(f"/// (a linked family; ascending, the characters its cmap lacks that HarfBuzz would draw in")
    print(f"/// it, from their canonical decomposition (Unicode {unicodedata.unidata_version}) or U+2011 as U+2010,")
    print(f"/// and that Pango, choosing a face by cmap, takes from another face).")
    print("pub(crate) static DECOMPOSED_ONLY: &[(&str, &[char])] = &[")
    for fam, chars in decomposed:
        print(f'    ("{fam}", &[{", ".join(chr(39) + "\\u{" + format(c, "x") + "}" + chr(39) for c in sorted(chars))}]),')
    print("];")


if __name__ == "__main__":
    main()
