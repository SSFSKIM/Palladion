"""What the tests put in the place of ``card/models.py``: no card, no network, small results at once. Loaded by the worker
from ``PALLADION_CARD_MODELS``; a prompt says what else is to happen, and a file ``gives/<model>`` in the card's folder is what that model gives."""

import hashlib
import json
import os
import time
from pathlib import Path


class Models:
    def __init__(self, root, card_gb):
        self.root, self.card_gb, self.loaded = Path(root), card_gb, False

    def pids(self):
        return []

    def close(self):
        pass

    def made_with(self, model):
        if (self.root / f"lacks {model}").exists():
            raise RuntimeError(f"the machine lacks {model}: card setup {model}")
        return {"stood in for": model}

    def run(self, job, folder, until):
        said = job["spec"].get("prompt", "")
        if not self.loaded:
            self.loaded = True
            with open(self.root / "loaded", "a") as f:
                f.write(f"{os.getpid()} {self.card_gb}\n")
        with open(self.root / "ran", "a") as f:
            f.write(json.dumps({"id": folder.name, "worker": os.getpid(), "seed": job["seed"], "size": job.get("size")}) + "\n")
        time.sleep(3 if "slowly" in said else 0.2)
        if "dies always" in said or ("dies once" in said and not (self.root / "died").exists()):
            time.sleep(1.2)
            (self.root / "died").touch()
            os._exit(9)
        if "until it is over" in said:
            time.sleep(max(0, until - time.monotonic()) + 0.1)
            raise RuntimeError("it took too long and was stopped")
        if "breaks" in said:
            time.sleep(0.6)
            raise RuntimeError("the card is out of memory")
        if (given := self.root / "gives" / job["model"]).exists():
            name = "picture.png" if job["model"] in ("flux-2-klein-4b", "marigold-v2-albedo") else "rigged.glb" if job["model"] == "skintokens" else "mesh.glb"
            (folder / "out" / name).write_bytes(given.read_bytes())
            return [name]
        seed = hashlib.sha256(json.dumps([job["seed"], job["spec"], job["inputs"]]).encode()).digest()
        if job["model"] in ("flux-2-klein-4b", "marigold-v2-albedo"):
            from palladion_materializer.pngio import pattern

            (folder / "out/picture.png").write_bytes(pattern(64, 48, seed))
            return ["picture.png"]
        if job["model"] == "skintokens":
            (folder / "out/rigged.glb").write_bytes((folder / "in/0").read_bytes())
            return ["rigged.glb"]
        from palladion_materializer.standins import Box, boxes_glb

        (folder / "out/mesh.glb").write_bytes(boxes_glb([Box("it", (0, 0, 0), tuple(1 + b / 256 for b in seed[:3]))]))
        return ["mesh.glb"]
