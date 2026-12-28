`~/.local/share/palladion-unseen-2/molarity_representations/scene.py` is final: 52 s, rehearsed only, judged from stills and strips. Lint is clean, with 7 labels crossing the lens rim accepted.

**The shot**
- 0–6 s: copper sulfate dissolves and the water turns blue: 0.50 mol, 0.50 L.
- 6–12 s: a lens opens on the ions: 8 Cu²⁺, 8 SO₄²⁻, water.
- 12–21 s: moles of solute over liters of solution becomes 1.00 M.
- 22–36 s: water is added up to 1 L. Level, color, ion count (8 to 4) and molarity change together, to 0.50 M.
- 37–46 s: some is poured into a glass: 0.10 mol / 0.20 L, same lens picture, still 0.50 M.
- 46–52 s: "It's how crowded it is."

**Worked around**
- `.at(cue).until(cue)` with the default run time: `TIMING_CONFLICT … ends 1.417 s too early`. The message suggests a longer `run_time` or `P.Hold()`; the guide's `run_time=(low, high)` was the answer.
- `set_edge` on a shadow that follows the beaker: "a soft edge on a Ellipse, whose place follows a value: say it before the object follows". I set the edge first, then shifted it.

**Guide:** nothing misled me.
