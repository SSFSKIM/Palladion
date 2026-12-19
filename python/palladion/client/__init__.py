"""palladion.client — the Python client of palladiond (C1 FD14, contract Y8; owner K3).

    from palladion.client import Client, Roots, Math, TexParagraph, Text
    with Client(roots=Roots.for_project(".")) as c:
        [m] = c.measure([Math(r"\\frac{a}{b}")])
        [s] = c.measure([Math(r"x^2", structure=True)])   # s.structure: nodes and items
        [t] = c.measure([TexParagraph("fi", "center", markers=(1,))])  # Tex("f", "i"), as LaTeX sets it
        c.call("<job>", payload, deadline=30.0)

Importable from the source tree with no build step (C1 FD1); `wire_fb.py` is generated
from `cpp/daemon/ipc/schema/` by `regen.py` and committed.
"""

from .client import (AnswerStalled, BuildMismatch, Client, DaemonDied, DaemonError, DeadlineExceeded, Item,
                     JobFailed, Math, Measurement, MeasureStatus, OutcomeUnknown, QueueTimeout, ReentrantCall, Reply, Roots,
                     SessionCall, SessionEnded, Structure,
                     SyntaxNode, TexParagraph, Text, build_id_of, default_daemon, measure_item, runtime_dir, socket_path)
from .protocol import ProtocolError

__all__ = [
    "AnswerStalled", "BuildMismatch", "Client", "DaemonDied", "DaemonError", "DeadlineExceeded", "Item", "JobFailed",
    "Math", "Measurement", "MeasureStatus", "OutcomeUnknown", "ProtocolError", "QueueTimeout", "ReentrantCall", "Reply",
    "Roots", "SessionCall", "SessionEnded",
    "Structure", "SyntaxNode", "TexParagraph", "Text", "build_id_of", "default_daemon", "measure_item", "runtime_dir", "socket_path",
]
