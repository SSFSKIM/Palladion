"""The recipes as one more adapter, provider ``palladion`` (assets in 3D): a made step is an attempt like a purchase.

So candidates, approval by hash, adoption by a second worktree, receipts and a process killed at any point need no rules
of their own. What differs: a run that was killed made nothing that was paid for, so recovery proves there is no result
unless a whole one lies in the job's folder, and the step is simply made again.
"""

from __future__ import annotations

import fcntl
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Mapping

from .. import faults
from ..blobstore.local import BlobStore
from ..durable import make_dirs, write_atomic
from ..formats import files
from ..formats.capabilities import ModelCapabilities
from ..formats.recipes import DEFAULT, PROVIDER, RecipeSpec
from .base import (
    RECOVERY_CLIENT_ID, Ambiguous, Call, Cost, Delivery, Failed, Found, ModelSpec, NotCreated, OutcomeUnknown, Ready,
    Running, View,
)

LONGEST_S = 1800


class Recipes:
    provider = PROVIDER
    account = account_label = "palladion:local"

    def __init__(self, store: BlobStore, home: str | os.PathLike[str], recipes: Mapping[str, RecipeSpec] = DEFAULT):
        self.store, self.dir, self.recipes = store, Path(home) / "recipes", recipes

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        return {(PROVIDER, name): ModelSpec(
            ModelCapabilities("made", {role: most for role, (_, _, most) in r.inputs.items()}, as_is=True,
                              renditions={"final": {}}),
            RECOVERY_CLIENT_ID, asynchronous=False, max_processing_s=LONGEST_S) for name, r in self.recipes.items()}

    def reserve_estimate(self, call: Call) -> Cost:
        return Cost("0", "USD")

    def _folder(self, client_id: str) -> Path:
        return self.dir / client_id

    def submit(self, call: Call) -> bytes:
        folder = self._folder(call.client_request_id)
        shutil.rmtree(folder, ignore_errors=True)
        make_dirs(folder / "in")
        inputs = []
        for i, item in enumerate(call.inputs):
            at = folder / "in" / str(i)
            at.mkdir()
            if item.whole:
                main = files.lay_out(item.whole, self.store, at)
            else:
                main = at / ("mesh.glb" if self.recipes[call.spec["recipe"]["name"]].inputs[item.role][0] == "solid" else "picture.png")
                main.symlink_to(self.store.check(item.sent).resolve())
            inputs.append([item.role, str(main.relative_to(folder))])
        job = {"recipe": call.spec["recipe"], "form": call.spec["form"], "inputs": inputs}
        if call.signs:
            job["signs"] = call.signs
        write_atomic(folder / "job.json", json.dumps(job).encode())
        faults.point("recipe:before-run")
        with open(folder / "log", "wb") as log:
            try:
                proc = subprocess.run([sys.executable, "-m", "palladion_materializer.recipes", str(folder)],
                                      stdout=log, stderr=subprocess.STDOUT, timeout=LONGEST_S)
            except subprocess.TimeoutExpired:
                raise NotCreated(f"the recipe took longer than {LONGEST_S} s") from None
        faults.point("recipe:after-run")
        reply = self._done(call.client_request_id)
        if reply is None:
            raise OutcomeUnknown(f"the recipe's process ended with {proc.returncode} and no result: {self._said(folder)}")
        return json.dumps({"job": call.client_request_id}).encode()

    def _said(self, folder: Path) -> str:
        try:
            return (folder / "log").read_text(errors="replace")[-400:].strip()
        except OSError:
            return ""

    def _done(self, client_id: str) -> dict | None:
        try:
            return json.loads((self._folder(client_id) / "done.json").read_bytes())
        except FileNotFoundError:
            return None

    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        done = self._done(view.call.client_request_id)
        if done is None:
            return Ambiguous("the job's folder holds no result")
        if not done["ok"]:
            self.forget(view)
            return Failed(done["reason"], unfit=done.get("unfit"))
        return Ready({"job": view.call.client_request_id})

    def fetch(self, view: View) -> Delivery:
        done = self._done(view.call.client_request_id)
        out = self._folder(view.call.client_request_id) / "out"
        return Delivery(media=done["media"], cost=Cost("0", "USD"), provider_ids={"job": view.call.client_request_id},
                        files=tuple((row, out / row["path"]) for row in done["files"]), main=done["main"],
                        sheet=out / done["sheet"] if done["sheet"] else None, tools=done["tools"])

    def recover(self, view: View) -> Found | NotCreated | None:
        client_id = view.call.client_request_id
        folder = self._folder(client_id)
        try:
            with open(folder / "held") as held:
                fcntl.flock(held, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except FileNotFoundError:
            pass
        except BlockingIOError:
            return None  # it outlived the process that began it, and is still at work
        if self._done(client_id) is not None:
            return Found({"job": client_id})
        shutil.rmtree(folder, ignore_errors=True)
        return NotCreated("the recipe was stopped before it had made anything")

    def forget(self, view: View) -> None:
        """The result is in the store, or there is none: the job's folder goes."""
        shutil.rmtree(self._folder(view.call.client_request_id), ignore_errors=True)
