"""palladion.client — the Python client of palladiond (C1 FD14, contract Y8; owner K3).

    from palladion.client import Client, Roots, Math, Text
    with Client(roots=Roots.for_project(".")) as c:
        [m] = c.measure([Math(r"\\frac{a}{b}")])
        c.call("<job>", payload, deadline=30.0)

Importable from the source tree with no build step (C1 FD1); `wire_fb.py` is generated
from `cpp/daemon/ipc/schema/` by `regen.py` and committed.
"""

from .client import (AnswerStalled, BuildMismatch, Client, DaemonDied, DaemonError, DeadlineExceeded, JobFailed,
                     Math, Measurement, MeasureStatus, OutcomeUnknown, QueueTimeout, Reply, Roots, Text, build_id_of,
                     default_daemon, runtime_dir, socket_path)
from .protocol import ProtocolError

__all__ = [
    "AnswerStalled", "BuildMismatch", "Client", "DaemonDied", "DaemonError", "DeadlineExceeded", "JobFailed", "Math",
    "Measurement", "MeasureStatus", "OutcomeUnknown", "ProtocolError", "QueueTimeout", "Reply", "Roots", "Text",
    "build_id_of", "default_daemon", "runtime_dir", "socket_path",
]
