**Shot (53.7 s, 60 fps, 16:9):** *Graphs as Matrices* — how adjacency matrix powers count walks in a 4-node network.
- **0–11.3 s:** Network builds; edges flash in symmetric pairs to populate $A$ ($A = A^\top$).
- **11.3–21.2 s:** Focuses nodes 1 and 3 ($A_{13}=0$), then highlights Row 1 (amber) and Column 3 (cyan) with incident edges.
- **21.2–35.6 s:** Shows $A \cdot A = A^2$; comets trace $1\!\to\!2\!\to\!3$ and $1\!\to\!4\!\to\!3$ beside $(A^2)_{13} = 0\cdot 0 + 1\cdot 1 + 0\cdot 0 + 1\cdot 1 = 2$.
- **35.6–45.1 s:** Fills $A^2$; diagonal $(2,3,2,3)$ and round-trip pulses from node 2 show $(A^2)_{ii} = \deg(i)$.
- **45.1–53.7 s:** Updates to $A^2 \cdot A = A^3$ and traces 3-step walk $1\!\to\!2\!\to\!4\!\to\!3$, stating the $(A^k)_{ij}$ law.

**Workarounds & blocks:**
- `LaggedStart` refused `Parallel` (`TypeError: LaggedStart plays animations, not Parallel`); used staggered `.at(cue + offset)` items instead.
- Drew custom nodes/edges rather than `palladion.chart.Graph` for glow halos and edge-trimmed comets.
- First storyboard rendered with two lint warnings (`TEXT_PAST_FRAME`, `TEXT_STRUCK` on `diag_sub_note`); after the restart, `claude_harness` timed out at 3 m (`context deadline exceeded`), leaving the final layout/$A^3$ fixes in `scene.py` unrendered.

**Guide:** Accurate overall; noting `Graph`/`DiGraph` live in `palladion.chart` and that `LaggedStart` rejects `Parallel`/`Sequential` would help.
