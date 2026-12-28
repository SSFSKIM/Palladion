"""Models that we run ourselves on a machine with a card, as one more adapter (provider ``open``; assets in 3D, rule 9).

The machine is configuration (``config.py``, ``card``): how it is reached, a folder there, the queue it shares, its price.
What runs there is ``palladion_materializer.card``, sent along under its hash. A job is a folder there under the attempt's
id (``card/jobs.py`` says how), so nothing is ever made twice for one attempt: a sending that was cut off is found again
or proven never to have arrived, and the seconds of a job are booked whether it gave something or not.
"""

from __future__ import annotations

import hashlib
import io
import json
import shlex
import subprocess
import sys
import tarfile
import tempfile
from decimal import Decimal
from pathlib import Path
from typing import Any, Mapping

from .. import card, faults
from ..blobstore.local import BlobStore
from ..card.weights import MODELS
from ..config import Card
from ..formats.capabilities import OPEN, output_size
from .base import (
    RECOVERY_CLIENT_ID, Ambiguous, Call, Cost, Delivery, Failed, Found, ModelSpec, NotCreated, OutcomeUnknown, Ready,
    Running, View,
)

PROVIDER = "open"
MOST_IN_FLIGHT = 8
WAITED_S = 2 * 3600  # a queue that is shared may be long; a run that gives up waiting goes on with the job when it is run again
_NO_CODE = 66


class Unreachable(OSError):
    """The machine can't be asked now, or its answer broke off."""


class Machine:
    """Commands on the machine, over ssh or here."""

    def __init__(self, config: Card):
        self.config = config
        self.code, self._bundle = card.bundle()

    def folder(self) -> str:
        return _word(self.config.folder)

    def argv(self, command: str) -> list[str]:
        if self.config.reach is None:
            return ["sh", "-c", command]
        return ["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=90", "--", self.config.reach, command]

    def _run(self, command: str, data: bytes | None = None, live: bool = False, timeout: float = 900) -> subprocess.CompletedProcess:
        try:
            return subprocess.run(self.argv(command), input=data if data is not None else b"", timeout=timeout,
                                  stdout=None if live else subprocess.PIPE, stderr=None if live else subprocess.PIPE)
        except subprocess.TimeoutExpired:
            raise Unreachable(f"no answer within {timeout:.0f} s") from None

    def code_there(self, program: str, *words: str) -> str:
        at = f"{self.folder()}/code/{self.code}/{program}"
        return f"test -e {at} || exit {_NO_CODE}; exec python3 -B {at} {' '.join(words)}"

    def send_code(self) -> None:
        at = f"{self.folder()}/code"
        proc = self._run(f"set -e; mkdir -p {at}/.part.$$; tar -xf - -C {at}/.part.$$; "
                         f"test -e {at}/{self.code} || mv {at}/.part.$$ {at}/{self.code}; rm -rf {at}/.part.$$", self._bundle)
        if proc.returncode:
            raise Unreachable(f"our programs could not be sent there: {_said(proc)}")

    def call(self, program: str, *words: str, data: bytes | None = None, live: bool = False, timeout: float = 900) -> bytes:
        """Runs one of our programs there, which is sent first where it isn't."""
        for sent in (False, True):
            proc = self._run(self.code_there(program, *words), data, live, timeout)
            if proc.returncode != _NO_CODE or sent:
                break
            self.send_code()
        if proc.returncode:
            raise Unreachable(f"{program} {words[0] if words else ''}: {_said(proc)}")
        return proc.stdout or b""

    def job(self, verb: str, name: str, *more: str, data: bytes | None = None) -> dict:
        reply = self.call("jobs.py", verb, self.folder(), shlex.quote(name), *map(shlex.quote, more), data=data)
        try:
            return json.loads(reply)
        except ValueError:
            raise Unreachable(f"an answer that is none: {reply[:200]!r}") from None


