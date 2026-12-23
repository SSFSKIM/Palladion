"""Manim's text weight and slant names (Pango's), with the CSS weights they mean."""

NORMAL = "NORMAL"
BOLD = "BOLD"
ITALIC = "ITALIC"
OBLIQUE = "OBLIQUE"
THIN = "THIN"
ULTRALIGHT = "ULTRALIGHT"
LIGHT = "LIGHT"
SEMILIGHT = "SEMILIGHT"
BOOK = "BOOK"
MEDIUM = "MEDIUM"
SEMIBOLD = "SEMIBOLD"
ULTRABOLD = "ULTRABOLD"
HEAVY = "HEAVY"
ULTRAHEAVY = "ULTRAHEAVY"

WEIGHTS = {THIN: 100, ULTRALIGHT: 200, LIGHT: 300, SEMILIGHT: 350, BOOK: 380, NORMAL: 400, MEDIUM: 500,
           SEMIBOLD: 600, BOLD: 700, ULTRABOLD: 800, HEAVY: 900, ULTRAHEAVY: 1000}
SLANTS = (NORMAL, ITALIC, OBLIQUE)

# The families linked into the typesetting library (`FACES`, rust/palladion_typeset/src/world.rs), and the
# weights each is drawn in; the text families are upright and italic in both.
FAMILIES = {"Noto Serif": (NORMAL, BOLD), "Palladion Text": (NORMAL, BOLD), "Palladion Math": (NORMAL,)}


def weights_of(font: str) -> tuple[str, ...]:
    """The weights the family `font` is drawn in; one there is not is refused, with those there are."""
    for family, weights in FAMILIES.items():
        if family.casefold() == font.casefold():
            return weights
    raise ValueError(f'no bundled font family "{font}": there are "Noto Serif", which a text has when it names none, and '
                     '"Palladion Text" (the look of LaTeX), each in NORMAL and BOLD, upright and ITALIC. Both have serifs: '
                     r"""a sans is `MathTex(r"\mathsf{your\ words}")`, a typewriter's face `Tex(r"\texttt{your words}")`""")


def drawn_weight(font: str, weight: str) -> str:
    """The weight of `font` that `weight` is drawn in: the nearest it has."""
    return min(weights_of(font), key=lambda w: abs(WEIGHTS[w] - WEIGHTS[weight]))
