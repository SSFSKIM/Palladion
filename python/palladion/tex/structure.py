"""Structure of an equation (C3 AD9, AD10): `palladion.glyphs.structure`'s, under the
names this module has always exported. Equations and texts share the structure, its
providers and the order of an equation's glyphs (`Structure.order`); they live in
`palladion.glyphs` so that `palladion.text` reads them without importing the tex package."""

from palladion.glyphs.structure import (_ATTACH, _OVERLAP, _ROOT, CELL_SEPARATORS, TOOL_ENV, UNKNOWN,  # noqa: F401
                                        Item, RecordedStructure, Structure, SyntaxNode, TypesetToolProvider,
                                        request_key,
                                        _stacked, _tex_order, ask_structure, from_measure, typeset_tool)

__all__ = ["Item", "SyntaxNode", "Structure", "RecordedStructure", "TypesetToolProvider", "ask_structure",
           "from_measure", "typeset_tool", "UNKNOWN", "TOOL_ENV", "CELL_SEPARATORS"]
