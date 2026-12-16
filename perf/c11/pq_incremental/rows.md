# S — skip unrequested strip rows and emit only the packed CPU grid

3a0cc3c20, private, single thread, CPU-only. Same decisions, budget, proof,
wire and fresh reference as [D](outline.md); in particular, still pays
for the entire stock path/stroke expansion and flattening of all selected
draws. Test-only CMake extracts preparation, bucketing and row processing
methods from a SHA-pinned stock source, renames the internal class in a
separate namespace and never modifies that library. Dense uses the ordinary
library. Direct assembly processes one requested row at a time. Omit a
draw-row if its whole conservative wide-column mask misses that row's
requested columns. Keep **all** lateral edges of included draws. No changes
to coverage, winding, sample pattern, span construction, paint order or
complexity. Emit the requested entries directly, including zero-command
transparent replacements, borrowing just this row's data before recycling
it. Validate sorted unique indices at rank construction rather than walking
the entire grid; every lookup is still exercised by the fresh oracle.

* The control first failed with D's local builder: it emitted a dense CPU
  grid. S passes the same assertions plus full vs direct packed strip byte
  equality on the controls. The same two additional pixel windows as D
  matched. Across all six overlapping D/S replays, the same logical wire,
  output, clear, command, occupancy, segment and refusal counts. The direct
  step changes preparation, not what reaches resolve.
* [Rows](rows.tsv), via table.py R S S4. Eight complete 1080p timelines,
  chosen for contrast, not the full sweep: 12,483 positions; 3,233 holds.
  **17,798,887 / 74,925,000** total CPU headers including packed (same
  as producer output cells). 7,018 local plans process 373,704 / 1,894,860
  strip rows vs processing every row of those selections. Many skipped rows
  would be empty: the more relevant sweep count is **1,600,021 / 2,212,405**
  draw-rows vs the same selected lists without row culling. 4,737,656 /
  5,582,856 generated local commands survive packing. Peak additional
  retained direct builder workspace 2,432,728 bytes (object and vector
  capacities, separate from pinned recipe and ordinary dense builder).
* 4K vertex_form and recap, 1,961 positions together: 3,313,394 / 40,921,200
  CPU headers, 141,192 / 617,760 local rows, 654,223 / 789,922 local
  draw-rows. On recap 453,968 / 454,358 local draw-rows remain! Header
  savings don't imply equivalent avoided raster effort. Additional direct
  workspace peaks at 2,449,780 bytes. Temporary row, palette and slot
  vector capacities are in max_temp, not this retained workspace.
* D/S full_prep counts refer to all **listed** draws. A subsequent independent
  review found that inactive slots could hide selecting all active draws,
  bypassing this cost refusal and undercounting the flag. ee9886536 tests
  both sides of the cap and uses active draws. Historical results above are
  at the original pins, not retrospectively relabelled as the corrected
  policy. It also corrects [historical CPU headers](results.md) to count
  both stock and packed grids. No admission proof uses those cost counters.
  The same review found no pixel-equivalence issue in this scope.
