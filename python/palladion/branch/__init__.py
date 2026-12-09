"""palladion.branch — choosing by a value that may vary (C3 AD3, "A branch on a value"; owner V3).

A Python `if`, `max()` or `min()` on a value that varies with time or a runtime input
asks for a number the value does not have in Python (root I1). These are the forms that
choose inside the expression instead, re-exported from `palladion.expr` (C1's) under
the names authors write: `maximum`/`minimum` for the larger or smaller, `where` and
`select` for a value chosen by a condition, `floor`/`ceil`, and the logical operators
that build a condition. A branch that chooses which objects are drawn builds every
alternative once and sets each one's `visible` to an expression of the condition.
"""

from palladion.expr import ceil, floor, logical_and, logical_not, logical_or, maximum, minimum, select, where

__all__ = ["where", "select", "maximum", "minimum", "floor", "ceil", "logical_and", "logical_or", "logical_not"]