def _where(state: Mapping[str, Any]) -> str:
    if state["state"] == "running":
        return "is being made"
    how = state.get("said") or (f"{state['before']} before it" if state.get("before") else "")
    return "waits for the card" + (f": {how}" if how else "")


def _word(path: str) -> str:
    """A path there as one word of a shell's command line, ``~/`` being the home there."""
    return '"$HOME"/' + shlex.quote(path[2:]) if path.startswith("~/") else shlex.quote(path)


def _said(proc: subprocess.CompletedProcess) -> str:
    return f"exit {proc.returncode}: {(proc.stderr or b'').decode(errors='replace').strip()[-400:]}"


class OpenModels:
    provider = PROVIDER

    def __init__(self, store: BlobStore, config: Card, account_label: str | None):
        self.store, self.config, self.machine = store, config, Machine(config)
        self._there: set[str] = set()  # the models that the machine has
        self.account_label = account_label or f"{PROVIDER}:card"
        # A job is known only where it was sent, so another folder is another account to the ledger: what was sent to the
        # first is then left alone, and not taken for something that never arrived.
        self.account = f"{self.account_label}/{hashlib.sha256(json.dumps([config.reach, config.folder]).encode()).hexdigest()[:8]}"

    def capabilities(self) -> Mapping[tuple[str, str], ModelSpec]:
        return {key: ModelSpec(caps, RECOVERY_CLIENT_ID, asynchronous=True, max_in_flight=MOST_IN_FLIGHT,
                               max_processing_s=WAITED_S, poll_interval_s=self.config.poll_s) for key, caps in OPEN.items()}

    def _cost(self, seconds: float, price: Mapping[str, str]) -> Cost:
        amount = Decimal(str(round(seconds, 1))) * Decimal(price["per_hour"]) / 3600
        return Cost(format(amount.quantize(Decimal("0.000001")).normalize(), "f"), price["unit"])

    def _price(self) -> dict[str, str]:
        return {"per_hour": self.config.per_hour, "unit": self.config.unit}

    def lacks(self, model: str) -> str | None:
        """Whether the machine lacks what a model needs: its worker would find out only in the queue, and that is a failure that costs an attempt."""
        if model not in self._there:
            if (why := self.machine.job("has", model)["lacks"]) is not None:
                return why
            self._there.add(model)
        return None

    def reserve_estimate(self, call: Call) -> Cost:
        return self._cost(MODELS[call.model].usual_s, self._price())

    def lane(self, kind: str) -> dict:
        lane = self.config.lane(kind)
        way = {"run": lane.run, "minutes": lane.minutes, "idle_s": self.config.idle_s, "card_gb": lane.card_gb}
        return {"name": f"{lane.name}-{hashlib.sha256(json.dumps(way).encode()).hexdigest()[:8]}", **way}

    def job(self, call: Call, digests: list[str]) -> dict:
        """What the machine is told of a call."""
        model = MODELS[call.model]
        spec = {k: v for k, v in call.spec.items() if k not in ("provider", "model")}
        # A call without a seed is another take each time, and the same one when it is begun again.
        seed = spec.get("seed", int(hashlib.sha256(call.client_request_id.encode()).hexdigest()[:12], 16))
        return {"model": call.model, "spec": spec, "seed": seed, "code": self.machine.code,
                "inputs": [{"role": i.role, "sha256": d} for i, d in zip(call.inputs, digests)],
                "lane": self.lane(call.kind), "price": self._price(),
                "usual_s": model.usual_s, "most_s": model.most_s,
                **({"size": output_size(OPEN[PROVIDER, call.model], call.spec, call.rendition)} if call.kind == "image" else {})}

    def submit(self, call: Call) -> bytes:
        inputs = sorted(call.inputs, key=lambda i: i.role != "base")  # the picture that is changed comes first
        try:
            files = [self.store.check(i.sent).read_bytes() for i in inputs]
        except Exception as e:  # noqa: BLE001 - nothing has left yet
            raise NotCreated(f"an input can't be read here: {e}") from None
        if any(i.role == "mesh" and f[:4] != b"glTF" for i, f in zip(inputs, files)):
            raise NotCreated("the mesh is not one GLB: name the thing that is made of it (a `made` entry of the recipe `thing`) instead")
        call = Call(call.client_request_id, call.kind, call.tier, call.spec, call.rendition, tuple(inputs))
        job = self.job(call, [hashlib.sha256(f).hexdigest() for f in files])
        out = io.BytesIO()
        with tarfile.open(fileobj=out, mode="w") as tar:
            for name, data in (("job.json", json.dumps(job).encode()), *((f"in/{i}", f) for i, f in enumerate(files))):
                info = tarfile.TarInfo(name)
                info.size = len(data)
                tar.addfile(info, io.BytesIO(data))
        faults.point("card:before-send")
        try:
            state = self.machine.job("put", call.client_request_id, data=out.getvalue())
        except Unreachable as e:
            raise OutcomeUnknown(str(e)) from None
        faults.point("card:sent")
        if state["state"] == "absent":
            raise NotCreated("it had been given up there before it arrived")
        return json.dumps({"job": call.client_request_id}).encode()

    def poll(self, view: View) -> Running | Ready | Failed | Ambiguous:
        name = view.call.client_request_id
        ids = {"job": name}
        # The queue's command line may have been changed here while the job waited: it follows.
        state = self.machine.job("state", name, json.dumps(self.lane(view.call.kind)))
        if state["state"] == "absent":
            return Ambiguous("the machine has no such job any more")
        if state["state"] != "done":
            return Running(ids, _where(state))
        ids["code"] = state["code"]
        if not state["ok"]:
            return Failed(state["reason"], ids, self._cost(state["seconds"], state["price"]))
        return Ready(ids)

    def fetch(self, view: View) -> Delivery:
        call, name = view.call, view.call.client_request_id
        done = self.machine.job("state", name)
        if done.get("ok") is not True:
            raise Unreachable("the machine has no result for it now")
        got = {}
        with tarfile.open(fileobj=io.BytesIO(self.machine.call("jobs.py", "get", self.machine.folder(), shlex.quote(name)))) as tar:
            for member in tar:
                if member.isreg():
                    got[member.name] = tar.extractfile(member).read()
        (row,) = done["files"]
        data = got.get(row["path"], b"")
        if hashlib.sha256(data).hexdigest() != row["sha256"]:
            raise Unreachable("the result arrived broken")
        if call.kind == "image":
            from ..ingest import probe_image

            media = probe_image(data)
        else:
            from ..recipes.measure import measure

            with tempfile.TemporaryDirectory(prefix="open-models-") as folder:
                (at := Path(folder) / "mesh.glb").write_bytes(data)
                media = measure(at)
        seconds = format(Decimal(str(done["seconds"])).normalize(), "f")
        return Delivery(media=media, cost=self._cost(done["seconds"], done["price"]), data=data,
                        provider_ids={"job": name, "code": done["code"], **done["made_with"]}, machine={"seconds": seconds, **done["price"]})

    def recover(self, view: View) -> Found | NotCreated | None:
        name = view.call.client_request_id
        if self.machine.job("find", name, json.dumps(self.lane(view.call.kind)))["state"] == "absent":
            return NotCreated("the machine never had it, and takes it no more")
        return Found({"job": name})

    def forget(self, view: View) -> None:
        """The result is in the store and the remote: the job's folder there goes. One that can't be reached keeps it."""
        try:
            self.machine.job("drop", view.call.client_request_id)
        except Unreachable as e:
            print(f"a finished job still lies on the machine: {e}", file=sys.stderr)


def card_command(config: Card, what: str, words: list[str]) -> Any:
    """``palladion-materializer card status | setup``."""
    machine = Machine(config)
    if what == "status":
        return json.loads(machine.call("jobs.py", "about", machine.folder()))
    machine.call("setup.py", machine.folder(), *map(_word, words), live=True, timeout=4 * 3600)
    return None
