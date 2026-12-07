"""The materialization order of root I2 through two ports (advisory note; faked until M4).

The builder port runs the scene script and returns its request manifest; the frame
source port (``conditioning.FrameSource``) renders conditioning frames. Steps 4–6
happen inside the daemon's package build between the second build and step 7, so
this driver runs steps 1–3, 7 and 8:

1. first build → manifest; the speech set ``(id, request_hash)`` is recorded;
2. speech is materialized (and locked on delivery, C6-D1); the second build starts
   only when every speech request is bound in this checkout, since its timing reads
   the locked words;
3. second build; a changed speech set fails with ``SPEECH_REQUEST_DRIFT``;
7. conditioning frames are rendered, frozen and checked (inside ``materialize``);
8. image and video generation.
"""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from typing import Any, Mapping, Protocol

from .core import Materializer, Outcome, Report
from .formats.drift import check_speech_drift, speech_requests
from .formats.lockfile import LockDirectory
from .formats.status import LOCKED


class Builder(Protocol):
    """The builder port: ``C1``'s builder from M4 on."""

    def build(self) -> Mapping[str, Any]: ...


@dataclass
class RunLog:
    steps: list[str] = field(default_factory=list)
    speech: Report | None = None
    generation: Report | None = None
    stopped: list[Outcome] = field(default_factory=list)  # why the run stopped before the second build


def run(builder: Builder, materializer: Materializer, lock_dir: str | os.PathLike[str]) -> RunLog:
    log = RunLog()
    first = builder.build()
    recorded = speech_requests(first)
    log.steps.append("1 build")
    log.speech = materializer.materialize(first, lock_dir, kinds=["speech"])
    log.steps.append("2 speech")
    lock = LockDirectory(lock_dir)
    by_id = {o.asset: o for o in log.speech.outcomes}
    for request in first["requests"]:
        if request["kind"] == "speech" and materializer.status(request, lock).status != LOCKED:
            log.stopped.append(by_id.get(request["id"]) or Outcome(request["id"], "unbound"))
    if log.stopped:
        return log
    second = builder.build()
    check_speech_drift(recorded, second)
    log.steps.append("3 build")
    log.generation = materializer.materialize(second, lock_dir, kinds=["image", "video"])
    log.steps.append("7-8 conditioning and generation")
    return log
