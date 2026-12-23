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

# The families linked into the typesetting library (`FACES`, rust/palladion_typeset/src/world.rs), and the weights each is
# drawn in. Those of `ITALICS` are upright and italic in both.
FAMILIES = {"Noto Serif": (NORMAL, BOLD), "Noto Sans": (NORMAL, BOLD), "Noto Sans Mono": (NORMAL, BOLD),
            "Palladion Text": (NORMAL, BOLD), "Palladion Math": (NORMAL,), "Noto Sans Math": (NORMAL,),
            "Noto Sans Symbols 2": (NORMAL,)}
ITALICS = frozenset(("Noto Serif", "Noto Sans", "Palladion Text"))
GENERIC = {"serif": "Noto Serif", "sans-serif": "Noto Sans", "sans": "Noto Sans", "monospace": "Noto Sans Mono"}


def family_of(font: str) -> str:
    """The linked family the name `font` stands for, by any case; one there is not is refused, with those there are."""
    name = font.casefold()
    for family in FAMILIES:
        if family.casefold() == name:
            return family
    if name in GENERIC:
        return GENERIC[name]
    raise ValueError(f'no bundled font family "{font}": there are "Noto Serif", which a text has when it names none, '
                     '"Noto Sans", "Noto Sans Mono" (every letter as wide as the next: code) and "Palladion Text" (the look '
                     "of LaTeX), each in NORMAL and BOLD")


def weights_of(font: str) -> tuple[str, ...]:
    """The weights the family `font` is drawn in."""
    return FAMILIES[family_of(font)]


def drawn_weight(font: str, weight: str) -> str:
    """The weight of `font` that `weight` is drawn in: the nearest it has."""
    return min(weights_of(font), key=lambda w: abs(WEIGHTS[w] - WEIGHTS[weight]))
