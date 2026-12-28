"""The work of the recipes (``formats.recipes`` is their table), each run in a process of its own.

A job is a folder: ``job.json`` says the recipe, the form and where the inputs lie; the recipe writes under ``out/``;
``done.json`` appears last, whole, and says what came out or why nothing did. So a run that was killed leaves no
``done.json`` and is made again, which buys nothing. Inputs are links into the blob store and are never written to.
"""

from __future__ import annotations

import fcntl
import importlib
import json
import traceback
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Mapping

from .. import signs
from ..durable import write_atomic

MADE_BY = {"thing": "thing", "posed": "posed", "figure": "figure", "person": "person.make", "near": "person.near", "portrait": "person.portrait", "shorn": "shorn"}  # recipe: the module here that makes it


class NotMade(Exception):
    """Why a recipe gives nothing for these inputs, in the author's words. ``unfit``: the role of the input that is at fault, where another take
    of it may do; what asks for one is ``Materializer._fitted``."""

    def __init__(self, why: str, unfit: str | None = None):
        super().__init__(why)
        self.unfit = unfit


@dataclass(frozen=True)
class Job:
    folder: Path
    parameters: Mapping[str, Any]
    form: Mapping[str, Any] | None
    inputs: tuple[tuple[str, Path], ...]  # role, its main file (a list's others lie beside it)

    signs: list[dict] = field(default_factory=list)  # frozen before a recipe can change or discard any input

    @property
    def out(self) -> Path:
        return self.folder / "out"

    def input(self, role: str) -> Path:
        return next(p for r, p in self.inputs if r == role)

    def all(self, role: str) -> list[Path]:
        return [p for r, p in self.inputs if r == role]


def run(folder: str | Path) -> dict:
    """Runs the job in ``folder`` and leaves its ``done.json``; for the child process."""
    folder = Path(folder)
    with open(folder / "held", "w") as held:
        fcntl.flock(held, fcntl.LOCK_EX)  # whoever asks whether this is still at work finds it held
        told = json.loads((folder / "job.json").read_text())
        inputs = tuple((r, folder / p) for r, p in told["inputs"])
        marks = signs.merge(told.get("signs", []), *(signs.file(p) for _, p in inputs))
        job = Job(folder, told["recipe"]["parameters"], told["form"], inputs, marks)
        job.out.mkdir(exist_ok=True)
        try:
            made = importlib.import_module(f"{__name__}.{MADE_BY[told['recipe']['name']]}").make(job)
            done = {"ok": True, "tools": {}, "sheet": None, **made}
            main = job.out / done["main"]
            if job.signs and main.suffix.lower() in (".png", ".jpg", ".jpeg"):
                data = main.read_bytes()
                if (marked := signs.signed(data, job.signs)) is not data:
                    main.write_bytes(marked)
            done["media"] = _measured(job, done)
            if job.signs:
                done["media"]["signs"] = job.signs
        except NotMade as e:
            done = {"ok": False, "reason": str(e), "unfit": e.unfit}
        except Exception as e:  # noqa: BLE001 - the recipe's own fault: said, with where, and no candidate
            traceback.print_exc()
            done = {"ok": False, "reason": f"the recipe broke: {type(e).__name__}: {e}"}
        write_atomic(folder / "done.json", json.dumps(done).encode())
        return done


def _measured(job: Job, done: Mapping[str, Any]) -> dict:
    main = job.out / done["main"]
    many = len(done["files"]) > 1
    if main.suffix.lower() not in (".glb", ".gltf"):
        from ..ingest import probe_image

        return {**probe_image(main.read_bytes()), "gives": "picture"}
    from .measure import measure

    media = measure(main, "files" if many else "glb")
    if media["extent"] is None:
        raise NotMade(f"what came out {media['unread']}")
    if job.form is not None:
        most = job.form["limits"]
        if media["triangles"] > most["triangles"]:
            raise NotMade(f"{media['triangles']} triangles, and the limit is {most['triangles']}")
        if big := [p for p in media["pictures"] if max(p["width"], p["height"]) > most["picture"]]:
            raise NotMade(f"its picture {big[0]['name']!r} is {big[0]['width']} x {big[0]['height']}, and the limit is {most['picture']}")
    return media


