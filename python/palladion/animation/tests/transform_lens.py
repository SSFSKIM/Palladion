"""What V3's lens turns green (C3 AD15; V5): a strict expected failure, raised by one of
`palladion.morph.lens`'s seams and by nothing else."""

from __future__ import annotations

import pytest

from palladion.morph.lens import WAITING

GOLDEN = "V5's Transform goldens across plays (V10's shared runner)"


def pending(seam: str, why: str = ""):
    """Marks a test that waits for `lens.<seam>`, V3's per-item table answering it."""
    return pytest.mark.xfail(strict=True, raises=WAITING[seam],
                             reason=f"waits for lens.{seam} (V3's lens, AD15){f': {why}' if why else ''}; {GOLDEN}")
