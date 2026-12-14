"""Golden: the release-parity grid's forms argument cases (C3 V10, 2026-12-13); the grid, the record and the
runner are `_release_parity.py`'s, the reader `tests/parity/release_parity.py`. Runs under the pinned release's
venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/release_parity_forms_argument.py

(WORKERS=n spreads the cases over n processes; the golden's bytes do not depend on it.)
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _release_parity import forms_cases, generate  # noqa: E402

if __name__ == "__main__":
    generate("release_parity_forms_argument", forms_cases(("argument", "stroke")), __file__)
