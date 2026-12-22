"""On a Python's path from make_seeds.py. With $PLD_SEED_OUT a scene script stops at its build, whose
wire package is written there; with $PLD_SEED_DIR every package a process makes is kept there, named by
its content."""
import os

if os.environ.get("PLD_SEED_OUT"):
    from palladion.runner import Runner

    def build(self, wire, package):
        with open(os.environ["PLD_SEED_OUT"], "wb") as f:
            f.write(wire)
        return False

    Runner.build = build

if os.environ.get("PLD_SEED_DIR"):
    import hashlib
    from pathlib import Path

    from palladion.core import scene as core
    from palladion.timeline import scene as timeline

    def keep(cls):
        plain = cls.to_wire

        def to_wire(self, *args, **kwargs):
            wire = plain(self, *args, **kwargs)
            (Path(os.environ["PLD_SEED_DIR"]) / (hashlib.sha256(wire).hexdigest()[:16] + ".wire")).write_bytes(wire)
            return wire

        cls.to_wire = to_wire

    keep(core.Scene)
    if timeline.Scene.to_wire is not core.Scene.to_wire:
        keep(timeline.Scene)
