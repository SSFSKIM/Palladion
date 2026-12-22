"""On the path of a scene script's Python (make_seeds.py): the run stops at its build, whose wire
package is written to $PLD_SEED_OUT."""
import os

if os.environ.get("PLD_SEED_OUT"):
    from palladion.runner import Runner

    def build(self, wire, package):
        with open(os.environ["PLD_SEED_OUT"], "wb") as f:
            f.write(wire)
        return False

    Runner.build = build
