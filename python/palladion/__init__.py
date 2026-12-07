"""Palladion's authoring SDK (C1 FD2: K1 owns ir/, expr/, core/; K3 client/; K9 the rest).

Importable from the source tree with no build step: tools/env puts `python/` and
`python/palladion_materializer/src` on PYTHONPATH.
"""

from palladion.vocabulary import *  # noqa: E402,F401,F403 (C3's export list, AD1)
from palladion.vocabulary import __all__  # noqa: E402,F401 (so `import *` gives exactly that list)
