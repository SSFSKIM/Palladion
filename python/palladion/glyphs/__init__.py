"""palladion.glyphs — a typeset's glyphs as members (C3 AD9, AD10; V6).

The lazy base an equation (`palladion.tex`) and a text (`palladion.text`) share: the
structure and its providers (`structure.py`), the glyph handle and the lazy selection
(`parts.py`), and the typeset that declares its glyph nodes only where used
(`typeset.py`). Imports run one way: `palladion.mobject` <- `palladion.glyphs` <-
`palladion.tex`, `palladion.text`.
"""
