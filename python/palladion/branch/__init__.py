"""palladion.branch — choosing by a value that may vary (C3 AD3, "A branch on a value"; owner V3).

A Python `if`, `max()` or `min()` on a value that varies with time or a runtime input
asks for a number the value does not have in Python (root I1). These are the forms that
choose inside the expression instead, re-exported from `palladion.expr` (C1's) under
the names authors write: `maximum`/`minimum` for the larger or smaller, `where` and
`select` for a value chosen by a condition, `floor`/`ceil`, and the logical operators
that build a condition. A branch that chooses which objects are drawn builds every
alternative once and sets each one's `visible` to an expression of the condition. A
list read at an index that varies (`values[int(np.floor(x))]`) is `indexed(values,
floor(x))`.
"""

import numpy as np

from palladion.expr import (Expr, SampledTable, call_site, ceil, floor, logical_and, logical_not, logical_or, maximum,
                            minimum, sampled, select, where)
from palladion.ir.diagnostics import DiagnosticError

__all__ = ["where", "select", "maximum", "minimum", "floor", "ceil", "logical_and", "logical_or", "logical_not",
           "indexed"]


def _holds_complex(values) -> bool:
    """Whether `values` holds a complex number: by its dtype, or, held as objects, by its entries."""
    try:
        raw = np.asarray(values)
    except ValueError:  # a ragged list: the cast below says what it is
        return False
    if np.iscomplexobj(raw):
        return True
    return raw.dtype == object and any(isinstance(v, (complex, np.complexfloating)) for v in raw.reshape(-1))


def indexed(values, i, component: int = 0):
    """`values[i]` for a whole-number index `i` that may vary (`floor(x)`), as Python reads
    it: a negative index counts from the end, and every valid index (`-len(values) <= i <
    len(values)`) reads its entry exactly, so a choice by equality or a `floor` of the read
    sees the entry itself. Outside that range, where Python raises IndexError, the read holds
    the nearer end. For a list of rows, component `component` of the row. A number `i` reads
    `values[int(i)]` in Python. A list holding complex numbers is refused by name (INDEXED_COMPLEX):
    its two coordinates are read apart, `indexed(np.asarray(values, dtype=complex).real, i, c)` and
    `.imag`, the call's component kept.

    A sampled table (`palladion.expr.sampled`) is linear between samples and its rounded
    position may fall just below an interior sample; one whose count of intervals is a power
    of two places a whole index exactly (`x / 2**k * 2**k` is `x`), so the list is padded
    with its last entry to such a count."""
    if _holds_complex(values):
        file, line = call_site()
        form = "np.asarray(values, dtype=complex)"
        raise DiagnosticError(
            "INDEXED_COMPLEX", "indexed() reads a list of real numbers, and this one holds complex numbers (a point "
            f"of the plane each, `np.exp(1j * angles)`): read its two coordinates apart, `indexed({form}.real, i, "
            f"{component})` and `indexed({form}.imag, i, {component})`", file, line)
    vals = np.asarray(values, dtype=np.float64)
    vals = vals.reshape(-1, 1) if vals.ndim == 1 else vals
    if vals.ndim != 2 or len(vals) == 0:
        raise ValueError(f"indexed() reads a list of numbers or of rows, not shape {np.shape(values)}")
    if not 0 <= component < vals.shape[1]:
        raise ValueError(f"component {component!r} of rows of {vals.shape[1]}")
    if not isinstance(i, Expr):
        return float(vals[int(i), component])
    n = len(vals)
    if n == 1:
        return float(vals[0, component])
    m = 1 << (n - 2).bit_length()  # the least power of two at least n - 1: the table's intervals
    padded = np.vstack([vals, np.repeat(vals[-1:], m + 1 - n, axis=0)])
    return sampled(SampledTable(0, m, padded), where(i < 0, i + n, i), component)
